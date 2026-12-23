#include "client.h"

#include <openssl/ssl.h>
#include <openssl/x509v3.h>
#include <openssl/err.h>

#include "CommonLib/Network/Common.h"
#include "CommonLib/Network/DeviceKey.h"
#include "CommonLib/Network/FileUtil.h"
#include "CommonLib/Network/PqSign.h"
#include "CommonLib/Network/Wire.h"

#include "MessageHandler.h"

#include <algorithm>
#include <cstdlib>
#include <random>

using namespace CommonLib::Network;

namespace
{
	constexpr auto kIdleTimeout = std::chrono::seconds(15);  // server must answer our pings
	constexpr auto kPingInterval = std::chrono::seconds(5);
	constexpr auto kConnectTimeout = std::chrono::seconds(10);  // resolve + connect + handshake
	constexpr auto kEnrollTimeout = std::chrono::seconds(60);   // incl. TPM attestation
	constexpr auto kAuthTimeout = std::chrono::seconds(20);     // device proof (TPM signing) + hello
	constexpr int kMaxBackoffSec = 60;
}  // namespace

ClientConnection::ClientConnection(CertificateManager& certs, DeviceKeyManager& devkey, std::string host, uint16_t port) : certs_(certs), devkey_(devkey), verifier_(certs.dir()), host_(std::move(host)), port_(port), retry_(ioc_) {}

asio::ssl::context ClientConnection::makeContext(bool mutual)
{
	asio::ssl::context ctx(asio::ssl::context::tls_client);
	SSL_CTX_set_min_proto_version(ctx.native_handle(), TLS1_3_VERSION);
	if (SSL_CTX_set1_groups_list(ctx.native_handle(), "X25519MLKEM768") != 1) {
		fail("hybrid PQ group not available - need OpenSSL 3.5+");
	}

	if (SSL_CTX_set_ciphersuites(ctx.native_handle(), "TLS_AES_256_GCM_SHA384") != 1)
		fail("cannot restrict TLS 1.3 cipher suites");  // AES-256 only (CNSA 2.0)

	// Trust ONLY our CA - never the system store.
	ctx.load_verify_file(certs_.caCertPath());
	ctx.set_verify_mode(asio::ssl::verify_peer);

	if (mutual) {
		ctx.use_certificate_chain_file(certs_.clientCertPath());
		ctx.use_private_key_file(certs_.clientKeyPath(), asio::ssl::context::pem);
		if (SSL_CTX_check_private_key(ctx.native_handle()) != 1) {
			fail("client certificate and key don't match");
		}
	}
	ERR_clear_error();
	return ctx;
}

// resolve -> TCP connect -> TLS handshake, all under one deadline.
asio::awaitable<std::shared_ptr<Channel>> ClientConnection::connectTls(bool mutual)
{
	auto ex = co_await asio::this_coro::executor;
	auto ctx = std::make_shared<asio::ssl::context>(makeContext(mutual));

	auto ch = std::make_shared<Channel>(tcp::socket(ex), *ctx, kIdleTimeout,
		mutual ? kPingInterval : std::chrono::seconds(0), this);
	ch->keepAlive(ctx);  // the context lives exactly as long as the connection
	connecting_ = ch;
	try {
		Deadline deadline(ex, kConnectTimeout, [ch] { ch->close(); });

		tcp::resolver resolver(ex);
		auto endpoints = co_await resolver.async_resolve(host_, std::to_string(port_), asio::use_awaitable);
		co_await asio::async_connect(ch->stream().next_layer(), endpoints, asio::use_awaitable);

		// The server certificate must chain to our CA AND be valid for the name/IP we dialed.
		SSL* ssl = ch->stream().native_handle();
		error_code ec;
		asio::ip::make_address(host_, ec);
		if (!ec) {
			if (X509_VERIFY_PARAM_set1_ip_asc(SSL_get0_param(ssl), host_.c_str()) != 1)
				fail("cannot set expected server IP");
		} else {
			if (SSL_set1_host(ssl, host_.c_str()) != 1)
				fail("cannot set expected server name");
			SSL_set_tlsext_host_name(ssl, host_.c_str());  // SNI
		}

		co_await ch->stream().async_handshake(asio::ssl::stream_base::client, asio::use_awaitable);
		if (SSL_get_verify_result(ssl) != X509_V_OK)
			throw std::runtime_error("server certificate not trusted");
	} catch (...) {
		connecting_.reset();
		throw;
	}
	connecting_.reset();
	co_return ch;
}

