#include "Data.h"

#include "CommonLib/FunctionTask.h"
#include "CommonLib/LoadResolver.h"

namespace ClientN
{
	using CommonLib::Network::FormResult;

	DataClient::DataClient()
	{
		_lresolve = new LoadResolver(this);
	}
	DataClient::~DataClient()
	{
		delete _lresolve;
	}
	void DataClient::Init()
	{
	}
	void DataClient::Dispose()
	{
		std::unique_lock<std::shared_mutex> guard(_hashmapLock);

		// delete all forms

		// freeze handlers
		if (_taskController) {
			_taskController->RequestFreeze();
		}
		if (_executionHandler) {
			_executionHandler->Freeze(false);
		}
		if (_taskController) {
			_taskController->Freeze();
		}

		// clear forms
		for (auto& [id, form] : _hashmap) {
			form->Delete();
		}
		_hashmap.clear();
	}
	std::shared_ptr<IData> DataClient::GetShared()
	{
		return dynamic_pointer_cast<IData>(shared_from_this());
	}
	uint32_t DataClient::SetFormCreateCallback(FormCreateCallback callback)
	{
		if (callback != nullptr) {
			Spinlock guard(_callbackCreateLock);
			int id = _nextCallbackID++;
			_formCreateCallback.insert_or_assign(id, std::move(callback));
			return id;
		}
	}

	void DataClient::UnsetFormCreateCallback(uint32_t id)
	{
		Spinlock guard(_callbackCreateLock);
		_formCreateCallback.erase(id);
	}

	uint32_t DataClient::SetFormDeleteCallback(FormDeleteCallback callback)
	{
		if (callback != nullptr) {
			Spinlock guard(_callbackDeleteLock);
			int id = _nextCallbackID++;
			_formDeleteCallback.insert_or_assign(id, std::move(callback));
			return id;
		}
	}

	void DataClient::UnsetFormDeleteCallback(uint32_t id)
	{
		Spinlock guard(_callbackDeleteLock);
		_formDeleteCallback.erase(id);
	}
	void DataClient::SetSender(Sender sender)
	{
		std::lock_guard<std::mutex> lock(_fetchMutex);
		_sender = std::move(sender);
	}
	void DataClient::SetFormArrivedCallback(FormArrivedCallback callback)
	{
		std::lock_guard<std::mutex> lock(_fetchMutex);
		_arrived = std::move(callback);
	}

	Ref<ISerializable> DataClient::CreateFormRaw(uint64_t type)
	{
		// Only forms that exist on this machine alone are created here. Forms of the pool are created by the server (not supported by the client yet).
		if (type != FormType::TaskController && type != FormType::ExecutionHandler) {
			logwarn("A form of type {} cannot be created on the client, only the server creates those", type);
			return nullptr;
		}
		auto form = MakeForm(type);
		if (!form)
			return nullptr;
		const FormID formid = _nextLocalID.fetch_add(1);
		form->SetFormID(formid);
		{
			std::unique_lock<std::shared_mutex> guard(_hashmapLock);
			_hashmap.insert_or_assign(formid, form);
		}
		return form;
	}
	Ref<ISerializable> DataClient::CreateForm(Buffer::ArrayBuffer& buffer)
	{
		// reads a form from the buffer without storing it
		try {
			uint64_t type = ISerializable::ReadType(buffer);
			auto form = MakeForm(type);
			if (!form) {
				logwarn("Could not create a form of type {}", type);
				return nullptr;
			}
			if (!form->ReadData(buffer, _lresolve))
				return nullptr;
			return form;
		} catch (const std::exception& e) {
			logwarn("A form could not be read: {}", e.what());
			return nullptr;
		}
	}
	Ref<ISerializable> DataClient::CreateFormOnTheFly(Buffer::ArrayBuffer& buffer)
	{
		try {
			uint64_t type = ISerializable::ReadType(buffer);
			auto form = MakeForm(type);
			if (!form) {
				logwarn("Could not create a form of type {}", type);
				return nullptr;
			}
			LoadResolver resolve(this);
			if (!form->ReadData(buffer, &resolve))
				return nullptr;
			uint64_t progress = 0;
			form->InitializeEarly(&resolve);
			resolve.ResolveEarly(progress);
			form->InitializeLate(&resolve);
			resolve.ResolveLate(progress);
			return form;
		} catch (const std::exception& e) {
			logwarn("A form could not be read: {}", e.what());
			return nullptr;
		}
	}
	bool DataClient::RegisterFormRaw(Ref<ISerializable> form, bool needsFormID)
	{
		if (!form)
			return false;
		if (needsFormID || form->GetFormID() == 0)
			form->SetFormID(_nextLocalID.fetch_add(1));
		std::unique_lock<std::shared_mutex> guard(_hashmapLock);
		return _hashmap.insert_or_assign(form->GetFormID(), form).second;
	}
	bool DataClient::DeleteFormRaw(Ref<ISerializable> form, bool queueDeletion)
	{
		// TODO: ask the server to delete the form (forms of the pool are deleted by the server only)
		logwarn("Deleting forms is not supported on the client yet (form {})", form ? Utility::GetHex(form->GetFormID()) : std::string("none"));
		return false;
	}
	bool DataClient::DeleteFormRaw(FormID formid, bool queueDeletion)
	{
		logwarn("Deleting forms is not supported on the client yet (form {})", Utility::GetHex(formid));
		return false;
	}
	void DataClient::DeleteQueuedForms()
	{
		// client does no deletion
	}

