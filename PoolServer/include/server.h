#pragma once
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "CommonLib/Network/CertificateManager.h"
#include "CommonLib/Network/Channel.h"
#include "CommonLib/Network/DeviceKey.h"
#include "CommonLib/Network/DeviceRegistry.h"
#include "CommonLib/Network/PqSign.h"
#include "CommonLib/Network/TaskSigning.h"

using Channel = CommonLib::Network::Channel;
using CertificateManager = CommonLib::Network::CertificateManager;
using DeviceRegistry = CommonLib::Network::DeviceRegistry;
using DeviceRecord = CommonLib::Network::DeviceRecord;
using TrustLevel = CommonLib::Network::TrustLevel;
using TaskSigner = CommonLib::Network::TaskSigner;
using PqKey = CommonLib::Network::PqKey;

// Server-side view of one connected, authenticated client. This is what your
// message handler receives. All identity fields come from the client's verified
// certificate and device record - they cannot be influenced by anything the client sends.
class Client
{
public:
	Client(std::shared_ptr<Channel> channel, uint64_t id, std::string fingerprint, std::string name, std::string address, TrustLevel trust, std::string role = CommonLib::Network::kRoleAgent, bool local = false) : channel_(std::move(channel)), id_(std::move(id)), fingerprint_(std::move(fingerprint)), name_(std::move(name)),
																													address_(std::move(address)), trust_(trust), role_(std::move(role)), local_(local) {}

	const uint64_t& id() const { return id_; }            // SHA-256 fingerprint of its certificate
	const std::string& fingerprint() { return fingerprint_; }
	const std::string& name() const { return name_; }        // CN, assigned by the server at enrollment
	const std::string& address() const { return address_; }  // ip:port (informational only)
	TrustLevel trust() const { return trust_; }              // how well its device key was verified at enrollment
	// "agent" (headless machine, executes signed tasks) or "client" (UI application, a user logs in). Decided by the enrollment token.
	const std::string& role() const { return role_; }
	bool isAgent() const { return role_ == CommonLib::Network::kRoleAgent; }
	// The connection comes from the machine the server itself runs on.
	bool isLocal() const { return local_; }
	// how long this connection has been up
	uint64_t connectedSeconds() const { return (uint64_t)std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - connected_).count(); }

	void send(unsigned char* buffer, size_t size) { channel_->send(buffer, size); }  // thread-safe, queued
	void disconnect() { channel_->close(); }                                // thread-safe

	tcp::endpoint GetRemoteEndpoint() { return channel_->GetRemoteEndpoint(); }

private:
	std::shared_ptr<Channel> channel_;
	uint64_t id_;
	std::string fingerprint_, name_, address_;
	TrustLevel trust_;
	std::string role_;
	bool local_ = false;
	std::chrono::steady_clock::time_point connected_ = std::chrono::steady_clock::now();
};

class Server
{
public:
	using ClientHandler = std::function<void(std::shared_ptr<Client>)>;
	// A second connection arrived for a client name that is already connected (possible clone).
	using DuplicateHandler = std::function<void(const std::string& name, const std::string& rejectedAddr, const std::string& existingAddr)>;

	// Builds the TLS context from the files managed by `certs` and binds the port.
	// `serverPq` is the server's ML-DSA-65 identity key: on every connection the server signs
	// the TLS session with it, and clients (which pin its public key) verify that signature
	// before sending anything. Together with the TLS certificate this gives hybrid
	// (classical + post-quantum) server authentication.
	// Throws on missing/invalid certificates or if the port is unavailable.
	Server(CertificateManager& certs, DeviceRegistry& devices, const PqKey& serverPq, uint16_t port);

	void onConnect(ClientHandler h) { onConnect_ = std::move(h); }
	void onDisconnect(ClientHandler h) { onDisconnect_ = std::move(h); }
	void onDuplicate(DuplicateHandler h) { onDuplicate_ = std::move(h); }

	// SAN used when the server certificate is re-issued while running (see maintenanceLoop).
	void setServerSan(std::string san) { san_ = std::move(san); }
	// Refuse clients (at enrollment and at every connect) whose device key was verified less well.
	void setMinTrust(TrustLevel t) { minTrust_ = t; }
	// Enables sendTask(). Not owned.
	void setTaskSigner(TaskSigner* s) { signer_ = s; }

	// Signs `payload` for exactly this client and sends it. Call on the io thread.
	// Returns false if no TaskSigner is configured.
	bool sendTask(const std::shared_ptr<Client>& client, const unsigned char* payload, size_t size,
		std::chrono::seconds ttl = std::chrono::seconds(300));

	// Revokes a certificate fingerprint or a client name and drops matching live connections.
	// Thread-safe.
	void revoke(const std::string& fingerprintOrName, const std::string& reason);

	// Blocks, running the io_context on the calling thread. All handlers are invoked on
	// this thread, so they need no locking (but must not block for long).
	void run();
	void stop();  // thread-safe; run() returns once all connections are closed

	asio::io_context& io() { return ioc_; }

	// Snapshot of currently connected clients. Call from a handler / the io thread.
	std::vector<std::shared_ptr<Client>> clients() const
	{
		std::vector<std::shared_ptr<Client>> v;
		v.reserve(byName_.size());
		for (const auto& [n, c] : byName_)
			v.push_back(c);
		return v;
	}

private:
	asio::awaitable<void> acceptLoop();
	asio::awaitable<void> maintenanceLoop();
	asio::awaitable<void> handleConnection(tcp::socket socket);
	asio::awaitable<void> handleEnrollment(Channel& ch, const std::string& addr);
	// Sends {nonce, ML-DSA signature of this TLS session by the server's pinned PQ key}; returns the nonce.
	asio::awaitable<std::string> sendServerProof(Channel& ch);
	// Device-key challenge-response + hello/renewal exchange, before the session is accepted.
	asio::awaitable<void> authenticateDevice(Channel& ch, const DeviceRecord& rec, const std::string& certFp, X509* peer);

	void loadServerCredentials();
	void refreshServerCert();
	void sweepRevoked();

	CertificateManager& certs_;
	DeviceRegistry& devices_;
	const PqKey& pq_;
	asio::io_context ioc_;
	std::shared_ptr<asio::ssl::context> ctx_;  // shared with every Channel (keepAlive)
	tcp::acceptor acceptor_;
	asio::steady_timer maint_;
	ClientHandler onConnect_, onDisconnect_;
	DuplicateHandler onDuplicate_;
	std::unordered_map<std::string, std::shared_ptr<Client>> byName_;  // at most one live session per client name
	size_t preAuth_ = 0;  // connections still in handshake / enrollment
	std::string san_;
	TrustLevel minTrust_ = TrustLevel::Unattested;
	TaskSigner* signer_ = nullptr;
	bool stopping_ = false;
};
