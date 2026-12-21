#include "UnitData.h"

namespace ClientN
{
	using CommonLib::Network::UserResult;

	UnitData* UnitData::GetSingleton()
	{
		static UnitData data;
		return std::addressof(data);
	}

	UnitData::Units UnitData::GetUnits()
	{
		std::lock_guard<std::mutex> lock(_mutex);
		return _units;
	}

	UnitData::Action UnitData::GetAction()
	{
		std::lock_guard<std::mutex> lock(_mutex);
		return _action;
	}

	bool UnitData::UnitsDue(std::chrono::seconds interval)
	{
		std::lock_guard<std::mutex> lock(_mutex);
		const auto now = std::chrono::steady_clock::now();
		// an answer that never comes must not stop us from asking again
		if (_pending && now - _asked < std::chrono::seconds(10))
			return false;
		return !_units.valid || now - _units.received >= interval;
	}

	void UnitData::UnitsRequested()
	{
		std::lock_guard<std::mutex> lock(_mutex);
		_pending = true;
		_asked = std::chrono::steady_clock::now();
	}

	void UnitData::OnUnits(const CommonLib::Network::Functions::Server::ListUnitsResponse& response)
	{
		std::lock_guard<std::mutex> lock(_mutex);
		_pending = false;
		if (response.result == UserResult::Ok) {
			_units.valid = true;
			_units.status.clear();
			_units.units = response.units;
			_units.received = std::chrono::steady_clock::now();
		} else {
			// keep the last good list on screen, only say why it is not up to date
			_units.status = response.message.empty() ? std::string(toString(response.result)) : response.message;
			_units.received = std::chrono::steady_clock::now();
		}
	}

	void UnitData::ActionStarted()
	{
		std::lock_guard<std::mutex> lock(_mutex);
		_action.busy = true;
		_action.error.clear();
	}

	void UnitData::OnAction(UserResult result, const std::string& message)
	{
		std::lock_guard<std::mutex> lock(_mutex);
		_action.busy = false;
		_action.answers++;
		_action.error = result == UserResult::Ok ? std::string() : (message.empty() ? std::string(toString(result)) : message);
	}

	void UnitData::Reset()
	{
		std::lock_guard<std::mutex> lock(_mutex);
		_units = {};
		_action = {};
		_pending = false;
	}
}
