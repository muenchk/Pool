#pragma once

#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "CommonLib/Network/UnitMessages.h"

namespace CommonLib
{
	class IData;
}

namespace ServerN
{
	/// <summary>
	/// Owns the organization of the computers: pools (Pool forms) that contain computers and other pools.
	/// All rules about them are decided here, for the logged in user of a UI connection:
	///
	///  - Looking at the units needs ViewDevices, changing them needs ManageUnits (Root has both).
	///  - A computer or pool is in at most one pool. Pools can be nested, but never into themselves or a pool they contain.
	///  - Pool names are 1 to 64 printable characters and unique among the pools of the same parent.
	///  - Only an empty pool can be deleted.
	/// </summary>
	class UnitManager
	{
	public:
		struct Result
		{
			CommonLib::Network::UserResult result = CommonLib::Network::UserResult::ServerError;
			std::string message;
			/// <summary>
			/// the unit the request was about (the new pool for CreatePool)
			/// </summary>
			CommonLib::FormID unit = 0;
		};

		static UnitManager* GetSingleton();

		void SetData(std::shared_ptr<CommonLib::IData> data);

		Result List(uint64_t connectionID, std::vector<CommonLib::Network::Functions::Server::UnitInfo>& out);
		Result CreatePool(uint64_t connectionID, CommonLib::FormID parent, const std::string& name);
		Result RenamePool(uint64_t connectionID, CommonLib::FormID pool, const std::string& name);
		Result DeletePool(uint64_t connectionID, CommonLib::FormID pool);
		/// <summary>
		/// [newParent] 0: out of its pool (a computer is then "not assigned", a pool is a top level pool).
		/// </summary>
		Result MoveUnit(uint64_t connectionID, CommonLib::FormID unit, CommonLib::FormID newParent);

	private:
		std::mutex _mutex;
		std::shared_ptr<CommonLib::IData> _data;

		// [permission] 0: just logged in. All of these expect _mutex to be held.
		Result Authorize(uint64_t connectionID, uint64_t permission);
		void Persist();
		static bool ValidPoolName(const std::string& name);
	};
}
