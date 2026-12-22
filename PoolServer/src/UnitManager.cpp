#include "UnitManager.h"
#include "PersistFlag.h"
#include "UserManager.h"
#include "MessageHandler.h"
#include "Objects/AdministrativeSchedule.h"

#include "CommonLib/Data.h"
#include "CommonLib/Network/Computer.h"
#include "CommonLib/Network/Pool.h"
#include "CommonLib/Permissions.h"

#include <algorithm>
#include <unordered_map>
#include <unordered_set>

using namespace CommonLib;
using namespace CommonLib::Network;

namespace ServerN
{
	using Perm = UserPermissions;

	namespace
	{
		bool Has(uint64_t have, uint64_t need)
		{
			return (have & Perm::Root) != 0 || (have & need) == need;
		}

		std::deque<Ref<Pool>> LivePools(IData& data)
		{
			std::deque<Ref<Pool>> pools;
			for (auto& pool : data.GetFormsOfType<Pool>())
				if (pool && !pool->IsDeleted())
					pools.push_back(pool);
			return pools;
		}

		// the pool a unit is in (nullptr: none)
		Ref<Pool> ParentOf(const std::deque<Ref<Pool>>& pools, FormID unit)
		{
			for (auto& pool : pools)
				if (pool->HasMember(unit))
					return pool;
			return nullptr;
		}

		UnitManager::Result Fail(UserResult r, const char* text)
		{
			UnitManager::Result result;
			result.result = r;
			result.message = text;
			return result;
		}
	}

	UnitManager* UnitManager::GetSingleton()
	{
		static UnitManager manager;
		return std::addressof(manager);
	}

	void UnitManager::SetData(std::shared_ptr<IData> data)
	{
		_data = data;
	}

	void UnitManager::Persist()
	{
		// the supervision loop in main saves within a second; saving here could block on a lock held by this thread's callers
		PersistFlag::GetSingleton()->Request();
	}

	bool UnitManager::ValidPoolName(const std::string& name)
	{
		if (name.empty() || name.size() > 64)
			return false;
		if (name.front() == ' ' || name.back() == ' ')
			return false;
		for (unsigned char c : name)
			if (c < 0x20 || c == 0x7f)
				return false;
		return true;
	}

	UnitManager::Result UnitManager::Authorize(uint64_t connectionID, uint64_t permission)
	{
		auto who = UserManager::GetSingleton()->Authorize(connectionID);
		Result r;
		if (who.result != UserResult::Ok) {
			r.result = who.result;
			return r;
		}
		if (!Has(who.permissions, permission)) {
			r.result = UserResult::NotAllowed;
			r.message = permission == Perm::ViewDevices ? "you may not view the computers (View devices permission)" : "you may not organize the computers (Manage units permission)";
			return r;
		}
		r.result = UserResult::Ok;
		return r;
	}

	UnitManager::Result UnitManager::List(uint64_t connectionID, std::vector<Functions::Server::UnitInfo>& out)
	{
		std::lock_guard<std::mutex> lock(_mutex);
		auto r = Authorize(connectionID, Perm::ViewDevices);
		if (r.result != UserResult::Ok)
			return r;

		const auto online = MessageHandler::GetSingleton()->OnlineComputers();
		const auto pools = LivePools(*_data);
		std::unordered_map<FormID, FormID> parents;
		for (auto& pool : pools)
			for (auto& member : pool->GetUnits())
				if (member)
					parents[member->GetFormID()] = pool->GetFormID();

		out.clear();
		for (auto& pool : pools) {
			Functions::Server::UnitInfo info;
			info.id = pool->GetFormID();
			info.isPool = true;
			info.name = pool->GetName();
			if (auto it = parents.find(info.id); it != parents.end())
				info.parent = it->second;
			out.push_back(std::move(info));
		}
		for (auto& computer : _data->GetFormsOfType<Computer>()) {
			if (!computer || computer->IsDeleted())
				continue;
			Functions::Server::UnitInfo info;
			info.id = computer->GetFormID();
			info.isPool = false;
			info.name = computer->GetName();
			info.os = computer->GetOS();
			info.address = computer->GetIPAddress().string();
			info.online = online.contains(info.id);
			if (auto it = parents.find(info.id); it != parents.end())
				info.parent = it->second;
			out.push_back(std::move(info));
		}
		r.result = UserResult::Ok;
		return r;
	}

	UnitManager::Result UnitManager::CreatePool(uint64_t connectionID, FormID parentID, const std::string& name)
	{
		std::lock_guard<std::mutex> lock(_mutex);
		auto r = Authorize(connectionID, Perm::ManageUnits);
		if (r.result != UserResult::Ok)
			return r;
		if (!ValidPoolName(name))
			return Fail(UserResult::InvalidArgument, "a pool name has 1 to 64 characters, without leading or trailing spaces");

		const auto pools = LivePools(*_data);
		Ref<Pool> parent;
		if (parentID != 0) {
			for (auto& pool : pools)
				if (pool->GetFormID() == parentID)
					parent = pool;
			if (!parent)
				return Fail(UserResult::NotFound, "the pool does not exist");
		}
		// unique among the pools next to it
		for (auto& pool : pools) {
			auto up = ParentOf(pools, pool->GetFormID());
			if ((up ? up->GetFormID() : 0) == parentID && pool->GetName() == name)
				return Fail(UserResult::AlreadyExists, "a pool with this name exists already in this place");
		}

		auto pool = _data->CreateForm<Pool>();
		if (!pool)
			return Fail(UserResult::ServerError, "cannot create the pool");
		pool->SetName(name);
		if (parent)
			parent->AddMember<OrganizationalUnit>(pool);
		Persist();
		loginfo("[units] pool '{}' created", name);
		r.result = UserResult::Ok;
		r.unit = pool->GetFormID();
		return r;
	}

