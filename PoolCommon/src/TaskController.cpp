/*
* Copyright		@Kai Münch		2026
* This is a preexisting file.
*/

#include <atomic>
#include <queue>
#include <exception>

#include <boost/context/fiber.hpp>
#include <boost/context/protected_fixedsize_stack.hpp>

#include "CommonLib/Data.h"
#include "CommonLib/TaskController.h"
#include "CommonLib/Threading.h"
#include "CommonLib/BufferOperations.h"
#include "CommonLib/Logging.h"
#include "CommonLib/Settings.h"
#include "CommonLib/Utility.h"
#include "CommonLib/LoadResolver.h"

#if defined(_MSC_VER)
#	define POOL_NOINLINE __declspec(noinline)
#else
#	define POOL_NOINLINE __attribute__((noinline))
#endif

namespace CommonLib
{
#pragma region Fibers

	/// <summary>
	/// Recycles the stacks of finished tasks, allocating a stack is expensive (it is a system call)
	/// </summary>
	struct StackPool
	{
		static constexpr size_t kStackSize = 1024 * 1024;
		static constexpr size_t kMaxPooled = 64;

		std::mutex lock;
		std::vector<boost::context::stack_context> free;

		boost::context::stack_context Allocate()
		{
			{
				std::unique_lock<std::mutex> guard(lock);
				if (!free.empty()) {
					auto sc = free.back();
					free.pop_back();
					return sc;
				}
			}
			return boost::context::protected_fixedsize_stack(kStackSize).allocate();
		}

		void Deallocate(boost::context::stack_context& sc)
		{
			{
				std::unique_lock<std::mutex> guard(lock);
				if (free.size() < kMaxPooled) {
					free.push_back(sc);
					return;
				}
			}
			boost::context::protected_fixedsize_stack(kStackSize).deallocate(sc);
		}

		~StackPool()
		{
			for (auto& sc : free)
				boost::context::protected_fixedsize_stack(kStackSize).deallocate(sc);
		}
	};

	/// <summary>
	/// stack allocator for boost::context that takes the stacks from the pool
	/// </summary>
	struct PooledStack
	{
		std::shared_ptr<StackPool> pool;

		boost::context::stack_context allocate() { return pool->Allocate(); }
		void deallocate(boost::context::stack_context& sc) { pool->Deallocate(sc); }
	};

	/// <summary>
	/// A task together with its stack
	/// </summary>
	struct TaskRun
	{
		enum class Request
		{
			None,
			Park,
			Requeue,
			Frozen
		};

		std::shared_ptr<IFunction> fn;
		TaskController* controller = nullptr;
		/// <summary>
		/// index of the worker thread that currently runs the task
		/// </summary>
		int32_t worker = -1;
		/// <summary>
		/// the stack of the task, resumed by a worker
		/// </summary>
		boost::context::fiber fiber;
		/// <summary>
		/// the worker that currently runs the task, resumed by the task to give the thread back
		/// </summary>
		boost::context::fiber caller;

		/// <summary>
		/// what the task wants the worker to do with it after it has suspended itself
		/// </summary>
		Request request = Request::None;
		std::shared_ptr<TaskEvent> event;
		bool hasDeadline = false;
		std::chrono::steady_clock::time_point deadline;
		bool timedOut = false;
	};

	namespace
	{
		thread_local TaskRun* t_currentRun = nullptr;

		// The accessors must not be inlined: a task can continue on another thread after a suspension, and a cached thread local address would then point into the wrong thread.
		POOL_NOINLINE TaskRun* CurrentRun()
		{
			return t_currentRun;
		}
		POOL_NOINLINE void SetCurrentRun(TaskRun* run)
		{
			t_currentRun = run;
		}

		/// <summary>
		/// gives the thread back to the worker. Returns when the task is continued (maybe by another worker)
		/// </summary>
		POOL_NOINLINE void Suspend(TaskRun* run)
		{
			run->caller = std::move(run->caller).resume();
		}
	}

	bool TaskController::InTask()
	{
		return CurrentRun() != nullptr;
	}

	TaskController* TaskController::CurrentController()
	{
		auto run = CurrentRun();
		return run ? run->controller : nullptr;
	}

	void TaskController::YieldTask()
	{
		auto run = CurrentRun();
		if (!run)
			return;
		run->request = TaskRun::Request::Requeue;
		Suspend(run);
	}

	void TaskController::Checkpoint()
	{
		auto run = CurrentRun();
		if (!run || !run->controller->_freeze)
			return;
		run->request = TaskRun::Request::Frozen;
		Suspend(run);
	}