	Ref<ISerializable> DataClient::Lookup(FormID formid)
	{
		std::shared_lock<std::shared_mutex> guard(_hashmapLock);
		if (auto itr = _hashmap.find(formid); itr != _hashmap.end())
			return itr->second;
		return nullptr;
	}

	Ref<ISerializable> DataClient::ResolveFormIDRaw(FormID formid)
	{
		if (formid == 0)
			return nullptr;
		if (auto form = Lookup(formid))
			return form;
		// a task waits for the answer (also when the form needs other forms: the nested resolves run on the same task)
		if (TaskController::InTask() && TaskController::CurrentController() == _taskController.get())
			return FetchForm(formid);
		// everybody else (the UI) must not wait
		return TryResolveRaw(formid);
	}

	Ref<ISerializable> DataClient::TryResolveRaw(FormID formid)
	{
		if (formid == 0)
			return nullptr;
		if (auto form = Lookup(formid))
			return form;
		{
			std::lock_guard<std::mutex> lock(_fetchMutex);
			if (_fetching.contains(formid))
				return nullptr;  // on its way
			if (auto itr = _refused.find(formid); itr != _refused.end()) {
				if (std::chrono::steady_clock::now() - itr->second < kRefusedBackoff)
					return nullptr;
				_refused.erase(itr);
			}
		}
		if (!_taskController) {
			logwarn("Form {} cannot be requested: the task controller is not running", Utility::GetHex(formid));
			return nullptr;
		}
		CommonLib::PostTask(*_taskController.get(), "ResolveForm", [this, formid] { FetchForm(formid); });
		return nullptr;
	}

	void DataClient::DropDeleted(FormID formid)
	{
		// the server says the form is gone: forget our copy so nobody keeps working with it
		Ref<ISerializable> form;
		{
			std::unique_lock<std::shared_mutex> guard(_hashmapLock);
			if (auto itr = _hashmap.find(formid); itr != _hashmap.end()) {
				form = itr->second;
				_hashmap.erase(itr);
			}
		}
		if (form) {
			loginfo("Form {} was deleted on the server and is dropped", Utility::GetHex(formid));
			form->SetFlag(ISerializable::SerializableFlags::Deleted);
			if (_formDeleteCallback.size() > 0)
				for (auto& [id, callback] : _formDeleteCallback)
					callback(form->GetFormID(), form->GetType());
		}
	}

