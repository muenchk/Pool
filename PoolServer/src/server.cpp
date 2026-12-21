#include "server.h"

#include <openssl/rand.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>

#include "CommonLib/Network/Common.h"
#include "CommonLib/Network/DeviceKey.h"
#include "CommonLib/Network/Wire.h"
#include "MessageHandler.h"

using Channel = CommonLib::Network::Channel;
using CertificateManager = CommonLib::Network::CertificateManager;
using FrameType = CommonLib::Network::FrameType;
using Deadline = CommonLib::Network::Deadline;

using namespace CommonLib::Network;

namespace
{
	constexpr auto kIdleTimeout = std::chrono::seconds(15);       // clients ping every 5 s
	constexpr auto kHandshakeTimeout = std::chrono::seconds(10);  // TCP + TLS handshake
	constexpr auto kAuthTimeout = std::chrono::seconds(20);       // device proof + hello (TPM signing can be slow)
	constexpr auto kEnrollTimeout = std::chrono::seconds(60);     // enrollment incl. TPM attestation
	constexpr auto kSweepInterval = std::chrono::seconds(30);     // re-check revocations of live sessions
	constexpr int kServerCertCheckEvery = 720;                    // sweeps => every 6 hours
	constexpr size_t kMaxConnections = 1024;
	constexpr size_t kMaxEnrollMsg = 32 * 1024;  // unauthenticated peers only get small frames

	struct CountGuard
	{
		size_t& n;
		explicit CountGuard(size_t& n) : n(n) { ++n; }
		~CountGuard() { --n; }
	};

	int rank(TrustLevel t) { return static_cast<int>(t); }
}  // namespace

Server::Server(CertificateManager& certs, DeviceRegistry& devices, const PqKey& serverPq, uint16_t port) : certs_(certs),
																								  devices_(devices),
																								  pq_(serverPq),
																								  ctx_(std::make_shared<asio::ssl::context>(asio::ssl::context::tls_server)),
																								  acceptor_(ioc_, tcp::endpoint(tcp::v4(), port)),
																								  maint_(ioc_)
{
	SSL_CTX* h = ctx_->native_handle();
	SSL_CTX_set_min_proto_version(h, TLS1_3_VERSION);
	if (SSL_CTX_set1_groups_list(h, "X25519MLKEM768") != 1)
		throw std::runtime_error("hybrid PQ group not available - need OpenSSL 3.5+");

	if (!pq_.hasPrivate())
		throw std::runtime_error("server post-quantum key has no private part");
	// AES-256 only (CNSA 2.0); TLS 1.3 key exchange is the PQ hybrid group above.
	if (SSL_CTX_set_ciphersuites(h, "TLS_AES_256_GCM_SHA384") != 1)
		throw std::runtime_error("cannot restrict TLS 1.3 cipher suites");

	// No session resumption: every connection performs a full handshake, so every connection
	// proves possession of the client key (and of the device key, see authenticateDevice).
	SSL_CTX_set_num_tickets(h, 0);
	SSL_CTX_set_options(h, SSL_OP_NO_TICKET);
	SSL_CTX_set_session_cache_mode(h, SSL_SESS_CACHE_OFF);

	loadServerCredentials();

	// Trust ONLY our private CA for client certificates.
	ctx_->load_verify_file(certs.caCertPath());
	SSL_CTX_set_client_CA_list(h, SSL_load_client_CA_file(certs.caCertPath().c_str()));

	// Request a client certificate but do NOT insist on one. A certificate that is presented
	// but invalid aborts the handshake; a client without one is treated as unauthenticated and
	// can only do enrollment (see handleConnection).
	ctx_->set_verify_mode(asio::ssl::verify_peer);
	ERR_clear_error();
}

void Server::loadServerCredentials()
{
	SSL_CTX* h = ctx_->native_handle();
	ctx_->use_certificate_chain_file(certs_.serverCertPath());
	ctx_->use_private_key_file(certs_.serverKeyPath(), asio::ssl::context::pem);
	if (SSL_CTX_check_private_key(h) != 1)
		throw std::runtime_error("server certificate and key don't match");
}

// Re-issues the server certificate when it nears expiry and swaps it into the live context
// (new connections pick it up; existing ones are unaffected).
void Server::refreshServerCert()
{
	if (san_.empty())
		return;
	try {
		if (certs_.ensureServerCert(san_)) {
			loadServerCredentials();
			loginfo("[server] server certificate renewed");
		}
	} catch (const std::exception& e) {
		logwarn("[server] server certificate renewal failed: {}", std::string(e.what()));
	}
}