	void TaskController::Execute(TaskEntry entry, int32_t worker)
	{
		auto run = entry.run;
		if (!run) {
			// first run of this task: give it a stack
			if (!_stacks) {
				logcritical("The task controller has no stacks, the task {} cannot be run", entry.fn->GetName());
				entry.fn->Dispose();
				return;
			}
			run = std::make_shared<TaskRun>();
			run->fn = entry.fn;
			run->controller = this;
			run->fiber = boost::context::fiber(std::allocator_arg, PooledStack{ _stacks }, [r = run.get()](boost::context::fiber&& caller) {
				r->caller = std::move(caller);
				try {
					r->fn->Run();
				} catch (const std::exception& e) {
					logcritical("The task {} threw an exception: {}", r->fn->GetName(), e.what());
				} catch (const boost::context::detail::forced_unwind&) {
					// the controller is shutting down and unwinds this stack, this has to go on
					throw;
				} catch (...) {
					logcritical("The task {} threw an unknown exception", r->fn->GetName());
				}
				return std::move(r->caller);
			});
		}

		run->worker = worker;
		SetCurrentRun(run.get());
		run->fiber = std::move(run->fiber).resume();
		SetCurrentRun(nullptr);

		if (run->fiber) {
			// the task suspended itself
			auto request = run->request;
			run->request = TaskRun::Request::None;
			if (request == TaskRun::Request::Park) {
				auto event = std::move(run->event);
				event->Parked(this, run);
			} else if (request == TaskRun::Request::Frozen) {
				{
					std::unique_lock<std::mutex> guard(_parkLock);
					_frozen.push_back(run);
				}
				// the freeze may have been lifted while the task was stopping
				if (!_freeze)
					ReleaseFrozen();
			} else {
				Enqueue(TaskEntry{ run->fn, run }, false);
			}
			return;

		}
		// finished
		run->fn->Dispose();
		_completedjobs++;
	}

	void TaskController::Resume(TaskRun* run)
	{
		std::shared_ptr<TaskRun> owner;
		{
			std::unique_lock<std::mutex> guard(_parkLock);
			auto itr = _parked.find(run);
			if (itr == _parked.end())
				return;  // the controller has dropped the task already
			owner = std::move(itr->second);
			_parked.erase(itr);
		}
		Enqueue(TaskEntry{ owner->fn, owner }, true);
	}

	void TaskController::ReleaseFrozen()
	{
		std::vector<std::shared_ptr<TaskRun>> frozen;
		{
			std::unique_lock<std::mutex> guard(_parkLock);
			frozen.swap(_frozen);
		}
		for (auto& run : frozen)
			Enqueue(TaskEntry{ run->fn, run }, true);
	}

	void TaskController::DropParked()
	{
		std::unordered_map<TaskRun*, std::shared_ptr<TaskRun>> parked;
		std::vector<std::shared_ptr<TaskRun>> frozen;
		{
			std::unique_lock<std::mutex> guard(_parkLock);
			parked.swap(_parked);
			frozen.swap(_frozen);
		}
		for (auto& run : frozen) {
			auto fn = run->fn;
			run.reset();
			if (fn)
				fn->Dispose();
		}
		// destroying a suspended fiber unwinds its stack
		for (auto& [ptr, run] : parked) {
			auto fn = run->fn;
			run.reset();
			if (fn)
				fn->Dispose();
		}
	}

	void TaskController::DisposeEntry(TaskEntry& entry)
	{
		auto fn = entry.fn;
		entry.run.reset();
		entry.fn.reset();
		if (fn)
			fn->Dispose();
	}

#pragma endregion

#pragma region TaskEvent

	void TaskEvent::Set()
	{
		std::unique_lock<std::mutex> guard(_mutex);
		if (_set)
			return;
		_set = true;
		_cv.notify_all();
		if (_isParked) {
			_isParked = false;
			auto controller = _controller;
			auto run = _parkedRun;
			_parkedRun = nullptr;
			guard.unlock();
			controller->Resume(run);
		}
	}

	bool TaskEvent::IsSet()
	{
		std::unique_lock<std::mutex> guard(_mutex);
		return _set;
	}

	bool TaskEvent::Wait(std::chrono::milliseconds timeout)
	{
		auto run = CurrentRun();
		if (run) {
			{
				std::unique_lock<std::mutex> guard(_mutex);
				if (_set)
					return true;
			}
			// suspend the task; the worker parks it with this event, or continues it at once if the event has been set in between
			run->event = shared_from_this();
			run->request = TaskRun::Request::Park;
			run->timedOut = false;
			run->hasDeadline = timeout != std::chrono::milliseconds::max();
			if (run->hasDeadline)
				run->deadline = std::chrono::steady_clock::now() + timeout;
			Suspend(run);
			bool timedOut = run->timedOut;
			run->timedOut = false;
			return !timedOut;
		}
		// not a task: block the thread
		std::unique_lock<std::mutex> guard(_mutex);
		if (timeout == std::chrono::milliseconds::max()) {
			_cv.wait(guard, [this] { return _set; });
			return true;
		}
		return _cv.wait_for(guard, timeout, [this] { return _set; });
	}

	void TaskEvent::Parked(TaskController* controller, std::shared_ptr<TaskRun> run)
	{
		std::unique_lock<std::mutex> guard(_mutex);
		if (_set) {
			// signaled while the task was still suspending itself
			guard.unlock();
			controller->Enqueue(TaskEntry{ run->fn, run }, true);
			return;
		}
		{
			std::unique_lock<std::mutex> parkGuard(controller->_parkLock);
			controller->_parked[run.get()] = run;
		}
		_isParked = true;
		_parkedRun = run.get();
		_controller = controller;
		if (run->hasDeadline) {
			auto deadline = run->deadline;
			guard.unlock();
			controller->AddTimer(deadline, shared_from_this());
		}
	}

