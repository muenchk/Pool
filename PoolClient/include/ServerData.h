#pragma once

#include <chrono>
#include <mutex>
#include <string>
#include <vector>

#include "CommonLib/Network/UserMessages.h"
#include "CommonLib/Network/ServerMessages.h"

namespace ClientN
{
	/// <summary>
	/// What the UI client knows about the server besides the login: the overview statistics and the user list, as last
	/// reported by the server. Written by the network thread, read by the UI thread.
	/// </summary>
	class ServerData
	{
	public:
		using OverviewResponse = CommonLib::Network::Functions::Server::OverviewResponse;
		using UserInfo = CommonLib::Network::Functions::Server::UserInfo;

		struct Overview
		{
			/// <summary>
			/// at least one answer has arrived since the connection was made
			/// </summary>
			bool valid = false;
			std::string status;
			OverviewResponse data;
			std::chrono::steady_clock::time_point received{};
		};

		struct Users
		{
			bool valid = false;
			std::string status;
			std::vector<UserInfo> users;
		};

		static ServerData* GetSingleton();

		Overview GetOverview();
		Users GetUsers();

		/// <summary>
		/// True if a new overview should be requested: none is on its way (or it has been too long), and the last one is older than [interval].
		/// </summary>
		bool OverviewDue(std::chrono::seconds interval);
		void OverviewRequested();
		void OnOverview(const OverviewResponse& response);

		void UsersRequested();
		void OnUsers(const CommonLib::Network::Functions::Server::ListUsersResponse& response);

		/// <summary>
		/// Forget everything (the connection changed).
		/// </summary>
		void Reset();

	private:
		std::mutex _mutex;
		Overview _overview;
		Users _users;
		bool _overviewPending = false;
		std::chrono::steady_clock::time_point _overviewAsked{};
	};
}