// Drops live sessions whose certificate or name has been revoked since they connected.
void Server::sweepRevoked()
{
	for (const auto& c : clients()) {
		if (certs_.isRevoked(c->fingerprint(), c->name())) {
			loginfo("[server] '{}' was revoked - disconnecting", c->name());
			c->disconnect();
		}
	}
}

void Server::revoke(const std::string& fingerprintOrName, const std::string& reason)
{
	certs_.revoke(fingerprintOrName, reason);
	asio::post(ioc_, [this] { sweepRevoked(); });
}

bool Server::sendTask(const std::shared_ptr<Client>& client, const unsigned char* payload, size_t size, std::chrono::seconds ttl)
{
	// Tasks are for agents only: a UI client never executes anything.
	if (!client->isAgent())
		return false;
	if (!signer_)
		return false;
	auto str = signer_->sign(client->name(), payload, size, ttl);
	client->send(reinterpret_cast<unsigned char*>(str.data()), str.length());
	return true;
}

void Server::run()
{
	asio::co_spawn(ioc_, acceptLoop(), asio::detached);
	asio::co_spawn(ioc_, maintenanceLoop(), asio::detached);
	ioc_.run();
}

void Server::stop()
{
	asio::post(ioc_, [this] {
		stopping_ = true;
		maint_.cancel();
		error_code ec;
		acceptor_.close(ec);
		for (const auto& c : clients())  // copy: closing may change the map later
			c->disconnect();
	});
}

asio::awaitable<void> Server::maintenanceLoop()
{
	int sweeps = 0;
	while (!stopping_) {
		error_code ec;
		maint_.expires_after(kSweepInterval);
		co_await maint_.async_wait(asio::redirect_error(asio::use_awaitable, ec));
		if (stopping_)
			break;
		sweepRevoked();
		if (++sweeps % kServerCertCheckEvery == 0)
			refreshServerCert();
	}
}

asio::awaitable<void> Server::acceptLoop()
{
	auto ex = co_await asio::this_coro::executor;
	loginfo("[server] listening on port {}", std::to_string(acceptor_.local_endpoint().port()));

	for (;;) {
		error_code ec;
		tcp::socket socket = co_await acceptor_.async_accept(asio::redirect_error(asio::use_awaitable, ec));
		if (!acceptor_.is_open())
			break;  // stop() closed the acceptor
		if (ec) {   // transient error (e.g. out of file descriptors)
			asio::steady_timer t(ex, std::chrono::milliseconds(100));
			co_await t.async_wait(asio::redirect_error(asio::use_awaitable, ec));
			continue;
		}
		if (byName_.size() + preAuth_ >= kMaxConnections) {
			error_code ignored;
			socket.close(ignored);
			continue;
		}
		asio::co_spawn(ex, handleConnection(std::move(socket)), asio::detached);
	}
}

