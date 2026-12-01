#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

using CertificateManager = CommonLib::Network::CertificateManager;
using Channel = CommonLib::Network::Channel;

// Client-side connection manager: enrollment, mutual-TLS connect, automatic reconnect.
class ClientConnection
{
public:
	// Called for every application message received from the server.
	using MessageHandler = std::function<void(const std::string&)>;

	ClientConnection(CertificateManager& certs, std::string host, uint16_t port, MessageHandler onMessage);

	// Optional notifications (invoked on the io thread).
	void onConnect(std::function<void()> h) { onConnect_ = std::move(h); }
	void onDisconnect(std::function<void()> h) { onDisconnect_ = std::move(h); }

	// One-time enrollment (blocking, call before run()): sends token + CSR over a
	// server-authenticated TLS connection and stores the issued certificate.
	// Throws on failure.
	void enroll(const std::string& token);

	// Blocks: connects with mutual TLS and reconnects (exponential backoff + jitter)
	// whenever the connection is lost, until stop() is called.
	void run();
	void stop();  // thread-safe

	// Thread-safe. Queued for the current connection; dropped (and logged) if not connected.
	void send(std::string message);

	asio::io_context& io() { return ioc_; }

private:
	asio::awaitable<void> runLoop();
	asio::awaitable<void> enrollCo(std::string token);
	asio::awaitable<std::shared_ptr<Channel>> connectTls(bool mutual);
	asio::ssl::context makeContext(bool mutual);

	CertificateManager& certs_;
	std::string host_;
	uint16_t port_;
	asio::io_context ioc_;
	asio::steady_timer retry_;
	MessageHandler onMessage_;
	std::function<void()> onConnect_, onDisconnect_;

	// io thread only:
	std::shared_ptr<Channel> channel_;     // established connection (send() target)
	std::shared_ptr<Channel> connecting_;  // connection being set up (so stop() can abort it)
	bool stopping_ = false;
};
