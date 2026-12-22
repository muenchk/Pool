#include "ObjectRegistry.h"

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
