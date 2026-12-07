#pragma once

#include "server.h"
#include "Settings.h"

namespace PoolServer
{
	class ServerController
	{
	private:
		Server* _server = nullptr;

		void OnDisconnect(std::shared_ptr<Client> client);
		void OnConnect(std::shared_ptr<Client> client);
		void OnMessage(std::shared_ptr<Client> client, const std::string& message);

	public :
		static ServerController* GetSingleton();

		void StartServer(std::shared_ptr<Settings> settings);

		void StopServer();
	};
}