	void TaskEvent::TimedOut()
	{
		std::unique_lock<std::mutex> guard(_mutex);
		if (!_isParked)
			return;
		_isParked = false;
		auto controller = _controller;
		auto run = _parkedRun;
		_parkedRun = nullptr;
		run->timedOut = true;
		guard.unlock();
		controller->Resume(run);
	}

	void TaskController::AddTimer(std::chrono::steady_clock::time_point deadline, std::shared_ptr<TaskEvent> event)
	{
		std::unique_lock<std::mutex> guard(_timerLock);
		_timers.emplace(deadline, event);
		if (!_timerThread.joinable())
			_timerThread = std::thread(&TaskController::TimerLoop, this);
		_timerCond.notify_all();
	}

	void TaskController::TimerLoop()
	{
		std::unique_lock<std::mutex> guard(_timerLock);
		while (!_timerStop) {
			if (_timers.empty()) {
				_timerCond.wait(guard);
				continue;
			}
			auto itr = _timers.begin();
			if (std::chrono::steady_clock::now() >= itr->first) {
				auto event = itr->second.lock();
				_timers.erase(itr);
				if (event) {
					guard.unlock();
					event->TimedOut();
					guard.lock();
				}
			} else {
				_timerCond.wait_until(guard, itr->first);
			}
		}
	}

	void TaskController::StopTimer()
	{
		{
			std::unique_lock<std::mutex> guard(_timerLock);
			_timerStop = true;
			_timerCond.notify_all();
		}
		if (_timerThread.joinable() && _timerThread.get_id() != std::this_thread::get_id())
			_timerThread.join();
		std::unique_lock<std::mutex> guard(_timerLock);
		_timers.clear();
		_timerStop = false;
	}

#pragma endregion

	TaskController* TaskController::GetSingleton()
	{
		static TaskController controller;
		return std::addressof(controller);
	}

	void TaskController::Enqueue(TaskEntry entry, bool front)
	{
		FunctionType type = entry.fn->GetFunctionType();
		auto push = [&](std::deque<TaskEntry>& queue, std::mutex& lock, std::condition_variable& condition) {
			std::unique_lock<std::mutex> guard(lock);
			if (!front) [[likely]]
				queue.push_back(std::move(entry));
			else
				queue.push_front(std::move(entry));
			condition.notify_one();
		};
		if (_controlEnableFine) {
			if (type == FunctionType::Light && _controlEnableLight)
				push(_tasks_light, _lockLight, _condition_light);
			else if (type != FunctionType::Heavy && _controlEnableMedium)
				push(_tasks_medium, _lockMedium, _condition_medium);
			else
				push(_tasks, _lock, _condition);
		} else {
			// everything shares one lock
			if (type == FunctionType::Light && _controlEnableLight)
				push(_tasks_light, _lock, _condition);
			else if (type != FunctionType::Heavy && _controlEnableMedium)
				push(_tasks_medium, _lock, _condition);
			else
				push(_tasks, _lock, _condition);
		}
	}

	void TaskController::Start(std::shared_ptr<ISettings> settings)
	{
		auto& tasksettings = settings->GetTaskControllerSettings();
		Start(settings, tasksettings.numLightThreads, tasksettings.numMediumThreads, tasksettings.numHeavyThreads, tasksettings.numAllThreads);
	}

	void TaskController::Start(std::shared_ptr<ISettings> settings, int32_t numthreads)
	{
		_settings = settings;
		if (numthreads == 0)
			throw std::runtime_error("Cannot start a TaskController with 0 threads.");
		_stacks = std::make_shared<StackPool>();
		_numThreads = numthreads;
		if (_numThreads < 1)
			_numThreads = 1;
		if (_numThreads == 1) {
			_numLightThreads = 0;
			_numMediumThreads = 0;
			_numHeavyThreads = 0;
			_numAllThreads = 1;
			_controlEnableFine = false;
			_status.push_back(ThreadStatus::Initializing);
			_statusTime.push_back(std::chrono::steady_clock::now());
			_statusTask.push_back("None");
			_threads.emplace_back(std::thread(&TaskController::InternalLoop_SingleThread, this, 0));
		} else {
			_controlEnableFine = true;
			_controlEnableLight = true;
			_controlEnableMedium = false;
			_controlEnableHeavy = true;
			_numLightThreads = 1;
			_numMediumThreads = 0;
			_numHeavyThreads = _numThreads - 1;
			_numAllThreads = 0;
			for (int32_t i = 0; i < numthreads; i++) {
				_status.push_back(ThreadStatus::Initializing);
				_statusTime.push_back(std::chrono::steady_clock::now());
				_statusTask.push_back("None");
				if (i == 0)
					_threads.emplace_back(std::thread(&TaskController::InternalLoop_LightExclusive, this, i));
				else
					_threads.emplace_back(std::thread(&TaskController::InternalLoop_Heavy, this, i));
			}
		}
	}