asio::awaitable<void> Server::handleConnection(tcp::socket socket)
{
	error_code ec;
	auto ep = socket.remote_endpoint(ec);
	const std::string addr = ec ? "?" : ep.address().to_string() + ":" + std::to_string(ep.port());

	// "Same physical machine" = loopback, or the peer address is the very address it reached us on.
	// (A TCP peer cannot fake this.) Used for the default Administrator, which may only log in locally.
	bool isLocal = false;
	{
		error_code lec;
		const auto lep = socket.local_endpoint(lec);
		if (!ec && !lec)
			isLocal = ep.address().is_loopback() || ep.address() == lep.address();
	}

	auto ch = std::make_shared<Channel>(std::move(socket), *ctx_, kIdleTimeout, std::chrono::seconds(0), ServerN::MessageHandler::GetSingleton());
	ch->keepAlive(ctx_);
	std::shared_ptr<Client> client;

	try {
		CountGuard guard(preAuth_);
		{
			Deadline deadline(ch->executor(), kHandshakeTimeout, [ch] { ch->close(); });
			co_await ch->stream().async_handshake(asio::ssl::stream_base::server, asio::use_awaitable);
		}

		SSL* ssl = ch->stream().native_handle();
		Cert peer(SSL_get1_peer_certificate(ssl));  // null if the client presented no certificate

		if (!peer) {  // not authenticated: the only thing allowed is enrollment
			Deadline deadline(ch->executor(), kEnrollTimeout, [ch] { ch->close(); });
			co_await handleEnrollment(*ch, addr);
			ch->close();
			co_return;
		}
		if (SSL_get_verify_result(ssl) != X509_V_OK) {  // defensive; the handshake enforces this
			ch->close();
			co_return;
		}

		const std::string id = CertificateManager::fingerprint(peer.get());
		const uint64_t clientID = std::hash<std::string>{}(id);
		const std::string name = CertificateManager::commonName(peer.get());
		if (certs_.isRevoked(id, name)) {
			loginfo("[server] {}: revoked certificate {} ({}) refused", addr, id, name);
			ch->close();
			co_return;
		}

		// The certificate alone is not enough: the machine must also hold the device key that
		// was registered at enrollment (non-exportable when it lives in a TPM).
		auto rec = devices_.find(name);
		if (!rec) {
			loginfo("[server] {}: '{}' has no enrolled device key - refused (re-enroll)", addr, name);
			ch->close();
			co_return;
		}
		// Agents must meet the minimum device-key trust (TPM). UI clients may run on any machine.
		if (rec->role == kRoleAgent && rank(rec->trust) < rank(minTrust_)) {
			loginfo("[server] {}: '{}' device trust '{}' is below the required minimum - refused", addr, name, std::string(toString(rec->trust)));
			ch->close();
			co_return;
		}

		Deadline deadline(ch->executor(), kAuthTimeout, [ch] { ch->close(); });
		co_await authenticateDevice(*ch, *rec, id, peer.get());
		client = std::make_shared<Client>(ch, clientID, id, name, addr, rec->trust, rec->role, isLocal);
		ch->SetClientID(clientID);  // tells the message handler which connection a message came from
	} catch (const std::exception& e) {
		loginfo("[server] {}: connection rejected: {}", addr, std::string(e.what()));
		ch->close();
		co_return;
	}

	// Only one live session per client name. A second one for the same identity is either a
	// reconnect racing a half-open connection (heals itself within the idle timeout) or a clone.
	// No co_await between this check and the insert, so it is atomic on the io thread.
	if (auto it = byName_.find(client->name()); it != byName_.end()) {
		logwarn("[server] ALERT: second session for '{}' from {} refused (already connected from {})",
			client->name(), addr, it->second->address());
		if (onDuplicate_)
			onDuplicate_(client->name(), addr, it->second->address());
		ch->close();
		co_return;
	}

	// Authenticated. From here on the Channel's read loop keeps itself alive.
	byName_.emplace(client->name(), client);
	std::weak_ptr<Client> weak = client;  // the Channel must not own the Client (no cycle)

	ch->start(
		[this, weak] {
			if (auto c = weak.lock()) {
				auto it = byName_.find(c->name());
				if (it != byName_.end() && it->second == c)
					byName_.erase(it);
				if (onDisconnect_)
					onDisconnect_(c);
			}
		});

	if (onConnect_)
		onConnect_(client);
}

// Per-connection authentication, hybrid classical + post-quantum, bound to this TLS session:
//   S->C  blob(nonce) blob(ML-DSA signature of the session by the SERVER's pinned PQ key)
//   C->S  blob(ECDSA/TPM signature) blob(ML-DSA signature)   - both over the session proof input
//   C->S  "HELLO\n" + ("RENEW" | "-")
//   S->C  blob"OK" blob(new certificate PEM, empty unless renewal was requested and due)
// The client verifies the server's signature BEFORE sending anything, so a server whose
// TLS certificate was forged (e.g. by breaking ECDSA) still cannot authenticate without the
// ML-DSA key; and a client needs both its TPM/ECDSA device key and its ML-DSA key.
asio::awaitable<std::string> Server::sendServerProof(Channel& ch)
{
	SSL* ssl = ch.stream().native_handle();
	std::string nonce(32, '\0');
	if (RAND_bytes(reinterpret_cast<unsigned char*>(nonce.data()), 32) != 1)
		throw std::runtime_error("RAND_bytes failed");
	X509* own = SSL_get_certificate(ssl);  // our server certificate (not owned)
	if (!own)
		throw std::runtime_error("no server certificate in use");
	const std::string serverSig = pq_.sign(connectionProofInput(ssl, nonce, CertificateManager::fingerprint(own), kServerProofLabel));
	std::string outMes = WireWriter().blob(nonce).blob(serverSig).take();
	co_await writeFrame(ch.stream(), FrameType::Data, reinterpret_cast<unsigned char*>(outMes.data()), outMes.size());
	co_return nonce;
}

