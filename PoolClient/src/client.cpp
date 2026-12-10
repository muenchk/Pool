#include "client.h"
#include "MessageHandler.h"

#include <openssl/ssl.h>
#include <openssl/x509v3.h>
#include <openssl/err.h>

#include <algorithm>
#include <random>

using namespace CommonLib::Network;

namespace
{
	constexpr auto kIdleTimeout = std::chrono::seconds(15);  // server must answer our pings
	constexpr auto kPingInterval = std::chrono::seconds(5);
	constexpr auto kConnectTimeout = std::chrono::seconds(10);  // resolve + connect + handshake
	constexpr auto kEnrollTimeout = std::chrono::seconds(15);
	constexpr int kMaxBackoffSec = 60;
}  // namespace

ClientConnection::ClientConnection(CertificateManager& certs, std::string host, uint16_t port) : certs_(certs), host_(std::move(host)), port_(port), retry_(ioc_) {}

asio::ssl::context ClientConnection::makeContext(bool mutual)
{
	asio::ssl::context ctx(asio::ssl::context::tls_client);
	SSL_CTX_set_min_proto_version(ctx.native_handle(), TLS1_3_VERSION);
	if (SSL_CTX_set1_groups_list(ctx.native_handle(), "X25519MLKEM768") != 1) {
		fail("hybrid PQ group not available - need OpenSSL 3.5+");
	}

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
		mutual ? kPingInterval : std::chrono::seconds(0), ClientN::MessageHandler::GetSingleton());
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

asio::awaitable<void> ClientConnection::enrollCo(std::string token)
{
	auto ch = co_await connectTls(/*mutual=*/false);  // server-authenticated only
	Deadline deadline(ch->executor(), kEnrollTimeout, [ch] { ch->close(); });

	std::string data = "ENROLL\n" + token + "\n" + certs_.createCsrPem();
	co_await writeFrame(ch->stream(), FrameType::Data, (unsigned char*)data.data(), data.size());
	Frame reply = co_await readFrame(ch->stream(), 64 * 1024);
	ch->close();

	std::string payload((char*)reply.payload, reply.size);
	if (payload.compare(0, 3, "OK\n") != 0)
		throw std::runtime_error("enrollment refused by server");
	certs_.installClientCert(payload.substr(3));
}

void ClientConnection::enroll(const std::string& token)
{
	std::exception_ptr err;
	asio::co_spawn(ioc_, enrollCo(token), [&err](std::exception_ptr e) { err = e; });
	ioc_.restart();
	ioc_.run();
	if (err)
		std::rethrow_exception(err);
}

void ClientConnection::run()
{
	stopping_ = false;
	asio::co_spawn(ioc_, runLoop(), asio::detached);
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
		if (auto chan = channel_.load(); chan)
			chan->close();  // drop the live connection
	});
}

void ClientConnection::send(unsigned char* buffer, size_t size)
{
	std::shared_ptr<Channel> chan = channel_.load();
	if (!chan) {
		loginfo("[client] not connected, message dropped");
		return;
	}
	try {
		chan->send(buffer, size);
	} catch (const std::exception& e) {
		loginfo("[client] send failed: {}", e.what());
	}
}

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