	void TaskController::Start(std::shared_ptr<ISettings> settings, int32_t numLightThreads, int32_t numMediumThreads, int32_t numHeavyThreads, int32_t numAllThreads)
	{
		_settings = settings;
		if (numHeavyThreads == 0 && numAllThreads == 0)
			throw std::runtime_error("Cannot start a TaskController with 0 heavy threads.");
		_stacks = std::make_shared<StackPool>();
		_numLightThreads = numLightThreads;
		_numMediumThreads = numMediumThreads;
		_numHeavyThreads = numHeavyThreads;
		_numAllThreads = numAllThreads;
		if (_numAllThreads == 0)
			_numThreads = numLightThreads + numMediumThreads + numHeavyThreads;
		else {
			_numThreads = numAllThreads;
			_numLightThreads = 0;
			_numMediumThreads = 0;
			_numHeavyThreads = 0;
		}
		if (_numThreads < 1 || _numThreads == 1) {
			_numThreads = 1;
			_numAllThreads = 1;
			_numLightThreads = 0;
			_numMediumThreads = 0;
			_numHeavyThreads = 0;
		}
		int32_t i = 0;
		if (_numThreads == 1 || _numAllThreads > 0) {
			_numLightThreads = 0;
			_numMediumThreads = 0;
			_numHeavyThreads = 0;
			_controlEnableFine = false;
			_enableCustomAllocators = true;
			for (int32_t c = 0; c < _numAllThreads; c++, i++) {
				_status.push_back(ThreadStatus::Initializing);
				_statusTime.push_back(std::chrono::steady_clock::now());
				_statusTask.push_back("None");
				_threads.emplace_back(std::thread(&TaskController::InternalLoop_SingleThread, this, i));
			}
		} else {
			_controlEnableFine = true;
			if (_numLightThreads > 0)
				_controlEnableLight = true;
			for (int32_t c = 0; c < _numLightThreads; c++, i++) {
				_status.push_back(ThreadStatus::Initializing);
				_statusTime.push_back(std::chrono::steady_clock::now());
				_statusTask.push_back("None");
				_threads.emplace_back(std::thread(&TaskController::InternalLoop_LightExclusive, this, i));
			}
			if (_numMediumThreads > 0)
				_controlEnableMedium = true;
			for (int32_t c = 0; c < _numMediumThreads; c++, i++) {
				_status.push_back(ThreadStatus::Initializing);
				_statusTime.push_back(std::chrono::steady_clock::now());
				_statusTask.push_back("None");
				_threads.emplace_back(std::thread(&TaskController::InternalLoop_Medium, this, i));
			}
			if (_numHeavyThreads > 0)
				_controlEnableHeavy = true;
			for (int32_t c = 0; c < _numHeavyThreads; c++, i++) {
				_status.push_back(ThreadStatus::Initializing);
				_statusTime.push_back(std::chrono::steady_clock::now());
				_statusTask.push_back("None");
				_threads.emplace_back(std::thread(&TaskController::InternalLoop_Heavy, this, i));
			}
		}
	}

	int32_t TaskController::GetHeavyThreadCount()
	{
		return _numHeavyThreads + _numAllThreads;
	}

	int32_t TaskController::GetMediumThreadCount()
	{
		return _numMediumThreads + _numAllThreads;
	}

	int32_t TaskController::GetLightThreadCount()
	{
		// all of the below can execute light threads and will do so first if some are available
		return (_numLightThreads + _numAllThreads);
	}

	void TaskController::Stop(bool completeall)
	{
		{
			std::unique_lock<std::mutex> guard(_lock);
			_terminate = true;
			_wait = completeall;
			// a frozen controller must still be able to stop
			_freeze = false;
		}
		ReleaseFrozen();
		_condition.notify_all();
		_condition_light.notify_all();
		_condition_medium.notify_all();
		for (std::thread& t : _threads)
			t.join();
		_threads.clear();
		StopTimer();
		DropParked();
		while (_tasks.empty() == false) {
			DisposeEntry(_tasks.front());
			_tasks.pop_front();
		}
		while (_tasks_light.empty() == false) {
			DisposeEntry(_tasks_light.front());
			_tasks_light.pop_front();
		}
		while (_tasks_medium.empty() == false) {
			DisposeEntry(_tasks_medium.front());
			_tasks_medium.pop_front();
		}
	}

	TaskController::~TaskController()
	{
		if (_terminate == false) {
			// we are exiting unexpectedly
			// set terminate and detach the threads so we do not have to wait on them
			_terminate = true;
			for (auto& thread : _threads)
				thread.detach();
			StopTimer();
			DropParked();
			while (_tasks.empty() == false) {
				DisposeEntry(_tasks.front());
				_tasks.pop_front();
			}
			while (_tasks_light.empty() == false) {
				DisposeEntry(_tasks_light.front());
				_tasks_light.pop_front();
			}
			while (_tasks_medium.empty() == false) {
				DisposeEntry(_tasks_medium.front());
				_tasks_medium.pop_front();
			}
		}
	}