// Enrollment protocol - see Server::handleEnrollment.
asio::awaitable<void> ClientConnection::enrollCo(std::string token)
{
	// Gather the device-key evidence BEFORE connecting: creating TPM objects can take a while
	// and must not eat into the connection deadline.
	IDeviceKey& dk = devkey_.key();
	dk.setEnrollmentBinding(devkey_.pqPublicKeyDer());  // PQ device key becomes part of the attested session
	const std::string request = WireWriter()
		.blob("ENROLL4")
		.blob(token)
		.blob(certs_.createCsrPem())
		.u8(static_cast<uint8_t>(dk.kind()))
		.blob(dk.publicKeyDer())
		.blob(devkey_.pqPublicKeyDer())
		.blob(dk.enrollmentEvidence())
		.take();

	auto ch = co_await connectTls(/*mutual=*/false);  // server-authenticated only
	Deadline deadline(ch->executor(), kEnrollTimeout, [ch] { ch->close(); });
	co_await verifyServer(*ch);  // post-quantum server authentication BEFORE the token leaves this machine

	co_await writeFrame(ch->stream(), FrameType::Data, request);

	Frame chal = co_await readFrame(ch->stream(), 64 * 1024);
	WireReader cr(std::string_view{ reinterpret_cast<char*>(chal.payload), chal.size });
	if (cr.blob(16) != "CHAL")
		throw std::runtime_error("enrollment refused by server");
	const std::string challenge = cr.blob(16 * 1024);
	cr.expectEnd();

	co_await writeFrame(ch->stream(), FrameType::Data, WireWriter().blob("RESP").blob(dk.answerChallenge(challenge)).take());

	Frame reply = co_await readFrame(ch->stream(), 64 * 1024);
	ch->close();
	WireReader rr(std::string_view{ reinterpret_cast<char*>(reply.payload), reply.size });
	if (rr.blob(16) != "OK")
		throw std::runtime_error("enrollment refused by server");
	certs_.installClientCert(rr.blob(16 * 1024));
}

void ClientConnection::enroll(const std::string& token)
{
	auto attempt = [&]() -> std::exception_ptr {
		std::exception_ptr err;
		asio::co_spawn(ioc_, enrollCo(token), [&err](std::exception_ptr e) { err = e; });
		ioc_.restart();
		ioc_.run();
		return err;
	};

	std::exception_ptr err = attempt();

	// A Windows TPM key whose attestation fails (PCP behaves differently across TPMs/firmware) can
	// still be enrolled WITHOUT attestation. The enrollment token is only burned by a successful
	// enrollment, so it can be reused for this second attempt. The server records the key as
	// Unattested - and refuses it if it requires a TPM-attested key (FLEET_MIN_TRUST >= 1).
	// Disable with FLEET_ATTEST_FALLBACK=0.
	const char* fb = std::getenv("FLEET_ATTEST_FALLBACK");
	if (err && devkey_.key().kind() == DeviceKeyKind::TpmWindows && !(fb && std::string(fb) == "0")) {
		try {
			std::rethrow_exception(err);
		} catch (const std::exception& e) {
			logwarn("[client] enrollment with TPM attestation failed: {}", std::string(e.what()));
		}
		logwarn("[client] retrying WITHOUT attestation: the server will record this device as UNATTESTED");
		devkey_.key().disableAttestation();
		err = attempt();
	}
	if (err)
		std::rethrow_exception(err);
}

void ClientConnection::run()
{
	stopping_ = false;
	// when the loop ends (stop) the io context must end too, even though other handlers (the signal set) are still waiting
	asio::co_spawn(ioc_, runLoop(), [this](std::exception_ptr) { ioc_.stop(); });
	ioc_.restart();
	ioc_.run();
}

void ClientConnection::stop()
{
	asio::post(ioc_, [this] {
		stopping_ = true;
		retry_.cancel();  // wake up a pending backoff sleep
		if (connecting_)
			connecting_->close();  // abort a connect/handshake in progress
		if (auto ch = channel_.load(); ch)
			ch->close();  // drop the live connection
	});
}


bool ClientConnection::send(unsigned char* buffer, size_t size)
{
	std::shared_ptr<Channel> chan = channel_.load();
	if (!chan) {
		loginfo("[client] not connected, message dropped");
		return false;
	}
	try {
		chan->send(buffer, size);
		return true;
	} catch (const std::exception& e) {
		loginfo("[client] send failed: {}", e.what());
		return false;
	}
}

void ClientConnection::send(std::string message)
{
	std::shared_ptr<Channel> chan = channel_.load();
	if (!chan) {
			loginfo("[client] not connected, message dropped");
			return;
		}
		try {
		chan->send(message);
		} catch (const std::exception& e) {
			loginfo("[client] send failed: {}", e.what());
		}
}

asio::awaitable<std::string> ClientConnection::verifyServer(Channel& ch)
{
	SSL* ssl = ch.stream().native_handle();
	Frame first = co_await readFrame(ch.stream(), 16 * 1024);
	if (first.type != FrameType::Data)
		throw std::runtime_error("bad challenge from server");
	WireReader fr(std::string_view{ reinterpret_cast<char*>(first.payload), first.size });
	const std::string nonce = fr.blob(64), serverSig = fr.blob(8192);
	fr.expectEnd();
	if (nonce.size() != 32)
		throw std::runtime_error("bad challenge from server");

	const auto pinned = certs_.dir() / "server_pq.pub";
	if (!std::filesystem::exists(pinned))
		throw std::runtime_error("server_pq.pub is not provisioned next to ca.crt - refusing to connect");
	PqKey serverKey = PqKey::fromPublicPem(readFile(pinned));
	Cert serverCert(SSL_get1_peer_certificate(ssl));
	if (!serverCert ||
		!serverKey.verify(connectionProofInput(ssl, nonce, CertificateManager::fingerprint(serverCert.get()), kServerProofLabel), serverSig))
		throw std::runtime_error("server failed post-quantum authentication (ML-DSA)");

	co_return nonce;
}

