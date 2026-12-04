#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace PoolServer
{
	namespace Network
	{

		using Channel = CommonLib::Network::Channel;
		using CertificateManager = CommonLib::Network::CertificateManager;

		// Server-side view of one connected, authenticated client. This is what your
		// message handler receives. All identity fields come from the client's verified
		// certificate - they cannot be influenced by anything the client sends.
		class Client
		{
		public:
			Client(std::shared_ptr<Channel> channel, std::string id, std::string name, std::string address) : channel_(std::move(channel)), id_(std::move(id)), name_(std::move(name)),
																											  address_(std::move(address)) {}

			const std::string& id() const { return id_; }            // SHA-256 fingerprint of its certificate
			const std::string& name() const { return name_; }        // CN, assigned by the server at enrollment
			const std::string& address() const { return address_; }  // ip:port (informational only)

			void send(std::string message) { channel_->send(std::move(message)); }  // thread-safe, queued
			void disconnect() { channel_->close(); }                                // thread-safe

		private:
			std::shared_ptr<Channel> channel_;
			std::string id_, name_, address_;
		};

		class Server
		{
		public:
			// Called for every application message from an authenticated client.
			using MessageHandler = std::function<void(std::shared_ptr<Client>, const std::string&)>;
			using ClientHandler = std::function<void(std::shared_ptr<Client>)>;

			// Builds the TLS context from the files managed by `certs` and binds the port.
			// Throws on missing/invalid certificates or if the port is unavailable.
			Server(CertificateManager& certs, uint16_t port, MessageHandler onMessage);

			void onConnect(ClientHandler h) { onConnect_ = std::move(h); }
			void onDisconnect(ClientHandler h) { onDisconnect_ = std::move(h); }

			// Blocks, running the io_context on the calling thread. All handlers are invoked on
			// this thread, so they need no locking (but must not block for long).
			void run();
			void stop();  // thread-safe; run() returns once all connections are closed

			asio::io_context& io() { return ioc_; }

			// Snapshot of currently connected clients. Call from a handler / the io thread.
			std::vector<std::shared_ptr<Client>> clients() const
			{
				return { clients_.begin(), clients_.end() };
			}

			bool isRunning() { return running_; }
		private:
			asio::awaitable<void> acceptLoop();
			asio::awaitable<void> handleConnection(tcp::socket socket);
			asio::awaitable<void> handleEnrollment(Channel& ch, const std::string& addr);

			CertificateManager& certs_;
			asio::io_context ioc_;
			std::shared_ptr<asio::ssl::context> ctx_;  // shared with every Channel (keepAlive)
			tcp::acceptor acceptor_;
			MessageHandler onMessage_;
			ClientHandler onConnect_, onDisconnect_;
			std::set<std::shared_ptr<Client>> clients_;
			size_t preAuth_ = 0;  // connections still in handshake / enrollment
			bool running_ = false;
		};

	}
}
