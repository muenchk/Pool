#include "CommonLib/LoadResolver.h"
#include "CommonLib/Data.h"
#include "CommonLib/TaskController.h"
#include "CommonLib/ExecutionHandler.h"

namespace CommonLib
{
	std::string LoadResolver::GetCurrent()
	{
		return _current;
	}
	void LoadResolver::SetCurrent(std::string str)
	{
		_current = str;
	}
	std::shared_ptr<ISettings> LoadResolver::GetSettings()
	{
		return _data->GetSettings();
	}
	Ref<TaskController> LoadResolver::GetTaskController()
	{
		return _data->GetTaskController();
	}
	Ref<ISerializable> LoadResolver::ResolveFormIDRaw(FormID formid)
	{
		return _data->ResolveFormIDRaw(formid);
	}
	bool LoadResolver::ResetTasks()
	{
		return _data->GetSettings()->ResetTasks();
	}
	void LoadResolver::AddTask(TaskFn a_task)
	{
		_tasks.push_back(new Task(std::move(a_task)));
	}

	void LoadResolver::AddTask(TaskDelegate* a_task)
	{
		_tasks.push_back(a_task);
	}

	void LoadResolver::AddLateTask(TaskFn a_task)
	{
		_latetasks.push_back(new Task(std::move(a_task)));

	}

	void LoadResolver::AddLateTask(TaskDelegate* a_task)
	{
		_latetasks.push_back(a_task);
	}

	std::shared_ptr<IData> LoadResolver::GetData()
	{
		return _data->GetShared();
	}

	bool LoadResolver::IsFinalSave()
	{
		return _finalSave;
	}

	void LoadResolver::SetFinalSave(bool final)
	{
		_finalSave = final;
	}

	void LoadResolver::ResolveEarly(uint64_t& progress)
	{
		StartProfiling;
		while (!_tasks.empty()) {
			_current = "";
			TaskDelegate* del;
			del = _tasks.front();
			_tasks.pop_front();
			del->Run();
			del->Dispose();
			progress++;
		}
		logprofile(TimeProfiling, "Performing Post-load operations");
	}

	void LoadResolver::ResolveLate(uint64_t& progress)
	{
		StartProfiling;
		while (!_latetasks.empty()) {
			_current = "";
			TaskDelegate* del;
			del = _latetasks.front();
			_latetasks.pop_front();
			del->Run();
			del->Dispose();
			progress++;
		}
		logprofile(TimeProfiling, "Performing Late Post-load operations");
	}

	std::shared_ptr<IFunction> LoadResolver::CreateFunction(uint64_t functionType)
	{
		return _data->CreateFunction(functionType);
	}

	std::shared_ptr<IFunction> LoadResolver::CreateFunction(Buffer::ArrayBuffer& buffer)
	{
		return _data->CreateFunction(buffer);
	}












	
	LoadResolver::Task::Task(TaskFn&& a_fn) :
		_fn(std::move(a_fn))
	{}

	void LoadResolver::Task::Run()
	{
		_fn();
	}

	void LoadResolver::Task::Dispose()
	{
		delete this;
	}
}