// After the TLS handshake, before the session is used (see Server::authenticateDevice):
// 1. verify the SERVER's ML-DSA signature of this TLS session against the pinned key
//    (server_pq.pub) - nothing is sent before the server has authenticated post-quantum-safely;
// 2. prove possession of the device keys (TPM/ECDSA + ML-DSA) bound to this session;
// 3. renew our certificate if due.
asio::awaitable<void> ClientConnection::authenticate(Channel& ch)
{
	Deadline deadline(ch.executor(), kAuthTimeout, [&ch] { ch.close(); });
	SSL* ssl = ch.stream().native_handle();

	const std::string nonce = co_await verifyServer(ch);

	co_await writeFrame(ch.stream(), FrameType::Data, devkey_.signConnectionProof(ssl, nonce, certs_.clientCertFingerprint()));
	co_await writeFrame(ch.stream(), FrameType::Data, certs_.clientCertNeedsRenewal() ? "HELLO\nRENEW" : "HELLO\n-");

	Frame reply = co_await readFrame(ch.stream(), 64 * 1024);
	if (reply.type != FrameType::Data)
		throw std::runtime_error("server refused the session");
	WireReader rr(std::string_view{ reinterpret_cast<char*>(reply.payload), reply.size });
	if (rr.blob(16) != "OK")
		throw std::runtime_error("server refused the session");
	const std::string renewed = rr.blob(16 * 1024);
	rr.expectEnd();
	if (!renewed.empty()) {
		certs_.installClientCert(renewed);  // used from the next connection on
		loginfo("[client] certificate renewed");
	}
}

void ClientConnection::ReceivedMessage(uint64_t, unsigned char* data, size_t size)
{
	if (isTaskMessage(data, size)) {
#ifdef POOL_AGENT
		size_t offset = 0;
		try {
			auto [off, sz] = verifier_.verifyRed(data, size, certs_.clientCommonName());
			offset = off;
			size = sz;
		} catch (const std::exception& e) {
			logwarn("[client] task rejected: {}", std::string(e.what()));
			return;
		}
		ClientN::MessageHandler::GetSingleton()->ReceivedVerifiedMessage(0, data, size, offset);
#else
		// Only agents execute tasks. The UI client has no task keys and must never act on one.
		logwarn("[client] ignoring signed task (UI client does not execute tasks)");
#endif
		return;
	}
	ClientN::MessageHandler::GetSingleton()->ReceivedMessage(0, data, size);
}

#pragma push_macro("SendMessage")
#undef SendMessage
bool ClientConnection::SendMessage(FormID, unsigned char* data, size_t size)
{
	return send(data, size);
}
#pragma pop_macro("SendMessage")

asio::awaitable<void> ClientConnection::runLoop()
{
	using clock = std::chrono::steady_clock;
	auto ex = co_await asio::this_coro::executor;
	std::mt19937 rng{ std::random_device{}() };
	int delay = 1;  // seconds

	while (!stopping_) {
		const auto started = clock::now();
		bool connected = false;
		try {
			auto ch = co_await connectTls(/*mutual=*/true);
			try {
				co_await authenticate(*ch);
			} catch (...) {
				ch->close();
				throw;
			}
			connected = true;
			loginfo("[client] connected to {}:{}", host_, std::to_string(port_));

			// The Channel calls onClose exactly once; we wait for that using a timer as an "event".
			auto closed = std::make_shared<asio::steady_timer>(ex, clock::time_point::max());
			channel_ = ch;
			ch->start([closed] { closed->cancel(); });
			if (onConnect_)
				onConnect_();

			error_code ec;
			co_await closed->async_wait(asio::redirect_error(asio::use_awaitable, ec));
			channel_.store({});
			loginfo("[client] connection ended");
			if (onDisconnect_)
				onDisconnect_();
		} catch (const std::exception& e) {
			// NOTE: with TLS 1.3 a client whose certificate the server rejects (revoked, wrong CA)
			// may only notice on the first read after the handshake; that ends up in the branch above.
			channel_.store({});
			loginfo("[client] connection error: {}", e.what());
		}
		if (stopping_)
			break;

		const auto lasted = std::chrono::duration_cast<std::chrono::seconds>(clock::now() - started).count();
		if (connected && lasted >= 10)
			delay = 1;  // a healthy session: start the backoff over

		const int wait = delay + std::uniform_int_distribution<int>(0, std::max(1, delay / 2))(rng);
		loginfo("[client] reconnecting in {}s", wait);

		error_code ec;
		retry_.expires_after(std::chrono::seconds(wait));
		co_await retry_.async_wait(asio::redirect_error(asio::use_awaitable, ec));
		delay = std::min(delay * 2, kMaxBackoffSec);
	}
}