asio::awaitable<void> Server::authenticateDevice(Channel& ch, const DeviceRecord& rec, const std::string& certFp, X509* peer)
{
	SSL* ssl = ch.stream().native_handle();
	const std::string nonce = co_await sendServerProof(ch);

	Frame sig = co_await readFrame(ch.stream(), 16 * 1024);
	if (sig.type != FrameType::Data ||
		!DeviceRegistry::verifyProof(rec, connectionProofInput(ssl, nonce, certFp, kClientProofLabel), std::string(reinterpret_cast<char*>(sig.payload), sig.size)))
		throw std::runtime_error("device proof failed for '" + rec.name + "' (certificate used from a different machine?)");

	Frame hello = co_await readFrame(ch.stream(), 256);
	static const std::string tag = "HELLO\n";
	if (hello.type != FrameType::Data || tag.size() > hello.size || memcmp(hello.payload, tag.data(), tag.size()) != 0) 
		// if the message isn't long enough for tag to fit in this is a miss
		// also the first 5 letters have to be the tag
		throw std::runtime_error("expected HELLO");

	std::string renewed;
	static const std::string renewtag = "RENEW";
	if (hello.size == tag.size() + renewtag.size() && // match the sizes (substr after tag is renewtag)
		memcpy(hello.payload+ tag.size(), renewtag.data(), renewtag.size()) &&
		CertificateManager::needsRenewal(peer)) {
		renewed = certs_.renewClientCert(peer);
		loginfo("[server] renewed certificate of '{}'", rec.name);
	}
	auto mesOut = WireWriter().blob("OK").blob(renewed).take();
	co_await writeFrame(ch.stream(), FrameType::Data, reinterpret_cast<unsigned char*>(mesOut.data()), mesOut.size());
}

// Enrollment protocol (client has no certificate yet; server-authenticated TLS only):
//   S->C  blob(nonce) blob(ML-DSA server proof)   - verified by the client before it sends anything
//   C->S  blob"ENROLL4" blob token blob csr u8 kind blob devicePublicKey blob pqDevicePublicKey blob evidence
//   S->C  blob"CHAL" blob challenge          (challenge empty unless the device key is a TPM key)
//   C->S  blob"RESP" blob response
//   S->C  blob"OK" blob certPem   |   blob"ERR"
asio::awaitable<void> Server::handleEnrollment(Channel& ch, const std::string& addr)
{
	// The client verifies this before it sends the (single-use) enrollment token.
	co_await sendServerProof(ch);
	Frame req = co_await readFrame(ch.stream(), kMaxEnrollMsg);

	std::string reply;
	try {
		if (req.type != FrameType::Data)
			throw std::runtime_error("unexpected message");
		WireReader r(std::string_view(reinterpret_cast<char*>(req.payload), req.size));
		if (r.blob(16) != "ENROLL4")
			throw std::runtime_error("unexpected message");
		const std::string token = r.blob(128);
		const std::string csr = r.blob(8 * 1024);
		const auto kind = static_cast<DeviceKeyKind>(r.u8());
		const std::string devicePub = r.blob(1024);
		const std::string pqPub = r.blob(4096);
		const std::string evidence = r.blob(16 * 1024);
		r.expectEnd();

		// Validate the token first (without burning it): only a token holder reaches the
		// expensive cryptography, and a failed attestation does not waste the token.
		auto info = certs_.peekEnrollment(token);
		if (!info)
			throw std::runtime_error("invalid or already used token");

		std::string challenge;
		auto pending = devices_.begin(kind, devicePub, pqPub, evidence, challenge);
		if (info->role == kRoleAgent && rank(pending.trust) < rank(minTrust_))
			throw std::runtime_error(std::string("device key trust '") + toString(pending.trust) + "' below the required minimum");

		auto outMes = WireWriter().blob("CHAL").blob(challenge).take();
		co_await writeFrame(ch.stream(), FrameType::Data, reinterpret_cast<unsigned char*>(outMes.data()), outMes.size());
		Frame resp = co_await readFrame(ch.stream(), kMaxEnrollMsg);
		if (resp.type != FrameType::Data)
			throw std::runtime_error("unexpected message");
		WireReader rr(std::string_view(reinterpret_cast<char*>(resp.payload), resp.size));
		if (rr.blob(16) != "RESP")
			throw std::runtime_error("unexpected message");
		const std::string response = rr.blob(16 * 1024);
		rr.expectEnd();
		devices_.finish(pending, response);

		// Burn the token now. If another connection used it meanwhile, this one loses.
		auto burned = certs_.consumeEnrollment(token);
		if (!burned || burned->name != info->name || burned->role != info->role)
			throw std::runtime_error("invalid or already used token");

		const std::string certPem = certs_.signCsr(csr, info->name);
		pending.role = info->role;
		devices_.store(info->name, pending);
		reply = WireWriter().blob("OK").blob(certPem).take();
		loginfo("[server] {}: enrolled new {} '{}' (device key: {})", addr, info->role, info->name, std::string(toString(pending.trust)));
	} catch (const std::exception& e) {
		loginfo("[server] {}: enrollment refused: {}", addr, std::string(e.what()));
		reply = WireWriter().blob("ERR").take();  // don't leak details to unauthenticated peers
	}
	co_await writeFrame(ch.stream(), FrameType::Data, reinterpret_cast<unsigned char*>(reply.data()), reply.size());
}
