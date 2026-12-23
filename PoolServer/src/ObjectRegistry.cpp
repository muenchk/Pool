#include "ObjectRegistry.h"
#include "CommonLib/Permissions.h"
#include "CommonLib/Network/Computer.h"
#include "CommonLib/Network/Pool.h"
#include "CommonLib/Serializable.h"
#include "Objects/User.h"
#include "Objects/AdministrativeSchedule.h"

namespace ServerN
{
	void ObjectRegistry::AddHandle(FormID clientID, Ref<ISerializable> form)
	{
		auto formID = form->GetFormID();
		Spinlock guard(_registryLock);
		if (auto itr = _objectClientMap.find(formID); itr != _objectClientMap.end()) {
			if (itr->second != nullptr)
				[[likely]] {
				itr->second->_clients.insert(clientID);
			} else {
				itr->second = new HandleEntry;
				itr->second->_clients.insert(clientID);
			}
		} else {
			auto ptr = new HandleEntry;
			ptr->_clients.insert(clientID);
			_objectClientMap.insert_or_assign(formID, ptr);
		}
		// add ref to ref storage
		if (!_objectMap.contains(formID))
			_objectMap.insert_or_assign(formID, form);
		// add formid to client storage
		if (auto itr = _clientObjectMap.find(clientID); itr != _clientObjectMap.end()) {
			if (itr->second) [[likely]] {
				itr->second->insert(formID);
			} else {
				itr->second = new std::unordered_set<FormID>;
				itr->second->insert(formID);
			}
		} else {
			auto set = new std::unordered_set<FormID>;
			set->insert(formID);
			_clientObjectMap.insert_or_assign(clientID, set);
		}
	}
	void ObjectRegistry::SetData(std::shared_ptr<IData> data)
	{
		_data = std::move(data);
		if (_data)
			_data->SetFormDeleteCallback([this](FormID formid, uint64_t type) { NoteDeleted(formid, type); });
	}
	void ObjectRegistry::AddHandle(FormID clientID, FormID formid)
	{
		auto form = _data->ResolveFormIDRaw(formid);
		if (form)
			AddHandle(clientID, form);
		else {
			logwarn("Client {} has requested a handle for form {}, but the form cannot be found.", clientID, formid);
		}
	}
	void ObjectRegistry::RemoveHandle(FormID clientID, Ref<ISerializable> form)
	{
		auto formID = form->GetFormID();
		RemoveHandle(clientID, formID);
	}
	void ObjectRegistry::RemoveHandle(FormID clientID, FormID formID)
	{
		Spinlock guard(_registryLock);
		if (auto itr = _objectClientMap.find(formID); itr != _objectClientMap.end()) {
			if (itr->second)
				[[likely]] {
				itr->second->_clients.erase(clientID);
				if (itr->second->_clients.size() == 0) {
					delete itr->second;
					_objectClientMap.erase(formID);
					_objectMap.erase(formID);
				}
			} else {
				_objectClientMap.erase(formID);
				// remove object from object storage
				_objectMap.erase(formID);
			}
		} else
			_objectMap.erase(formID);

		// remove formid from client tracking
		if (auto itr = _clientObjectMap.find(clientID); itr != _clientObjectMap.end()) {
			if (itr->second)
				[[likely]] {
				itr->second->erase(formID);
				if (itr->second->size() == 0) {
					delete itr->second;
					_clientObjectMap.erase(clientID);
				}
			} else {
				_clientObjectMap.erase(clientID);
			}
		}
	}
	bool ObjectRegistry::CanRead(const Subject& who, ISerializable& form)
	{
		return CanRead(who, form.GetType(), form.GetFormID());
	}
	bool ObjectRegistry::CanRead(const Subject& who, uint64_t type, FormID formid)
	{
		// forms that exist on the server only are never handed out
		if (type == User::kFormType || 
			type == AdministrativeSchedule::kFormType ||
			type == CommonLib::FormType::ExecutionHandler ||
			type == CommonLib::FormType::TaskController)
			return false;
		const bool isUnit = type == CommonLib::FormType::Computer || type == CommonLib::FormType::Pool;
		if (who.isUser)
			return isUnit && (who.permissions & (CommonLib::UserPermissions::ViewDevices | CommonLib::UserPermissions::Root)) != 0;

		// an agent knows its own computer and the pools it is in (directly or through other pools)
		if (who.computerID == 0)
			return false;
		if (type == CommonLib::FormType::Computer)
			return formid == who.computerID;
		if (type == CommonLib::FormType::Pool) {
			auto own = _data->ResolveFormIDRaw(who.computerID);
			auto unit = own ? own->As<CommonLib::Network::OrganizationalUnit>() : nullptr;
			FormID parent = unit ? unit->GetParentOU() : 0;
			for (int depth = 0; parent != 0 && depth < 64; depth++) {
				if (parent == formid)
					return true;
				auto next = _data->ResolveFormIDRaw(parent);
				unit = next ? next->As<CommonLib::Network::OrganizationalUnit>() : nullptr;
				parent = unit ? unit->GetParentOU() : 0;
			}
		} else {
			// for now every other type of form is returned if requested
			return true;
		}
		return false;
	}
	void ObjectRegistry::CountDenial(const Subject& who, FormID formid, bool unknown)
	{
		std::lock_guard<std::mutex> lock(_accessLock);
		auto& times = unknown ? _unknowns[who.key] : _denials[who.key];
		const size_t limit = unknown ? kMaxUnknown : kMaxDenials;
		const auto now = std::chrono::steady_clock::now();
		while (!times.empty() && now - times.front() > kDenialWindow)
			times.pop_front();
		times.push_back(now);
		if (times.size() >= limit && _flagged.insert(who.key).second)
		{
			logwarn("Client {} ({}) asked {} times for forms {} (last: form {}). It is blocked until an administrator reviews it", Utility::GetHex(who.key), who.isUser ? "user" : "agent", times.size(), unknown ? "that do not exist" : "it may not read", Utility::GetHex(formid));
		}
	}
	bool ObjectRegistry::IsFlagged(uint64_t key)
	{
		std::lock_guard<std::mutex> lock(_accessLock);
		return _flagged.contains(key);
	}
	void ObjectRegistry::ClearFlag(uint64_t key)
	{
		std::lock_guard<std::mutex> lock(_accessLock);
		_flagged.erase(key);
		_denials.erase(key);
		_unknowns.erase(key);
	}
	void ObjectRegistry::NoteDeleted(FormID formid, uint64_t type)
	{
		std::lock_guard<std::mutex> lock(_accessLock);
		const auto now = std::chrono::steady_clock::now();
		if (_recentlyDeleted.size() >= kMaxDeletedKept) {
			// drop what is too old; if everything is recent drop the oldest
			for (auto itr = _recentlyDeleted.begin(); itr != _recentlyDeleted.end();) {
				if (now - itr->second.when > kDeletedKeep)
					itr = _recentlyDeleted.erase(itr);
				else
					++itr;
			}
			if (_recentlyDeleted.size() >= kMaxDeletedKept) {
				auto oldest = _recentlyDeleted.begin();
				for (auto itr = _recentlyDeleted.begin(); itr != _recentlyDeleted.end(); ++itr)
					if (itr->second.when < oldest->second.when)
						oldest = itr;
				_recentlyDeleted.erase(oldest);
			}
		}
		_recentlyDeleted[formid] = { type, now };
	}
	bool ObjectRegistry::FindDeleted(FormID formid, uint64_t& type)
	{
		std::lock_guard<std::mutex> lock(_accessLock);
		auto itr = _recentlyDeleted.find(formid);
		if (itr == _recentlyDeleted.end())
			return false;
		if (std::chrono::steady_clock::now() - itr->second.when > kDeletedKeep) {
			_recentlyDeleted.erase(itr);
			return false;
		}
		type = itr->second.type;
		return true;
	}
	CommonLib::Network::FormResult ObjectRegistry::ReadForm(const Subject& who, FormID formid, Ref<ISerializable>& out)
	{
		using CommonLib::Network::FormResult;
		out = nullptr;
		if (!_data)
			return FormResult::ServerError;
		if (IsFlagged(who.key))
			return FormResult::Blocked;
		auto form = _data->ResolveFormIDRaw(formid);
		if (form && form->IsDeleted()) {
			// deleted forms may still be in memory (flagged): the record is what counts
			NoteDeleted(formid, form->GetType());
			form = nullptr;
		}
		if (form) {
			if (CanRead(who, *form.get())) {
				AddHandle(who.handleID, form);
				out = form;
				return FormResult::Ok;
			}
			// exists, but forbidden: answered like an unknown id
			CountDenial(who, formid);
			return IsFlagged(who.key) ? FormResult::Blocked : FormResult::NotAvailable;
		}
		uint64_t type = 0;
		if (FindDeleted(formid, type)) {
			// only tell clients that could have read it, for everybody else it is a forbidden form
			if (CanRead(who, type, formid))
				return FormResult::Deleted;
			CountDenial(who, formid);
		} else {
			CountDenial(who, formid, true);
		}
		return IsFlagged(who.key) ? FormResult::Blocked : FormResult::NotAvailable;
	}
	ObjectRegistry::~ObjectRegistry()
	{
		EraseAllHandles();
	}
	Ref<ISerializable> ObjectRegistry::CreateForm(FormID clientID, uint64_t type)
	{
		auto form = _data->CreateFormRaw(type);
		if (form)
		{
			AddHandle(clientID, form);
			return form;
		} else {
			logwarn("Client {} has requested the creation of a form of type {}, but creation failed.", clientID, type);
			return nullptr;
		}
	}
	Ref<ISerializable> ObjectRegistry::ResolveForm(FormID clientID, FormID formid)
	{
		auto form = _data->ResolveFormIDRaw(formid);
		if (form)
		{
			AddHandle(clientID, form);
			return form;
		} else {
			logwarn("Client {} has requested the form {}, but the form could not be found.", clientID, formid);
			return nullptr;
		}
	}
	bool ObjectRegistry::DeleteForm(FormID clientID, Ref<ISerializable> form)
	{
		RemoveHandle(clientID, form);
		if (!_data->DeleteFormRaw(form)) {
			logwarn("Client {} has requested to delete the form {}, but the form cannot be deleted rn.", clientID, form->GetFormID());
			return false;
		}
		return true;
	}
	bool ObjectRegistry::DeleteForm(FormID clientID, FormID formid)
	{
		RemoveHandle(clientID, formid);
		if (!_data->DeleteFormRaw(formid)) {
			logwarn("Client {} has requested to delete the form {}, but the form cannot be deleted rn.", clientID, formid);
			return false;
		}
		return true;
	}
	void ObjectRegistry::EnsureHandle(FormID clientID, FormID formid)
	{
		AddHandle(clientID, formid);
	}
	void ObjectRegistry::EraseHandle(FormID clientID, FormID formid)
	{
		RemoveHandle(clientID, formid);
	}
	void ObjectRegistry::EraseAllHandles()
	{
		Spinlock guard(_registryLock);
		for (auto& [formid, entry] : _objectClientMap) {
			delete entry;
		}
		_objectClientMap.clear();
		_objectMap.clear();
		for (auto& [clientID, set] : _clientObjectMap) {
			delete set;
		}
		_clientObjectMap.clear();
	}
	void ObjectRegistry::EraseAllHandles(FormID clientID)
	{
		// erase from objectclientmap all form handles held in clientobjectmap[clientid]
		// then erase the clientobjectmap set
		Spinlock guard(_registryLock);
		if (auto itr = _clientObjectMap.find(clientID); itr != _clientObjectMap.end())
		{
			if (itr->second)
				[[likely]] {
				for (auto id : *itr->second) {
					if (auto itra = _objectClientMap.find(id); itra != _objectClientMap.end()) {
						if (itra->second) {
							itra->second->_clients.erase(clientID);
							if (itra->second->_clients.size() == 0) {
								delete itra->second;
								_objectClientMap.erase(id);
								_objectMap.erase(id);
							}
						}
						else
						{
							_objectClientMap.erase(id);
						}
					}
				}
				_clientObjectMap.erase(clientID);
			} else {
				_clientObjectMap.erase(clientID);
			}
		}
	}
	bool ObjectRegistry::UpdateForm(FormID clientID, FormID formid, Buffer::ArrayBuffer& data)
	{
		// update a specific form by reading rereading the form from the byte stream
		// the problem is that we cannot directly use ReadData on the existing form, as that could
		// result in problems if the reading fails.
		// As such we need to "test" it first. We create a new form (without registering it) and 
		// load the form from the byte stream. If successful we copy the data to the original form
		auto orig_form = _data->ResolveFormIDRaw(formid);
		if (!orig_form)
			return false;

		Ref<ISerializable> form = _data->CreateFormOnTheFly(data);
		if (!form) {
			return false;
		}

		try {
			form->CopyTo(orig_form.get());
		}
		catch (std::exception& e) {
			logcritical("tried to copy uncopyable form: {}", e.what());
			return false;
		}
		return true;
	}
}
