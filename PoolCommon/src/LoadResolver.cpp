#include "CommonLib/LoadResolver.h"
#include "CommonLib/Data.h"
#include "CommonLib/ExecutionHandler.h"
#include "CommonLib/TaskController.h"

namespace CommonLib
{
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
	std::shared_ptr<IData> LoadResolver::GetData()
	{
		return _data->GetShared();
	}

	void LoadResolver::Resolve(TaskQueue& queue, uint64_t& progress)
	{
		while (queue.Size() > 0) {
			_current.clear();
			queue.Next(true);
			progress++;
		}
	}

	void LoadResolver::ResolveEarly(uint64_t& progress)
	{
		if (_tasks.Size() == 0)
			return;  // don't profile and log for every form without tasks
		StartProfiling;
		Resolve(_tasks, progress);
		logprofile(TimeProfiling, "Performing Post-load operations");
	}

	void LoadResolver::ResolveLate(uint64_t& progress)
	{
		if (_latetasks.Size() == 0)
			return;
		StartProfiling;
		Resolve(_latetasks, progress);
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
}
