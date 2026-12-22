#include "ServerController.h"

#include <algorithm>
#include <cstdlib>

#include "CommonLib/Network/FileUtil.h"
#include "MessageHandler.h"

namespace ServerN
{
	void ServerController::OnDisconnect(std::shared_ptr<Client> client)
	{
		loginfo("[server] '{}' ({}) disconnected", client->name(), client->role());
		MessageHandler::GetSingleton()->UnregisterClient(client->id());
	}
	void ServerController::OnConnect(std::shared_ptr<Client> client)
	{
		loginfo("{}", "[server] " + client->role() + " '" + client->name() + "' connected from " + client->address() + (client->isLocal() ? " (local)" : "") + " (id " +
						  std::to_string(client->id()) + "..., device key: " + CommonLib::Network::toString(client->trust()) + ")");
		// Make the connection known to the message handler: agents become Computers, UI clients stay users.
		MessageHandler::GetSingleton()->RegisterClient(client, client->id());

		if (!client->isAgent())
			return;  // UI clients never get tasks
		// Example: tasks are signed per agent, expire, and cannot be replayed or redirected.
		// Gate sensitive tasks on client->trust() if some agents have weaker device keys.
		if (_server) {
			std::string mesOut = "hello from a signed task";
			_server->sendTask(client, reinterpret_cast<unsigned char*>(mesOut.data()), mesOut.size(), std::chrono::seconds(60));
		}
	}
	ServerController* ServerController::GetSingleton()
	{
		static ServerController controller;
		return std::addressof(controller);
	}
	void ServerController::StartServer(std::shared_ptr<Settings> settings)
	{
		try {
			CertificateManager certs(settings->GetCertificatePath());
			const uint16_t port = settings->GetPort();

			// 1. Certificate bootstrap: CA and server certificate are created on first start.
			const char* san = std::getenv("SERVER_SAN");
			const std::string serverSan = san ? san : "DNS:localhost,IP:127.0.0.1";
			certs.ensureCA();
			certs.ensureServerCert(serverSan);

			// 2. Device registry (which machine key belongs to which client) and the task signing key.
			//    For real protection create task_signing.key on an offline machine and keep only
			//    its public half here; sendTask() then needs signing elsewhere.
			DeviceRegistry devices(certs.dir());
			//    Task keys are a hybrid pair (Ed25519 + ML-DSA-65) with a name, so they can be rotated.
			const char* keyName = std::getenv("FLEET_TASK_KEY_NAME");
			TaskSigner signer = TaskSigner::loadOrCreate(certs.dir() / "task_signing", keyName ? keyName : "default");

			//    The server's own ML-DSA-65 identity key. Clients pin server_pq.pub (provision it
			//    together with ca.crt) and verify the server's signature on every connection.
			PqKey serverPq = PqKey::loadOrCreate(certs.dir() / "server_pq.key");
			CommonLib::Network::writeFile(certs.dir() / "server_pq.pub", serverPq.publicKeyPem(), 0644);

			// 3. Run the server. This handler is called for EVERY message from an authenticated
			//    client, with an object identifying the client and the message itself.
			_server = new Server(certs, devices, serverPq, port);
			_server->setServerSan(serverSan);
			_server->setTaskSigner(&signer);
			// 0 = any, 1 = TPM, 2 = TPM with vendor-certified EK
			_server->setMinTrust(settings->GetMinClientTrustLevel());
			_server->onDuplicate([](const std::string& name, const std::string& rejected, const std::string& existing) {
				logwarn("[server] possible clone of '{}': {} vs {}", name, rejected, existing);
			});

			_server->onConnect([this](std::shared_ptr<Client> c) {
				OnConnect(c);
			});
			_server->onDisconnect([this](std::shared_ptr<Client> c) { OnDisconnect(c); });

			_signals = std::make_shared<asio::signal_set>(_server->io(), SIGINT, SIGTERM);
			_signals->async_wait([server = _server](const error_code& ec, int) {
				if (!ec)
					server->stop();
			});

			_server->run();
		} catch (const std::exception& e) {
			logcritical("fatal: {}", e.what());
		}
	}
	void ServerController::RequestStop()
	{
		if (_server) {
			asio::post(_server->io(), [signals = _signals] {
				if (signals)
					signals->cancel();
			});
			_server->stop();
		}
	}
	void ServerController::StopServer()
	{
		if (_server) {
			_server->stop();
			delete _server;
			_server = nullptr;
		}
	}
}