	Ref<ISerializable> DataClient::FetchForm(FormID formid)
	{
		std::shared_ptr<Fetch> fetch;
		bool owner = false;
		uint64_t correspondence = 0;
		Sender sender;
		{
			std::lock_guard<std::mutex> lock(_fetchMutex);
			if (auto itr = _refused.find(formid); itr != _refused.end()) {
				if (std::chrono::steady_clock::now() - itr->second < kRefusedBackoff)
					return nullptr;
				_refused.erase(itr);
			}
			if (auto itr = _fetching.find(formid); itr != _fetching.end()) {
				fetch = itr->second;
			} else {
				fetch = std::make_shared<Fetch>();
				fetch->formid = formid;
				correspondence = _nextCorrespondence.fetch_add(1);
				_fetching[formid] = fetch;
				_requests[correspondence] = fetch;
				owner = true;
				sender = _sender;
			}
		}

		if (!owner) {
			// somebody else is already getting it
			fetch->finished->Wait(kRequestTimeout);
			return Lookup(formid);
		}

		auto finish = [&](FormResult result) {
			fetch->result = result;
			{
				std::lock_guard<std::mutex> lock(_fetchMutex);
				_requests.erase(correspondence);
				_fetching.erase(formid);
				if (result == FormResult::NotAvailable || result == FormResult::Blocked || result == FormResult::NotLoggedIn || result == FormResult::Deleted)
					_refused[formid] = std::chrono::steady_clock::now();
			}
			if (result == FormResult::Deleted)
				DropDeleted(formid);
			fetch->finished->Set();
		};

		CommonLib::Network::Functions::Client::RequestFormRequest request;
		request.correspondenceID = correspondence;
		request.formid = formid;
		if (!sender || !sender(request)) {
			logwarn("Form {} cannot be requested: not connected to the server", Utility::GetHex(formid));
			finish(FormResult::ServerError);
			return nullptr;
		}
		if (!fetch->answered->Wait(kRequestTimeout)) {
			logwarn("No answer from the server for form {}", Utility::GetHex(formid));
			finish(FormResult::ServerError);
			return nullptr;
		}
		if (fetch->result != FormResult::Ok) {
			loginfo("The server did not give form {}: {}", Utility::GetHex(formid), static_cast<int>(fetch->result));
			finish(fetch->result);
			return nullptr;
		}

		// reading the form may resolve other forms: those are fetched from within this task
		auto form = BuildForm(formid, fetch->data);
		finish(form ? FormResult::Ok : FormResult::ServerError);
		if (form) {
			FormArrivedCallback arrived;
			{
				std::lock_guard<std::mutex> lock(_fetchMutex);
				arrived = _arrived;
			}
			if (arrived)
				arrived(formid);
		}
		return form;
	}

	Ref<ISerializable> DataClient::BuildForm(FormID formid, const std::string& data)
	{
		try {
			Buffer::ArrayBuffer buffer(reinterpret_cast<unsigned char*>(const_cast<char*>(data.data())), 0, static_cast<int64_t>(data.size()));
			uint64_t type = ISerializable::ReadType(buffer);
			auto form = MakeForm(type);
			if (!form) {
				logwarn("Form {} has the unknown type {}", Utility::GetHex(formid), type);
				return nullptr;
			}
			LoadResolver resolve(this);
			if (!form->ReadData(buffer, &resolve)) {
				logwarn("Form {} could not be read", Utility::GetHex(formid));
				return nullptr;
			}
			if (form->GetFormID() != formid) {
				logwarn("The server answered the request for form {} with form {}", Utility::GetHex(formid), Utility::GetHex(form->GetFormID()));
				return nullptr;
			}
			uint64_t progress = 0;
			form->InitializeEarly(&resolve);
			resolve.ResolveEarly(progress);
			form->InitializeLate(&resolve);
			resolve.ResolveLate(progress);

			std::unique_lock<std::shared_mutex> guard(_hashmapLock);
			auto [itr, inserted] = _hashmap.try_emplace(formid, form);
			return itr->second;
		} catch (const std::exception& e) {
			logwarn("Form {} could not be built: {}", Utility::GetHex(formid), e.what());
			return nullptr;
		}
	}

	void DataClient::OnFormResponse(const CommonLib::Network::Functions::Server::RequestFormResponse& response)
	{
		std::shared_ptr<Fetch> fetch;
		{
			std::lock_guard<std::mutex> lock(_fetchMutex);
			auto itr = _requests.find(response.correspondenceID);
			if (itr == _requests.end()) {
				logwarn("Unsolicited answer for form {} (id {}) from the server", Utility::GetHex(response.formid), response.correspondenceID);
				return;
			}
			fetch = itr->second;
			if (fetch->formid != response.formid) {
				logwarn("The answer for request {} names form {} instead of {}", response.correspondenceID, Utility::GetHex(response.formid), Utility::GetHex(fetch->formid));
				return;
			}
		}
		fetch->result = response.result;
		fetch->data = response.data;
		fetch->answered->Set();
	}

