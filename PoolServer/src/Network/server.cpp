#include "Network/server.h"

#include <openssl/ssl.h>
#include <openssl/x509.h>

using Channel = CommonLib::Network::Channel;
using CertificateManager = CommonLib::Network::CertificateManager;
using FrameType = CommonLib::Network::FrameType;
using Deadline = CommonLib::Network::Deadline;

using namespace CommonLib::Network;


namespace PoolServer
{
	namespace Network
	{

		namespace
		{
			constexpr auto kIdleTimeout = std::chrono::seconds(15);       // clients ping every 5 s
			constexpr auto kHandshakeTimeout = std::chrono::seconds(10);  // handshake + enrollment exchange
			constexpr size_t kMaxConnections = 1024;
			constexpr size_t kMaxEnrollMsg = 16 * 1024;  // unauthenticated peers only get small frames

			struct CountGuard
			{
				size_t& n;
				explicit CountGuard(size_t& n) : n(n) { ++n; }
				~CountGuard() { --n; }
			};
		}  // namespace

		Server::Server(CertificateManager& certs, uint16_t port, MessageHandler onMessage) : certs_(certs),
																							 ctx_(std::make_shared<asio::ssl::context>(asio::ssl::context::tls_server)),
																							 acceptor_(ioc_, tcp::endpoint(tcp::v4(), port), /*reuse addr*/ false),
																							 onMessage_(std::move(onMessage))
		{
			SSL_CTX* h = ctx_->native_handle();
			SSL_CTX_set_min_proto_version(h, TLS1_3_VERSION);
			if (SSL_CTX_set1_groups_list(h, "X25519MLKEM768") != 1) {
				fail("hybrid PQ group not available - need OpenSSL 3.5+");
				return;
			}

			ctx_->use_certificate_chain_file(certs.serverCertPath());
			ctx_->use_private_key_file(certs.serverKeyPath(), asio::ssl::context::pem);
			if (SSL_CTX_check_private_key(h) != 1) {
				fail("server certificate and key don't match");
				return;
			}

			// Trust ONLY our private CA for client certificates.
			ctx_->load_verify_file(certs.caCertPath());
			SSL_CTX_set_client_CA_list(h, SSL_load_client_CA_file(certs.caCertPath().c_str()));

			// Request a client certificate but do NOT insist on one. A certificate that is presented
			// but invalid aborts the handshake; a client without one is treated as unauthenticated and
			// can only do enrollment (see handleConnection).
			ctx_->set_verify_mode(asio::ssl::verify_peer);
			ERR_clear_error();
		}

		void Server::run()
		{
			running_ = true;
			asio::co_spawn(ioc_, acceptLoop(), asio::detached);
			ioc_.run();
			running_ = false;
		}

		void Server::stop()
		{
			asio::post(ioc_, [this] {
				error_code ec;
				acceptor_.close(ec);
				for (const auto& c : clients())  // copy: closing may change clients_ later
					c->disconnect();
			});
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
				if (clients_.size() + preAuth_ >= kMaxConnections) {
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

			auto ch = std::make_shared<Channel>(std::move(socket), *ctx_, kIdleTimeout, std::chrono::seconds(0));
			std::cout << (std::string("[server] ctx native handle: ") + (ctx_->native_handle() ? "ok" : "NULL") +
						  ", stream native handle: " + (ch->stream().native_handle() ? "ok" : "NULL") + "\n");
			ch->keepAlive(ctx_);
			std::shared_ptr<Client> client;

			try {
				CountGuard guard(preAuth_);
				Deadline deadline(ch->executor(), kHandshakeTimeout, [ch] { ch->close(); });

				co_await ch->stream().async_handshake(asio::ssl::stream_base::server, asio::use_awaitable);

				SSL* ssl = ch->stream().native_handle();
				Cert peer(SSL_get1_peer_certificate(ssl));  // null if the client presented no certificate

				if (!peer) {  // not authenticated: the only thing allowed is enrollment
					co_await handleEnrollment(*ch, addr);
					ch->close();
					co_return;
				}
				if (SSL_get_verify_result(ssl) != X509_V_OK) {  // defensive; the handshake enforces this
					ch->close();
					co_return;
				}

				const std::string id = CertificateManager::fingerprint(peer.get());
				const std::string name = CertificateManager::commonName(peer.get());
				if (certs_.isRevoked(id)) {
					loginfo("[server] {}: revoked certificate {} ({}) refused", addr, id, name);
					ch->close();
					co_return;
				}
				client = std::make_shared<Client>(ch, id, name, addr);
			} catch (const std::exception& e) {
				loginfo("[server] {}: connection rejected: {}", addr, e.what());
				ch->close();
				co_return;
			}

			// Authenticated. From here on the Channel's read loop keeps itself alive.
			clients_.insert(client);
			std::weak_ptr<Client> weak = client;  // the Channel must not own the Client (no cycle)

			ch->start(
				[this, weak](std::string msg) {
					if (auto c = weak.lock())
						onMessage_(c, msg);  // <-- your handler: (Client&, message)
				},
				[this, weak] {
					if (auto c = weak.lock()) {
						clients_.erase(c);
						if (onDisconnect_)
							onDisconnect_(c);
					}
				});

			if (onConnect_)
				onConnect_(client);
		}

		// Protocol: "ENROLL\n<token>\n<csr pem>"  ->  "OK\n<cert pem>"  or  "ERR\n..."
		asio::awaitable<void> Server::handleEnrollment(Channel& ch, const std::string& addr)
		{
			Frame req = co_await readFrame(ch.stream(), kMaxEnrollMsg);

			std::string reply;
			try {
				const std::string tag = "ENROLL\n";
				const std::string& msg = req.payload;
				if (req.type != FrameType::Data || msg.compare(0, tag.size(), tag) != 0)
					throw std::runtime_error("unexpected message");
				const size_t nl = msg.find('\n', tag.size());
				if (nl == std::string::npos)
					throw std::runtime_error("malformed message");

				const std::string token = msg.substr(tag.size(), nl - tag.size());
				const std::string csr = msg.substr(nl + 1);

				// The token is burned first. If signing fails afterwards the admin issues a new one.
				auto name = certs_.consumeEnrollmentToken(token);
				if (!name)
					throw std::runtime_error("invalid or already used token");

				reply = "OK\n" + certs_.signCsr(csr, *name);
				loginfo("[server] {}: enrolled new client '{}'", addr, *name);
			} catch (const std::exception& e) {
				loginfo("[server] {}: enrollment refused: {}", addr, e.what());
				reply = "ERR\nenrollment refused";  // don't leak details to unauthenticated peers
			}
			co_await writeFrame(ch.stream(), CommonLib::Network::FrameType::Data, reply);
		}

	}
}
