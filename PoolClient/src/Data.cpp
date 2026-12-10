#include "Data.h"

#include "CommonLib/LoadResolver.h"

namespace ClientN
{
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
	void DataClient::SetFormCreateCallback(FormCreateCallback callback)
	{
		_formCreateCallback = callback;
	}
	void DataClient::SetFormDeleteCallback(FormDeleteCallback callback)
	{
		_formDeleteCallback = callback;
	}
	Ref<ISerializable> DataClient::CreateFormRaw(uint64_t type)
	{
		// TODO
		// send request to the server and wait for the server to respond
		if (type == FormType::TaskController)
		{
			// create local taskcontroller
		}
		else if (type == FormType::ExecutionHandler)
		{
			// create local executionhandler
		}

		return Ref<ISerializable>();
	}
	Ref<ISerializable> DataClient::CreateForm(Buffer::ArrayBuffer& buffer)
	{
		// TODO
		// initialize form from the given buffer (this will be a remote form)

		return Ref<ISerializable>();
	}
	bool DataClient::RegisterFormRaw(Ref<ISerializable> form, bool needsFormID)
	{
		// TODO
		// registers a form (remote form)
		return false;
	}
	bool DataClient::DeleteFormRaw(Ref<ISerializable>, bool queueDeletion)
	{
		// TODO
		// removes form from local hashmap and sends a request to the server to delete the form
		return false;
	}
	void DataClient::DeleteQueuedForms()
	{
		// client does no deletion
	}
	Ref<ISerializable> DataClient::ResolveFormIDRaw(FormID formid)
	{
		// TODO
		// looks up form in local database
		// if it doesn't exist makes a request to the server
		return Ref<ISerializable>();
	}
	std::deque<Ref<ISerializable>> DataClient::GetFormsOfTypeRaw(uint64_t type)
	{
		// TODO
		return std::deque<Ref<ISerializable>>();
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
		return size_t();
	}
	void DataClient::Visit(std::function<VisitAction(Ref<ISerializable>)> visitor)
	{
	}
}