	bool TaskController::Busy()
	{
		bool running = true;
		for (int32_t i = 0; i < (int32_t)_status.size(); i++)
			running &= _status[i] == ThreadStatus::Running;
		return !_tasks.empty() || running;
	}

	void TaskController::InternalLoop_LightExclusive(int32_t number)
	{
		_status[number] = ThreadStatus::Waiting;
		while (true) {
			TaskEntry del;
			{
				std::unique_lock<std::mutex> guard(_lockLight);
				// while freeze is [true], this will never return, if freeze is [false] it only returns when [tasks is non-empty], when [terinated and not waiting], or when [terminating and tasks is empty]
				_condition_light.wait(guard, [this] { return _freeze == false && (!_tasks_light.empty() || _terminate && _wait == false || _terminate && _tasks_light.empty()); });
				if (_terminate && _wait == false || _terminate && _tasks_light.empty())
					return;
				del = std::move(_tasks_light.front());
				_tasks_light.pop_front();
			}
			if (del.fn) {
				_status[number] = ThreadStatus::Running;
				_statusTime[number] = std::chrono::steady_clock::now();
				_statusTask[number] = del.fn->GetName();
				Execute(std::move(del), number);
			}
			_status[number] = ThreadStatus::Waiting;
		}
	}

	void TaskController::InternalLoop_Medium(int32_t number)
	{
		_status[number] = ThreadStatus::Waiting;
		while (true) {
			TaskEntry del;
			{
				std::unique_lock<std::mutex> guard(_lockMedium);
				// while freeze is [true], this will never return, if freeze is [false] it only returns when [tasks is non-empty], when [terinated and not waiting], or when [terminating and tasks is empty]
				_condition_medium.wait(guard, [this] { return _freeze == false && (!_tasks_medium.empty() || _terminate && _wait == false || _terminate && _tasks_medium.empty()); });
				if (_terminate && _wait == false || _terminate && _tasks_medium.empty())
					return;
				if (!_tasks_medium.empty()) {
					del = std::move(_tasks_medium.front());
					_tasks_medium.pop_front();
				}
			}
			if (del.fn) {
				_status[number] = ThreadStatus::Running;
				_statusTime[number] = std::chrono::steady_clock::now();
				_statusTask[number] = del.fn->GetName();
				Execute(std::move(del), number);
			}
			_status[number] = ThreadStatus::Waiting;
		}
	}

	void TaskController::InternalLoop_Heavy(int32_t number)
	{
		_status[number] = ThreadStatus::Waiting;
		while (true) {
			TaskEntry del;
			{
				std::unique_lock<std::mutex> guard(_lock);
				// while freeze is [true], this will never return, if freeze is [false] it only returns when [tasks is non-empty], when [terinated and not waiting], or when [terminating and tasks is empty]
				_condition.wait(guard, [this] { return _freeze == false && (!_tasks.empty() || _terminate && _wait == false || _terminate && _tasks.empty()); });
				if (_terminate && _wait == false || _terminate && _tasks.empty())
					return;
				if (!_tasks.empty()) {
					del = std::move(_tasks.front());
					_tasks.pop_front();
				}
			}
			if (del.fn) {
				_status[number] = ThreadStatus::Running;
				_statusTime[number] = std::chrono::steady_clock::now();
				_statusTask[number] = del.fn->GetName();
				Execute(std::move(del), number);
			}
			_status[number] = ThreadStatus::Waiting;
		}
	}

	void TaskController::InternalLoop_SingleThread(int32_t number)
	{
		_status[number] = ThreadStatus::Waiting;
		while (true) {
			TaskEntry del;
			{
				std::unique_lock<std::mutex> guard(_lock);
				// while freeze is [true], this will never return, if freeze is [false] it only returns when [tasks is non-empty], when [terinated and not waiting], or when [terminating and tasks is empty]
				_condition.wait_for(guard, std::chrono::milliseconds(100), [this] { return _freeze == false && (!_tasks_light.empty() || !_tasks_medium.empty() || !_tasks.empty() || _terminate && _wait == false || _terminate && _tasks_light.empty() && _tasks_medium.empty() && _tasks.empty()); });
				if (_terminate && _wait == false || _terminate && _tasks_light.empty() && _tasks_medium.empty() && _tasks.empty())
					return;
				if (_freeze)
					continue;
				if (!_tasks_light.empty()) {
					del = std::move(_tasks_light.front());
					_tasks_light.pop_front();
				} else if (!_tasks_medium.empty()) {
					del = std::move(_tasks_medium.front());
					_tasks_medium.pop_front();
				} else if (!_tasks.empty()) {
					del = std::move(_tasks.front());
					_tasks.pop_front();
				}
			}
			if (del.fn) {
				_status[number] = ThreadStatus::Running;
				_statusTime[number] = std::chrono::steady_clock::now();
				_statusTask[number] = del.fn->GetName();
#ifndef NDEBUG
				if (!del.run) {
					std::unique_lock<std::mutex> finLock(_finishedTasksLock);
					std::string name = std::string(del.fn->GetName());
					auto itr = _finishedTasks.find(name);
					if (itr != _finishedTasks.end())
						_finishedTasks.insert_or_assign(name, itr->second + 1);
					else
						_finishedTasks.insert_or_assign(name, 1);
				}
#endif
				Execute(std::move(del), number);
			}
			_status[number] = ThreadStatus::Waiting;
		}
	}