	UnitManager::Result UnitManager::RenamePool(uint64_t connectionID, FormID poolID, const std::string& name)
	{
		std::lock_guard<std::mutex> lock(_mutex);
		auto r = Authorize(connectionID, Perm::ManageUnits);
		if (r.result != UserResult::Ok)
			return r;
		if (!ValidPoolName(name))
			return Fail(UserResult::InvalidArgument, "a pool name has 1 to 64 characters, without leading or trailing spaces");

		const auto pools = LivePools(*_data);
		Ref<Pool> target;
		for (auto& pool : pools)
			if (pool->GetFormID() == poolID)
				target = pool;
		if (!target)
			return Fail(UserResult::NotFound, "the pool does not exist");

		auto up = ParentOf(pools, poolID);
		const FormID parentID = up ? up->GetFormID() : 0;
		for (auto& pool : pools) {
			if (pool == target)
				continue;
			auto other = ParentOf(pools, pool->GetFormID());
			if ((other ? other->GetFormID() : 0) == parentID && pool->GetName() == name)
				return Fail(UserResult::AlreadyExists, "a pool with this name exists already in this place");
		}
		target->SetName(name);
		Persist();
		r.result = UserResult::Ok;
		r.unit = poolID;
		return r;
	}

	UnitManager::Result UnitManager::DeletePool(uint64_t connectionID, FormID poolID)
	{
		std::lock_guard<std::mutex> lock(_mutex);
		auto r = Authorize(connectionID, Perm::ManageUnits);
		if (r.result != UserResult::Ok)
			return r;

		const auto pools = LivePools(*_data);
		Ref<Pool> target;
		for (auto& pool : pools)
			if (pool->GetFormID() == poolID)
				target = pool;
		if (!target)
			return Fail(UserResult::NotFound, "the pool does not exist");
		if (!target->GetUnits().empty())
			return Fail(UserResult::NotAllowed, "the pool is not empty: move its computers and pools out first");

		if (auto up = ParentOf(pools, poolID))
			up->RemoveMember<OrganizationalUnit>(target);
		_data->DeleteFormRaw(target, false);
		if (auto schedule = AdministrativeSchedule::Get())
			schedule->RemoveSchedule(poolID);
		Persist();
		loginfo("[units] pool '{}' deleted", target->GetName());
		r.result = UserResult::Ok;
		r.unit = poolID;
		return r;
	}

	UnitManager::Result UnitManager::MoveUnit(uint64_t connectionID, FormID unitID, FormID newParentID)
	{
		std::lock_guard<std::mutex> lock(_mutex);
		auto r = Authorize(connectionID, Perm::ManageUnits);
		if (r.result != UserResult::Ok)
			return r;

		const auto pools = LivePools(*_data);
		Ref<OrganizationalUnit> unit;
		for (auto& pool : pools)
			if (pool->GetFormID() == unitID)
				unit = pool;
		if (!unit) {
			auto computer = _data->ResolveFormID<Computer>(unitID);
			if (computer && !computer->IsDeleted())
				unit = computer;
		}
		if (!unit)
			return Fail(UserResult::NotFound, "the computer or pool does not exist");

		Ref<Pool> newParent;
		if (newParentID != 0) {
			for (auto& pool : pools)
				if (pool->GetFormID() == newParentID)
					newParent = pool;
			if (!newParent)
				return Fail(UserResult::NotFound, "the target pool does not exist");
		}

		const bool isPool = unit->GetType() == FormType::Pool;
		if (isPool) {
			// never into itself or into a pool it contains: walk up from the target
			std::unordered_set<FormID> seen;
			for (FormID at = newParentID; at != 0 && seen.insert(at).second;) {
				if (at == unitID)
					return Fail(UserResult::InvalidArgument, "a pool cannot be moved into itself or into a pool it contains");
				auto up = ParentOf(pools, at);
				at = up ? up->GetFormID() : 0;
			}
		}

		auto current = ParentOf(pools, unitID);
		const FormID currentID = current ? current->GetFormID() : 0;
		if (currentID == newParentID) {
			r.result = UserResult::Ok;  // already there
			r.unit = unitID;
			return r;
		}
		if (isPool) {
			const std::string movingName = unit->GetName();
			for (auto& pool : pools) {
				if (pool->GetFormID() == unitID)
					continue;
				auto other = ParentOf(pools, pool->GetFormID());
				if ((other ? other->GetFormID() : 0) == newParentID && pool->GetName() == movingName)
					return Fail(UserResult::AlreadyExists, "a pool with the same name exists already in the target");
			}
		}

		// a unit is in at most one pool: leave every pool it is in (more than one only after damaged data)
		for (auto& pool : pools)
			if (pool->HasMember(unitID))
				pool->RemoveMember<OrganizationalUnit>(unit);
		if (newParent)
			newParent->AddMember<OrganizationalUnit>(unit);
		Persist();
		r.result = UserResult::Ok;
		r.unit = unitID;
		return r;
	}
}
