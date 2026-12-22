#pragma once

#include "server.h"
#include "Settings.h"

namespace ServerN
{
	class ServerController
	{
	private:
		Server* _server = nullptr;
		// waits for SIGINT/SIGTERM; it keeps the io context running, so RequestStop has to cancel it
		std::shared_ptr<asio::signal_set> _signals;

		void OnDisconnect(std::shared_ptr<Client> client);
		void OnConnect(std::shared_ptr<Client> client);
		void OnMessage(std::shared_ptr<Client> client, const std::string& message);

	public :
		static ServerController* GetSingleton();

		void StartServer(std::shared_ptr<Settings> settings);

		void StopServer();
		/// <summary>
		/// Ends the accept loop and the connections; StartServer returns afterwards. Any thread.
		/// </summary>
		void RequestStop();
	};
}
