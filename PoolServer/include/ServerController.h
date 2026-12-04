#pragma once

#include "server.h"
#include "Settings.h"

namespace PoolServer
{
	class ServerController
	{
	private:
		Server* _server = nullptr;

	public :
		static ServerController* GetSingleton();

		void StartServer(std::shared_ptr<Settings> settings);

		void StopServer();
	};
}
