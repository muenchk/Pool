#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "CommonLib/IMessageHandler.h"

#include "CommonLib/Network/CertificateManager.h"
#include "CommonLib/Network/Channel.h"
#include "CommonLib/Network/DeviceKey.h"
#include "CommonLib/Network/TaskSigning.h"

using CertificateManager = CommonLib::Network::CertificateManager;
using Channel = CommonLib::Network::Channel;
using DeviceKeyManager = CommonLib::Network::DeviceKeyManager;
using TaskVerifier = CommonLib::Network::TaskVerifier;

// Client-side connection manager: enrollment, mutual-TLS connect with device-key proof,
// certificate renewal, automatic reconnect.
class ClientConnection : public IMessageHandler
{
public:

	// `devkey` must already be ensure()d. Both references must outlive the connection.
	ClientConnection(CertificateManager& certs, DeviceKeyManager& devkey, std::string host, uint16_t port);

	// Optional notifications (invoked on the io thread).
	void onConnect(std::function<void()> h) { onConnect_ = std::move(h); }
	void onDisconnect(std::function<void()> h) { onDisconnect_ = std::move(h); }

	// One-time enrollment (blocking, call before run()): sends token + CSR + device-key evidence
	// over a server-authenticated TLS connection, answers the server's attestation challenge and
	// stores the issued certificate. Throws on failure.
	void enroll(const std::string& token);

	// Blocks: connects with mutual TLS and reconnects (exponential backoff + jitter)
	// whenever the connection is lost, until stop() is called.
	void run();
	void stop();  // thread-safe

	// Thread-safe. Queued for the current connection; dropped (and logged) if not connected.
	void send(std::string message);
	// false if the message could not be handed to a live connection (not connected / send failed)
	bool send(unsigned char* buffer, size_t size);

	asio::io_context& io() { return ioc_; }

private:
	asio::awaitable<void> runLoop();
	asio::awaitable<void> enrollCo(std::string token);
	asio::awaitable<std::shared_ptr<Channel>> connectTls(bool mutual);
	// Reads and verifies the server's ML-DSA proof of this TLS session; returns its nonce.
	asio::awaitable<std::string> verifyServer(Channel& ch);
	asio::awaitable<void> authenticate(Channel& ch);
	asio::ssl::context makeContext(bool mutual);

	CertificateManager& certs_;
	DeviceKeyManager& devkey_;
	TaskVerifier verifier_;
	std::string host_;
	uint16_t port_;
	asio::io_context ioc_;
	asio::steady_timer retry_;
	std::function<void()> onConnect_, onDisconnect_;

	// io thread only:
	std::atomic<std::shared_ptr<Channel>> channel_;     // established connection (send() target)
	std::shared_ptr<Channel> connecting_;  // connection being set up (so stop() can abort it)
	bool stopping_ = false;

public:
	// Inherited via IMessageHandler
	void ReceivedMessage(uint64_t clientID, unsigned char* data, size_t size) override;
#pragma push_macro("SendMessage")
#undef SendMessage
	bool SendMessage(FormID clientFormID, unsigned char* data, size_t size) override;

#pragma pop_macro("SendMessage")
};