	uint64_t TaskController::GetCompletedJobs()
	{
		return _completedjobs;
	}

	int32_t TaskController::GetWaitingJobs()
	{
		return (int32_t)_tasks.size() + (int32_t)_tasks_medium.size() + (int32_t)_tasks_light.size();
	}

	int32_t TaskController::GetWaitingLightJobs()
	{
		return (int32_t)_tasks_light.size();
	}

	int32_t TaskController::GetWaitingMediumJobs()
	{
		return (int32_t)_tasks_medium.size();
	}

	int32_t TaskController::GetWaitingHeavyJobs()
	{
		return (int32_t)_tasks.size();
	}

	void TaskController::CollectTasks(std::vector<std::shared_ptr<IFunction>>& heavy, std::vector<std::shared_ptr<IFunction>>& medium, std::vector<std::shared_ptr<IFunction>>& light)
	{
		// the same order as ClearTasks takes the locks
		std::scoped_lock guard(_lock, _lockLight, _lockMedium);
		for (auto& entry : _tasks)
			if (entry.fn && entry.fn->Savable())
				heavy.push_back(entry.fn);
		for (auto& entry : _tasks_medium)
			if (entry.fn && entry.fn->Savable())
				medium.push_back(entry.fn);
		for (auto& entry : _tasks_light)
			if (entry.fn && entry.fn->Savable())
				light.push_back(entry.fn);
		// suspended tasks are saved with their function and its state value, the stack itself cannot be saved
		std::unique_lock<std::mutex> parkGuard(_parkLock);
		std::vector<std::shared_ptr<TaskRun>> stopped;
		for (auto& [ptr, run] : _parked)
			stopped.push_back(run);
		for (auto& run : _frozen)
			stopped.push_back(run);
		for (auto& run : stopped) {
			if (!run->fn || !run->fn->Savable())
				continue;
			switch (run->fn->GetFunctionType()) {
			case FunctionType::Light:
				light.push_back(run->fn);
				break;
			case FunctionType::Medium:
				medium.push_back(run->fn);
				break;
			default:
				heavy.push_back(run->fn);
				break;
			}
		}
	}

	size_t TaskController::GetDataSize()
	{
		size_t sz = ISerializable::GetDataSize() + 4  // version
		            + 1                               // terminate
		            + 1                               // wait
		            + 1                               // active
		            + 4                               // numthreads
		            + 4                               // _numLightThreads
		            + 4                               // _numMediumThreads
		            + 4                               // _numHeavyThreads
		            + 4                               // _numAllThreads
		            + 1                               // _controlEnableFine
		            + 1                               // _controlEnableLight
		            + 1                               // _controlEnableMedium
		            + 1                               // _controlEnableHeavy
		            + 8                               // size of waiting tasks
		            + 8                               // size of waiting tasks_medium
		            + 8                               // size of waiting tasks_light
		            + 8;                              // completedjobs

		std::vector<std::shared_ptr<IFunction>> heavy, medium, light;
		CollectTasks(heavy, medium, light);
		for (auto& task : heavy)
			sz += task->GetLength() + 2;  // + state
		for (auto& task : medium)
			sz += task->GetLength() + 2;
		for (auto& task : light)
			sz += task->GetLength() + 2;
		sz += 8;
		std::unique_lock<std::mutex> execLock(_executedTasksLock);
		for (auto& [str, val] : _executedTasks) {
			sz += Buffer::CalcStringLength(str) + 8;
		}
		return sz;
	}

	bool TaskController::WriteData(Buffer::ArrayBuffer& buffer)
	{
		SAVE_WRITE_EXPR(ISerializable::WriteData(buffer));

		std::vector<std::shared_ptr<IFunction>> heavy, medium, light;
		CollectTasks(heavy, medium, light);

		SAVE_WRITE(buffer, uint32_t, version);
		SAVE_WRITE(buffer, bool, _terminate);
		SAVE_WRITE(buffer, bool, _wait);
		SAVE_WRITE(buffer, bool, _threads.size() > 0);
		SAVE_WRITE(buffer, int32_t, _numThreads);
		SAVE_WRITE(buffer, int32_t, _numLightThreads);
		SAVE_WRITE(buffer, int32_t, _numMediumThreads);
		SAVE_WRITE(buffer, int32_t, _numHeavyThreads);
		SAVE_WRITE(buffer, int32_t, _numAllThreads);
		SAVE_WRITE(buffer, bool, _controlEnableFine);
		SAVE_WRITE(buffer, bool, _controlEnableLight);
		SAVE_WRITE(buffer, bool, _controlEnableMedium);
		SAVE_WRITE(buffer, bool, _controlEnableHeavy);
		SAVE_WRITE(buffer, size_t, heavy.size());
		for (auto& task : heavy) {
			SAVE_WRITE_EXPR(task->WriteData(buffer));
			SAVE_WRITE(buffer, uint16_t, task->GetState());
		}
		SAVE_WRITE(buffer, size_t, medium.size());
		for (auto& task : medium) {
			SAVE_WRITE_EXPR(task->WriteData(buffer));
			SAVE_WRITE(buffer, uint16_t, task->GetState());
		}
		SAVE_WRITE(buffer, size_t, light.size());
		for (auto& task : light) {
			SAVE_WRITE_EXPR(task->WriteData(buffer));
			SAVE_WRITE(buffer, uint16_t, task->GetState());
		}
		SAVE_WRITE(buffer, uint64_t, _completedjobs.load());

		std::unique_lock<std::mutex> execLock(_executedTasksLock);
		SAVE_WRITE(buffer, size_t, _executedTasks.size());
		for (auto& [str, val] : _executedTasks) {
			SAVE_WRITE(buffer, std::string, str);
			SAVE_WRITE(buffer, int64_t, val);
		}
		return true;
	}

