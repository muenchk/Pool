#include "UserSession.h"

#include "CommonLib/Permissions.h"

namespace ClientN
{
	using CommonLib::Network::UserResult;
	using CommonLib::UserPermissions;

	bool UserSession::State::Has(uint64_t permission) const
	{
		if (!loggedIn)
			return false;
		if (permissions & UserPermissions::Root)
			return true;
		return (permissions & permission) == permission;
	}

	bool UserSession::State::IsAdministrator() const
	{
		return loggedIn && username == CommonLib::kAdministratorName;
	}

	UserSession* UserSession::GetSingleton()
	{
		static UserSession session;
		return std::addressof(session);
	}

	UserSession::State UserSession::Get()
	{
		std::lock_guard<std::mutex> lock(_mutex);
		// never leave the UI waiting forever for an answer that is not coming
		if (_state.busy && std::chrono::steady_clock::now() - _busySince > std::chrono::seconds(20)) {
			_state.busy = false;
			_state.status = "no answer from the server (timed out)";
		}
		return _state;
	}

	void UserSession::Reset(const std::string& status)
	{
		std::lock_guard<std::mutex> lock(_mutex);
		_state = State{};
		_state.status = status;
	}

	void UserSession::BeginRequest()
	{
		std::lock_guard<std::mutex> lock(_mutex);
		_state.busy = true;
		_busySince = std::chrono::steady_clock::now();
		_state.status = "waiting for the server...";
	}

	void UserSession::OnLoginResponse(const std::string& username, UserResult result, uint64_t permissions, const std::string& message)
	{
		std::lock_guard<std::mutex> lock(_mutex);
		_state.busy = false;
		if (result == UserResult::Ok) {
			_state.loggedIn = true;
			_state.username = username;
			_state.permissions = permissions;
			_state.status = "logged in";
		} else {
			_state.loggedIn = false;
			_state.username.clear();
			_state.permissions = 0;
			_state.status = message;
		}
	}

	void UserSession::OnCreateResponse(UserResult result, uint64_t permissions, const std::string& message)
	{
		std::lock_guard<std::mutex> lock(_mutex);
		_state.busy = false;
		_state.status = result == UserResult::Ok ? "user created" : message;
	}

	void UserSession::OnDeleteResponse(UserResult result, const std::string& message)
	{
		std::lock_guard<std::mutex> lock(_mutex);
		_state.busy = false;
		_state.status = result == UserResult::Ok ? "user deleted" : message;
	}

	void UserSession::OnGrantResponse(UserResult result, uint64_t permissions, const std::string& message)
	{
		std::lock_guard<std::mutex> lock(_mutex);
		_state.busy = false;
		_state.status = result == UserResult::Ok ? "permissions granted" : message;
	}
}