	void DataClient::OnDisconnect()
	{
		std::vector<std::shared_ptr<Fetch>> waiting;
		{
			std::lock_guard<std::mutex> lock(_fetchMutex);
			for (auto& [id, fetch] : _requests)
				waiting.push_back(fetch);
			_refused.clear();
		}
		// the waiting tasks end with a failure (their result stays ServerError)
		for (auto& fetch : waiting)
			fetch->answered->Set();
	}

	std::deque<Ref<ISerializable>> DataClient::GetFormsOfTypeRaw(uint64_t type)
	{
		std::deque<Ref<ISerializable>> forms;
		std::shared_lock<std::shared_mutex> guard(_hashmapLock);
		for (auto& [id, form] : _hashmap) {
			if (form && form->GetType() == type)
				forms.push_back(form);
		}
		return forms;
	}
	std::shared_ptr<IFunction> DataClient::CreateFunction(uint64_t functionType)
	{
		// fully local, tasks don't read back to the server
		if (_functionFactories.contains(functionType)) {
			return _functionFactories.at(functionType)->CreateFunction(this);
		}
		return nullptr;
	}
	std::shared_ptr<IFunction> DataClient::CreateFunction(Buffer::ArrayBuffer& buffer)
	{
		// fully local, tasks don't read back to the server
		uint64_t type = buffer.Read<uint64_t>();
		auto ptr = CreateFunction(type);
		if (!ptr) {
			logwarn("Function factory missing for type: {}", type);
			return nullptr;
		}
		ptr->ReadData(buffer, _lresolve);
		return ptr;
	}
	bool DataClient::Load(std::shared_ptr<ISettings> settings)
	{
		// client side has no load functionality
		return false;
	}
	void DataClient::CreateSession(std::shared_ptr<ISettings> settings)
	{
		_settings = settings;

		_taskController = IData::CreateForm<TaskController>();
		_executionHandler = IData::CreateForm<ExecutionHandler>();
	}
	void DataClient::Save(std::shared_ptr<IFunction> callback)
	{
		// client side has no saving functionality
	}
	void DataClient::Run()
	{
		_taskController->Start(_settings);
		_executionHandler->Init(_settings, _taskController, shared_from_this());
		_executionHandler->StartHandler();
	}
	void DataClient::Stop(bool stopHandlers)
	{
		if (stopHandlers) {
			if (_executionHandler) {
				_executionHandler->StopHandler();
				loginfo("Stopped ExecHandler.");
			}
			// stop controller
			if (_taskController) {
				_taskController->Stop(false);
				loginfo("Stopped Controller.");
			}
		} else {
			if (_taskController) {
				_taskController->Freeze();
				loginfo("Frozen controller.");
			}
			if (_executionHandler) {
				_executionHandler->Freeze(false);
				_executionHandler->ClearExecutions();
				_executionHandler->Thaw();
				loginfo("Cleared ExecHandler.");
			}
			if (_taskController) {
				_taskController->ClearTasks();
				_taskController->Thaw();
				loginfo("Cleared and thawed Controller.");
			}
		}
	}
	Ref<TaskController> DataClient::GetTaskController()
	{
		return _taskController;
	}
	Ref<ExecutionHandler> DataClient::GetExecutionHandler()
	{
		return _executionHandler;
	}
	std::shared_ptr<ISettings> DataClient::GetSettings()
	{
		return _settings;
	}
	size_t DataClient::GetHashmapSize()
	{
		std::shared_lock<std::shared_mutex> guard(_hashmapLock);
		return _hashmap.size();
	}
	void DataClient::Visit(std::function<VisitAction(Ref<ISerializable>)> visitor)
	{
		// forms of the server are not deleted by the client: only look
		std::vector<Ref<ISerializable>> forms;
		{
			std::shared_lock<std::shared_mutex> guard(_hashmapLock);
			for (auto& [id, form] : _hashmap)
				forms.push_back(form);
		}
		for (auto& form : forms)
			visitor(form);
	}
}