	bool TaskController::ReadData(Buffer::ArrayBuffer& buffer, LoadResolver* resolver)
	{
		SetChanged();
		ClearTasks();

		ISerializable::ReadData(buffer, resolver);

		// the data store is not attached yet, InitializeEarly runs after all forms have been read
		std::shared_ptr<IData> data = _data;
		if (!data && resolver)
			data = resolver->GetData();
		if (!data) {
			logwarn("Cannot read the task controller {}: no data store to create the tasks with", GetFormID());
			return false;
		}
		auto settings = _settings ? _settings : data->GetSettings();
		bool reset = settings && settings->ResetTasks();

		uint32_t version = buffer.Read<uint32_t>();
		switch (version) {
		case 0x1:
		case 0x2:  // the layout of 0x2 is the same, only the version number had been bumped
		case 0x3:  // adds the state value of every task
			{
				_terminate = buffer.Read<bool>();
				_wait = buffer.Read<bool>();
				bool active = buffer.Read<bool>();
				_numThreads = buffer.Read<int32_t>();
				_numLightThreads = buffer.Read<int32_t>();
				_numMediumThreads = buffer.Read<int32_t>();
				_numHeavyThreads = buffer.Read<int32_t>();
				_numAllThreads = buffer.Read<int32_t>();
				_controlEnableFine = buffer.Read<bool>();
				_controlEnableLight = buffer.Read<bool>();
				_controlEnableMedium = buffer.Read<bool>();
				_controlEnableHeavy = buffer.Read<bool>();

				// the tasks are only queued here, the workers are started by Start()
				std::deque<TaskEntry>* queues[] = { &_tasks, &_tasks_medium, &_tasks_light };
				for (auto queue : queues) {
					size_t num = buffer.Read<size_t>();
					for (size_t i = 0; i < num; i++) {
						std::shared_ptr<IFunction> func = data->CreateFunction(buffer);
						if (!func) {
							// the stream cannot be continued without knowing the size of the task
							logwarn("Cannot read the task controller {}: task {} of {} could not be created", GetFormID(), i, num);
							return false;
						}
						if (version >= 0x3) {
							uint16_t state = buffer.Read<uint16_t>();
							// a function that cannot continue from a state starts over
							func->SetState(func->Resumable() ? state : 0);
						}
						if (!reset)
							queue->push_back(TaskEntry{ func, nullptr });
						else
							func->Dispose();
					}
				}
				_completedjobs = buffer.Read<uint64_t>();
				(void)active;
				size_t num = buffer.Read<size_t>();
				for (size_t i = 0; i < num; i++) {
					std::string str = buffer.Read<std::string>();
					int64_t val = buffer.Read<int64_t>();
					_executedTasks.insert_or_assign(str, val);
				}
				return true;
			}
		default:
			logwarn("Cannot read the task controller {}: unknown version {}", GetFormID(), version);
			return false;
		}
	}

	size_t TaskController::Hash()
	{
		// return a random number, the assumption is that no matter when we ask the task controller is always in a different state
		return Utility::RandomInt(0, INT32_MAX);
	}

	void TaskController::CopyTo(ISerializable* other)
	{
		throw std::runtime_error("TaskController can not be copied");
	}

	void TaskController::InitializeEarly(LoadResolver* resolver)
	{
		_data = resolver->GetData();
	}

	void TaskController::InitializeLate(LoadResolver* /*resolver*/)
	{
	}

	void TaskController::Delete()
	{
		Clear();
		_data.reset();
	}

	void TaskController::Clear()
	{
		ISerializable::ClearForm();
		_terminate = true;
		_wait = false;
		_condition.notify_all();
		_condition_light.notify_all();
		_condition_medium.notify_all();
		for (std::thread& t : _threads)
			t.detach();
		_threads.clear();
		StopTimer();
		DropParked();
		while (_tasks.empty() == false) {
			DisposeEntry(_tasks.front());
			_tasks.pop_front();
		}
		while (_tasks_light.empty() == false) {
			DisposeEntry(_tasks_light.front());
			_tasks_light.pop_front();
		}
		while (_tasks_medium.empty() == false) {
			DisposeEntry(_tasks_medium.front());
			_tasks_medium.pop_front();
		}
	}

