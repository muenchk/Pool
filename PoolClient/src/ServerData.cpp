#include "ServerData.h"

namespace ClientN
{
	using CommonLib::Network::UserResult;

	ServerData* ServerData::GetSingleton()
	{
		static ServerData data;
		return std::addressof(data);
	}

	ServerData::Overview ServerData::GetOverview()
	{
		std::lock_guard<std::mutex> lock(_mutex);
		return _overview;
	}

	ServerData::Users ServerData::GetUsers()
	{
		std::lock_guard<std::mutex> lock(_mutex);
		return _users;
	}

	bool ServerData::OverviewDue(std::chrono::seconds interval)
	{
		std::lock_guard<std::mutex> lock(_mutex);
		const auto now = std::chrono::steady_clock::now();
		// an answer that never comes must not stop us from asking again
		if (_overviewPending && now - _overviewAsked < std::chrono::seconds(10))
			return false;
		return !_overview.valid || now - _overview.received >= interval;
	}

	void ServerData::OverviewRequested()
	{
		std::lock_guard<std::mutex> lock(_mutex);
		_overviewPending = true;
		_overviewAsked = std::chrono::steady_clock::now();
	}

	void ServerData::OnOverview(const OverviewResponse& response)
	{
		std::lock_guard<std::mutex> lock(_mutex);
		_overviewPending = false;
		if (response.result == UserResult::Ok) {
			_overview.valid = true;
			_overview.status.clear();
			_overview.data = response;
			_overview.received = std::chrono::steady_clock::now();
		} else {
			_overview.status = response.message.empty() ? std::string(toString(response.result)) : response.message;
		}
	}

	void ServerData::UsersRequested()
	{
		std::lock_guard<std::mutex> lock(_mutex);
		_users.status = "loading users...";
	}

	void ServerData::OnUsers(const CommonLib::Network::Functions::Server::ListUsersResponse& response)
	{
		std::lock_guard<std::mutex> lock(_mutex);
		if (response.result == UserResult::Ok) {
			_users.valid = true;
			_users.status.clear();
			_users.users = response.users;
		} else {
			_users.status = response.message.empty() ? std::string(toString(response.result)) : response.message;
		}
	}

	void ServerData::Reset()
	{
		std::lock_guard<std::mutex> lock(_mutex);
		_overview = {};
		_users = {};
		_overviewPending = false;
	}
}
