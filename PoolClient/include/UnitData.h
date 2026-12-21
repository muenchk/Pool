#pragma once

#include <chrono>
#include <mutex>
#include <string>
#include <vector>

#include "CommonLib/Network/UnitMessages.h"

namespace ClientN
{
	/// <summary>
	/// What the UI client knows about the pools and computers, as last reported by the server, and the outcome of the
	/// last change it asked for. Written by the network thread, read by the UI thread.
	/// </summary>
	class UnitData
	{
	public:
		using UnitInfo = CommonLib::Network::Functions::Server::UnitInfo;

		struct Units
		{
			bool valid = false;
			std::string status;
			std::vector<UnitInfo> units;
			std::chrono::steady_clock::time_point received{};
		};

		struct Action
		{
			/// <summary>
			/// a change was sent and not answered yet
			/// </summary>
			bool busy = false;
			/// <summary>
			/// text of the last answer, empty if it succeeded
			/// </summary>
			std::string error;
			/// <summary>
			/// counts the answers, so the UI notices a new one
			/// </summary>
			uint64_t answers = 0;
		};

		static UnitData* GetSingleton();

		Units GetUnits();
		Action GetAction();

		/// <summary>
		/// True if the units should be requested again: none is on its way (or it has been too long), and the last one is older than [interval].
		/// </summary>
		bool UnitsDue(std::chrono::seconds interval);
		void UnitsRequested();
		void OnUnits(const CommonLib::Network::Functions::Server::ListUnitsResponse& response);

		void ActionStarted();
		/// <summary>
		/// [message] is shown when the result is not Ok.
		/// </summary>
		void OnAction(CommonLib::Network::UserResult result, const std::string& message);

		/// <summary>
		/// Forget everything (the connection changed).
		/// </summary>
		void Reset();

	private:
		std::mutex _mutex;
		Units _units;
		Action _action;
		bool _pending = false;
		std::chrono::steady_clock::time_point _asked{};
	};
}
