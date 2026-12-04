#include "ServerController.h"

namespace PoolServer
{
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
			_server = new Server(certs, port, [](std::shared_ptr<Client> client, const std::string& message) {
				loginfo("[server] <{}> {}", client->name(), message);
				// client.id() / client.name() come from the verified certificate - never from `message`.
				client->send("ACK: " + message);  // reply to exactly this client
			});

			_server->onConnect([](std::shared_ptr<Client> c) {
				loginfo("{}", "[server] '" + c->name() + "' connected from " + c->address() + " (id " +
								  c->id().substr(0, 16) + "...)");
			});
			_server->onDisconnect([](std::shared_ptr<Client> c) { loginfo("[server] '{}' disconnected", c->name()); });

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
