#include "ServerController.h"

#include "Network/server.h"

using namespace CommonLib::Network;

namespace PoolServer
{
	using namespace Network;

	void ServerController::SignalHandler(const error_code& code, int signal)
	{
		if (_server) {
			_server->stop();
			_server = nullptr;
		}
		if (_serverThread.joinable()) {
			_serverThread.request_stop();
			_serverThread.detach();
		}
		if (_certs)
		{
			delete _certs;
			_certs = nullptr;
		}

		// maybe try to save
	}

	void ServerController::OnClientConnected(std::shared_ptr<Client> client)
	{
		loginfo("{}", "[server] '" + client->name() + "' connected from " + client->address() + " (id " +
						  client->id().substr(0, 16) + "...)");
	}

	void ServerController::OnClientDisconnect(std::shared_ptr<Client> client)
	{
		loginfo("[server] '{}' disconnected", client->name());
	}

	ServerController* ServerController::GetSingleton()
	{
		static ServerController controller;
		return std::addressof(controller);
	}

	bool ServerController::StartServer(std::shared_ptr<Settings> settings)
	{
		_settings = settings;
		try {
			_certs = new CertificateManager(settings->GetCertificatePath());
			const uint16_t port = settings->GetPort();

			// 1. Certificate bootstrap: CA and server certificate are created on first start.
			const char* san = std::getenv("SERVER_SAN");
			_certs->ensureCA();
			_certs->ensureServerCert(san ? san : "DNS:localhost,IP:127.0.0.1");

			// 3. Run the server. This handler is called for EVERY message from an authenticated
			//    client, with an object identifying the client and the message itself.
			_server = new Server(*_certs, port, [](std::shared_ptr<Client> client, const std::string& message) {
				loginfo("[server] <{}> {}", client->name(), message);
				// client.id() / client.name() come from the verified certificate - never from `message`.
				client->send("ACK: " + message);  // reply to exactly this client
			});

			// setup client connect callback
			_server->onConnect([this](std::shared_ptr<Client> c) {
				OnClientConnected(c);
			});
			// setup client disconnect callback
			_server->onDisconnect([this](std::shared_ptr<Client> c) { OnClientDisconnect(c); });

			_serverThread = std::jthread([this]() {
				// init signal handlers
				asio::signal_set signals(_server->io(), SIGINT, SIGTERM);
				signals.async_wait([this](const error_code& code, int signal) { SignalHandler(code, signal); });

				// run server
				_server->run();
			});
			return true;
		} catch (const std::exception& e) {
			logcritical("fatal: {}", e.what());
			return false;
		}
	}
	std::string ServerController::IssueEnrollmentToken(std::string name)
	{
		if (_certs)
			return _certs->createEnrollmentToken(name);
		else {
			logwarn("Cannot issue enrollment token as there is no active CertificateManager");
			return "";
		}
	}
	void ServerController::Wait()
	{
		while (_server != nullptr && _server->isRunning())
			std::this_thread::sleep_for(1000ms);
	}
}
