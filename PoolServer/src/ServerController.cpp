#include "ServerController.h"

namespace PoolServer
{
	void ServerController::OnDisconnect(std::shared_ptr<Client> client)
	{
		loginfo("[server] '{}' disconnected", client->name());
	}
	void ServerController::OnConnect(std::shared_ptr<Client> client)
	{
		loginfo("{}", "[server] '" + client->name() + "' connected from " + client->address() + " (id " +
						  client->id().substr(0, 16) + "...)");
	}
	void ServerController::OnMessage(std::shared_ptr<Client> client, const std::string& message)
	{
		loginfo("[server] <{}> {}", client->name(), message);
		// client.id() / client.name() come from the verified certificate - never from `message`.
		client->send("ACK: " + message);  // reply to exactly this client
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
			certs.ensureCA();
			certs.ensureServerCert(san ? san : "DNS:localhost,IP:127.0.0.1");

			// 3. Run the server. This handler is called for EVERY message from an authenticated
			//    client, with an object identifying the client and the message itself.
			_server = new Server(certs, port, [this](std::shared_ptr<Client> client, const std::string& message) {
				OnMessage(client, message);
			});

			_server->onConnect([this](std::shared_ptr<Client> c) {
				OnConnect(c);
			});
			_server->onDisconnect([this](std::shared_ptr<Client> c) { OnDisconnect(c); });

			asio::signal_set signals(_server->io(), SIGINT, SIGTERM);
			signals.async_wait([server = _server](const error_code&, int) { server->stop(); });

			_server->run();
		} catch (const std::exception& e) {
			logcritical("fatal: {}", e.what());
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
