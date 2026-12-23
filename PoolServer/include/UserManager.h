#pragma once

#include <chrono>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include "CommonLib/Network/UserMessages.h"
#include "Objects/User.h"

namespace ServerN
{
	/// <summary>
	/// Owns the user accounts (User forms in the server's data) and the logins of the connected UI clients.
	/// All authorization decisions about accounts are made here:
	///
	///  - "Administrator" is created automatically, has every permission (including Root) and can only log in
	///    from the machine the server runs on.
	///  - Creating users needs CreateNewUser.
	///  - Granting permissions (when creating or later) needs GrantUserPermissions, and only permissions the granting
	///    user has themselves can be granted. GrantUserPermissions itself can only be granted by "Administrator";
	///    that is what makes a user an admin. Root can never be granted.
	/// </summary>
	class UserManager
	{
	public:
		struct Result
		{
			CommonLib::Network::UserResult result = CommonLib::Network::UserResult::ServerError;
			uint64_t permissions = 0;
			std::string message;
		};

		static UserManager* GetSingleton();

		void SetData(std::shared_ptr<CommonLib::IData> data);

		/// <summary>
		/// Creates the default Administrator account if it does not exist yet.
		/// Returns the freshly generated password if (and only if) the account was created now, else an empty string.
		/// The password is not stored anywhere in clear text: show it to the operator once.
		/// </summary>
		std::string EnsureAdministrator();
		/// <summary>
		/// Sets a new random password for Administrator (creating the account if needed) and returns it.
		/// </summary>
		std::string ResetAdministratorPassword();

		/// <summary>
		/// [isLocal]: the connection comes from the machine the server runs on.
		/// </summary>
		Result Login(uint64_t connectionID, bool isLocal, const std::string& username, const std::string& password);
		Result CreateUser(uint64_t connectionID, const std::string& username, const std::string& fullname, const std::string& password, uint64_t permissions);
		Result GrantPermissions(uint64_t connectionID, const std::string& username, uint64_t permissions);
		/// <summary>
		/// Needs DeleteUser. Never the default Administrator, never oneself. Deleting an admin (GrantUserPermissions)
		/// is reserved for the Administrator, and nobody can delete a user who has permissions they lack themselves.
		/// The deleted user's logins are ended.
		/// </summary>
		Result DeleteUser(uint64_t connectionID, const std::string& username);
		/// <summary>
		/// Needs one of the user management permissions (create / grant / delete / change credentials).
		/// </summary>
		Result ListUsers(uint64_t connectionID, std::vector<CommonLib::Network::Functions::Server::UserInfo>& out);
		/// <summary>
		/// Result Ok with the permissions of the user logged in on [connectionID], or NotLoggedIn.
		/// </summary>
		Result Authorize(uint64_t connectionID);
		/// <summary>
		/// Lower case name of the user logged in on [connectionID] (empty if nobody)
		/// </summary>
		std::string SessionName(uint64_t connectionID);
		/// <summary>
		/// Ends the login of the connection (the connection itself and its failure counters stay as they are).
		/// </summary>
		Result Logout(uint64_t connectionID);
		uint32_t UserCount();

		/// <summary>
		/// Forgets the login of a connection that went away.
		/// </summary>
		void EndSession(uint64_t connectionID);

	private:
		struct Failures
		{
			int count = 0;
			std::chrono::steady_clock::time_point lockedUntil{};
		};

		static constexpr int kMaxFailures = 5;
		static constexpr auto kLockDuration = std::chrono::minutes(5);

		std::mutex _mutex;
		std::shared_ptr<CommonLib::IData> _data;
		/// <summary>
		/// connection id -> lower case user name
		/// </summary>
		std::unordered_map<uint64_t, std::string> _sessions;
		std::unordered_map<std::string, Failures> _userFailures;
		std::unordered_map<uint64_t, Failures> _connectionFailures;

		// all of these expect _mutex to be held
		CommonLib::Ref<User> Find(const std::string& username);
		CommonLib::Ref<User> SessionUser(uint64_t connectionID);
		/// <summary>
		/// Whether [requester] may hand out [extra] (already stripped of the default permissions).
		/// </summary>
		Result CheckGrant(User& requester, uint64_t requested, uint64_t& extra);
		static bool Locked(const Failures& f);
		static void Fail(Failures& f);
		void Persist();
		std::string SetupAdministrator(CommonLib::Ref<User> user);

		static std::string Lower(std::string s);
		static bool ValidUserName(const std::string& name);
		static bool ValidFullName(const std::string& name);
	};
}