	void TaskController::RegisterFactories()
	{
		if (!_registeredFactories) {
			_registeredFactories = !_registeredFactories;
		}
	}

	size_t TaskController::MemorySize()
	{
		return sizeof(TaskController);
	}

	void TaskController::ClearChanged()
	{
		ISerializable::ClearChanged();
		SetChanged();
	}

	void TaskController::RequestFreeze()
	{
		loginfo("Requesting freezing of execution...");
		// set freezing to true
		_freeze = true;
	}

	bool TaskController::Freeze(std::chrono::milliseconds timeout)
	{
		loginfo("Freezing execution...");
		// set freezing to true
		_freeze = true;
		// a task that freezes the controller itself (for example to save) cannot wait for its own worker
		int32_t self = -1;
		if (auto run = CurrentRun(); run && run->controller == this)
			self = run->worker;

		auto begin = std::chrono::steady_clock::now();
		auto lastReport = begin;
		// all workers have to be idle: tasks either finished, suspended themselves, or stopped at a checkpoint
		while (_threads.size() > 0) {
			std::string running;
			for (int32_t i = 0; i < (int32_t)_status.size(); i++) {
				if (i == self || _status[i] == ThreadStatus::Waiting)
					continue;
				if (!running.empty())
					running += ", ";
				running += _statusTask[i];
			}
			if (running.empty())
				break;
			auto now = std::chrono::steady_clock::now();
			if (timeout != std::chrono::milliseconds::max() && now - begin >= timeout) {
				logwarn("Execution did not freeze within {} ms, still running: {}", timeout.count(), running);
				return false;
			}
			if (now - lastReport >= std::chrono::seconds(5)) {
				logwarn("Waiting for running tasks to reach a checkpoint: {}", running);
				lastReport = now;
			}
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
		loginfo("Frozen execution.");
		return true;
	}

	bool TaskController::IsFrozen()
	{
		return _freeze;
	}

	void TaskController::Thaw()
	{
		loginfo("Thawing execution...");
		_freeze = false;
		// tasks that stopped at a checkpoint continue first
		ReleaseFrozen();
		_condition.notify_all();
		_condition_light.notify_all();
		_condition_medium.notify_all();
		loginfo("Resumed execution.");
	}

	void TaskController::ClearTasks()
	{
		bool locks = false;
		if (!IsFrozen()) {
			// was not frozen so get lock first
			_lock.lock();
			_lockLight.lock();
			_lockMedium.lock();
			locks = true;
		}
		while (_tasks.empty() == false) {
			DisposeEntry(_tasks.front());
			_tasks.pop_front();
		}
		while (_tasks_light.empty() == false) {
			DisposeEntry(_tasks_light.front());
			_tasks_light.pop_front();
		}
		while (_tasks_medium.empty() == false) {
			DisposeEntry(_tasks_medium.front());
			_tasks_medium.pop_front();
		}
		if (locks) {
			_lock.unlock();
			_lockLight.unlock();
			_lockMedium.unlock();
		}
		DropParked();
	}

	void TaskController::GetThreadStatus(std::vector<ThreadStatus>& status, std::vector<const char*>& names, std::vector<std::string>& time)
	{
		if (status.size() < _status.size()) {
			status.resize(_status.size());
			names.resize(_status.size());
			time.resize(_status.size());
		}
		auto now = std::chrono::steady_clock::now();
		for (int32_t i = 0; i < (int32_t)status.size(); i++) {
			status[i] = _status[i];
			names[i] = _statusTask[i];
			time[i] = Logging::FormatTime(std::chrono::duration_cast<std::chrono::microseconds>(now - _statusTime[i]).count());
		}
	}

	std::pair<bool, uint64_t> TaskController::IsActive()
	{
		uint64_t diff = _completedjobs.load() - lasttasks;
		lasttasks = _completedjobs.load();
		if (diff != 0) {
			return { true, diff };
		}
		for (auto stat : _status) {
			if (stat != ThreadStatus::Waiting) {
				return { true, diff };
			}
		}
		if (_tasks_light.size() > 0 || _tasks_medium.size() > 0 || _tasks.size() > 0) {
			return { true, diff };
		}
		if (lasttasks != _completedjobs.load()) {
			lasttasks = _completedjobs.load();
			return { true, diff };
		}
		return { false, diff };
	}

	int64_t TaskController::Working()
	{
		int64_t sum = 0;
		for (auto stat : _status) {
			if (stat != ThreadStatus::Waiting) {
				sum++;
			}
		}
		return sum;
	}

	ISerializable* TaskControllerFactory::CreateForm(IData* data)
	{
		return new TaskController;
	}
	TaskControllerFactory* TaskControllerFactory::GetSingleton()
	{
		static TaskControllerFactory factory;
		return std::addressof(factory);
	}
}
