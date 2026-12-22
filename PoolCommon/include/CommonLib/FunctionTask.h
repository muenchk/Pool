/*
* Copyright		@Kai Münch		2026
*/

#pragma once

#include <chrono>
#include <functional>
#include <memory>
#include <string>

#include "CommonLib/Function.h"
#include "CommonLib/TaskController.h"
#include "CommonLib/TaskEvent.h"
#include "CommonLib/Logging.h"

namespace CommonLib
{
	/// <summary>
	/// An IFunction that runs a callable. For work that only exists in this session (handlers of a live connection,
	/// periodic checks): it is never written into a save.
	/// </summary>
	class FunctionTask : public IFunction
	{
	public:
		FunctionTask(std::string name, std::function<void()> work, FunctionType type = FunctionType::Heavy) :
			_name(std::move(name)), _work(std::move(work)), _type(type) {}

		void Run() override
		{
			if (_work)
				_work();
		}
		void Dispose() override { _work = nullptr; }
		bool ReadData(Buffer::ArrayBuffer&, LoadResolver*) override { return false; }
		uint64_t GetType() override { return 0; }
		FunctionType GetFunctionType() override { return _type; }
		std::shared_ptr<IFunction> DeepCopy() override { return std::make_shared<FunctionTask>(_name, _work, _type); }
		const char* GetName() override { return _name.c_str(); }
		bool Savable() override { return false; }

	private:
		std::string _name;
		std::function<void()> _work;
		FunctionType _type;
	};

	/// <summary>
	/// Runs [work] as a task on [controller]
	/// </summary>
	inline void PostTask(TaskController& controller, std::string name, std::function<void()> work, FunctionType type = FunctionType::Heavy)
	{
		controller.AddTask(std::make_shared<FunctionTask>(std::move(name), std::move(work), type));
	}

	/// <summary>
	/// Runs [work] every [interval] until Stop() is called. Between two runs the task is suspended (TaskEvent), so it does not
	/// occupy a worker thread. The work gets the time that passed since the last run. An exception in the work is logged and
	/// the task carries on. Not savable: whoever starts the task starts it again after a load.
	/// </summary>
	class PeriodicFunction : public IFunction
	{
	public:
		PeriodicFunction(std::string name, std::chrono::milliseconds interval, std::function<void(std::chrono::nanoseconds)> work, FunctionType type = FunctionType::Heavy) :
			_name(std::move(name)), _interval(interval), _work(std::move(work)), _type(type) {}

		void Run() override
		{
			auto last = std::chrono::steady_clock::now();
			while (!_stop->Wait(_interval)) {
				// a freeze (save) stops the task here, between two runs of the work
				TaskController::Checkpoint();
				auto now = std::chrono::steady_clock::now();
				try {
					if (_work)
						_work(now - last);
				} catch (const std::exception& e) {
					logwarn("The periodic task {} failed: {}", _name, e.what());
				}
				last = now;
			}
		}
		/// <summary>
		/// ends the task
		/// </summary>
		void Stop() { _stop->Set(); }
		void Dispose() override { _work = nullptr; }
		bool ReadData(Buffer::ArrayBuffer&, LoadResolver*) override { return false; }
		uint64_t GetType() override { return 0; }
		FunctionType GetFunctionType() override { return _type; }
		std::shared_ptr<IFunction> DeepCopy() override { return nullptr; }
		const char* GetName() override { return _name.c_str(); }
		bool Savable() override { return false; }

	private:
		std::string _name;
		std::chrono::milliseconds _interval;
		std::function<void(std::chrono::nanoseconds)> _work;
		FunctionType _type;
		std::shared_ptr<TaskEvent> _stop = TaskEvent::Create();
	};
}
