#pragma once

#include "Settings.h"
#include "Network/server.h"

using json = nlohmann::json;

namespace PoolServer
{
	using namespace Network;

	class ServerController
	{
	private:
		std::jthread _serverThread;

		Server* _server = nullptr;

		CertificateManager* _certs = nullptr;

		std::shared_ptr<Settings> _settings;

	private:
		void SignalHandler(const error_code& code, int signal);

		void OnClientConnected(std::shared_ptr<Client> client);

		void OnClientDisconnect(std::shared_ptr<Client> client);

	public:
		static ServerController* GetSingleton();

		bool StartServer(std::shared_ptr<Settings> settings);

		std::string IssueEnrollmentToken(std::string name);

		void Wait();
	};
}
