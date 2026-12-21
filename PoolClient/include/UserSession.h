#pragma once

#include <chrono>
#include <cstdint>
#include <mutex>
#include <string>

#include "CommonLib/Network/UserMessages.h"

namespace ClientN
{
	/// <summary>
	/// Login state of this UI client, as last reported by the server. The server remembers the login per connection,
	/// so it is reset whenever the connection drops. Written by the network thread, read by the UI thread.
	/// </summary>
	class UserSession
	{
	public:
		struct State
		{
			bool loggedIn = false;
			std::string username;
			/// <summary>
			/// permissions of the logged in user as the server reported them (the server enforces them, this is for the UI)
			/// </summary>
			uint64_t permissions = 0;
			/// <summary>
			/// a request is on its way
			/// </summary>
			bool busy = false;
			/// <summary>
			/// result of the last request, for display
			/// </summary>
			std::string status;

			bool Has(uint64_t permission) const;
			bool IsAdministrator() const;
		};

		static UserSession* GetSingleton();

		State Get();

		void Reset(const std::string& status = "");
		void BeginRequest();
		// [username] is the one the matching login request was sent for (kept with the request, see Communication)
		void OnLoginResponse(const std::string& username, CommonLib::Network::UserResult result, uint64_t permissions, const std::string& message);
		void OnCreateResponse(CommonLib::Network::UserResult result, uint64_t permissions, const std::string& message);
		void OnGrantResponse(CommonLib::Network::UserResult result, uint64_t permissions, const std::string& message);
		void OnDeleteResponse(CommonLib::Network::UserResult result, const std::string& message);

	private:
		std::mutex _mutex;
		State _state;
		std::chrono::steady_clock::time_point _busySince;
	};
}
