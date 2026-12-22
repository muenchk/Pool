/*
* Copyright		@Kai Münch		2026
* This is a preexisting file.
*/

#pragma once

#include <functional>
#include <deque>
#include <thread>
#include <vector>
#include <mutex>
#include <condition_variable>
#include <chrono>
#include <atomic>
#include <memory>
#include <map>
#include <unordered_map>
#include <unordered_set>

#include "CommonLib/Serializable.h"
#include "CommonLib/Settings.h"
#include "CommonLib/Function.h"
#include "CommonLib/Logging.h"
#include "CommonLib/TaskEvent.h"


namespace CommonLib
{

	class LoadResolver;
	struct TaskRun;
	struct StackPool;

	/// <summary>
	/// A queued task. [run] is empty until a worker starts the task; afterwards it holds the fiber (the task's own stack)
	/// so a task that suspended itself can continue where it stopped. Only [fn] is ever saved.
	/// </summary>
	struct TaskEntry
	{
		std::shared_ptr<IFunction> fn;
		std::shared_ptr<TaskRun> run;
	};

	/// <summary>
	/// Executes IFunction tasks on a pool of worker threads. Every task runs on its own boost::context stack (a fiber).
	/// A task can suspend itself (TaskEvent::Wait, TaskController::YieldTask) without blocking its worker thread, the worker
	/// then runs other tasks, and the task continues, possibly on another worker, once it is woken up.
	/// Because of this a task can wait for something that needs further tasks to be run (nested resolves) without
	/// deadlocking, even on a single thread.
	/// Saving: the tasks (queued ones and suspended ones) are saved, the stacks are not. A suspended task is saved like
	/// a task that was never started and begins from the start after loading.
	/// </summary>
	class TaskController : public ISerializable

	{
	public:
		enum class ThreadStatus
		{
			Initializing,
			Running,
			Waiting
		};

	private:
		const uint32_t version = 0x3;

		friend class LoadResolver;
		friend class LoadResolverGrammar;

		/// <summary>
		/// Parallel function that executes the waiting tasks
		/// </summary>
		/// <param name="number"></param>
		void InternalLoop_Heavy(int32_t number);

		/// <summary>
		/// Parallel function that executes the waiting tasks
		/// </summary>
		/// <param name="number"></param>
		void InternalLoop_Medium(int32_t number);

		/// <summary>
		/// Parallel function that only executes the waiting light tasks
		/// </summary>
		/// <param name="number"></param>
		void InternalLoop_LightExclusive(int32_t number);

		/// <summary>
		/// Parallel function that only executes the waiting light tasks
		/// </summary>
		/// <param name="number"></param>
		void InternalLoop_SingleThread(int32_t number);

		/// <summary>
		/// shared pointer to session
		/// </summary>
		std::shared_ptr<ISettings> _settings;
		/// <summary>
		/// shared pointer to data
		/// </summary>
		std::shared_ptr<IData> _data;

		/// <summary>
		/// disables lua support
		/// </summary>
		bool _disableLua = false;

		/// <summary>
		/// whether to terminate the TaskController
		/// </summary>
		bool _terminate = false;
		/// <summary>
		/// whether to wait for the completion of all tasks
		/// </summary>
		bool _wait = false;
		/// <summary>
		/// freezes thread execution without terminating threads or discarding tasks
		/// </summary>
		std::atomic<bool> _freeze{ false };
		std::condition_variable _condition;
		std::condition_variable _condition_light;
		std::condition_variable _condition_medium;
		/// <summary>
		/// threads that run InternalLoop
		/// </summary>
		std::vector<std::thread> _threads;
		/// <summary>
		/// light queue, tasks will be handled before medium and regular tasks if available
		/// </summary>
		std::deque<TaskEntry> _tasks_light;
		/// <summary>
		/// medium queue, tasks will be handled before regular tasks if available
		/// </summary>
		std::deque<TaskEntry> _tasks_medium;
		/// <summary>
		/// regular queue, tasks will be handled first come first serve
		/// </summary>
		std::deque<TaskEntry> _tasks;
		/// <summary>
		/// locks access to _tasks
		/// </summary>
		std::mutex _lock;
		/// <summary>
		/// locks access to _tasks_light
		/// </summary>
		std::mutex _lockLight;
		/// <summary>
		/// locks access to _tasks_medium
		/// </summary>
		std::mutex _lockMedium;
		/// <summary>
		/// number of jobs completed in this session/this instance
		/// </summary>
		std::atomic<uint64_t> _completedjobs;
		/// <summary>
		/// current thread status
		/// </summary>
		std::vector<ThreadStatus> _status;
		/// <summary>
		/// current thread working begin
		/// </summary>
		std::vector<std::chrono::steady_clock::time_point> _statusTime;
		/// <summary>
		/// current task handled by threads
		/// </summary>
		std::vector<const char*> _statusTask;
		/// <summary>
		/// number of threads used by this instance
		/// </summary>
		int32_t _numThreads = 0;
		int32_t _numLightThreads = 0;
		int32_t _numMediumThreads = 0;
		int32_t _numHeavyThreads = 0;
		int32_t _numAllThreads = 0;
		/// <summary>
		/// map holding the number of individual executed tasks
		/// </summary>
		std::unordered_map<std::string, int64_t> _executedTasks;
		std::mutex _executedTasksLock;
#ifndef NDEBUG
		std::unordered_map<std::string, int64_t> _finishedTasks;
		std::mutex _finishedTasksLock;
#endif

		bool _controlEnableFine = true;
		bool _controlEnableLight = true;
		bool _controlEnableMedium = true;
		bool _controlEnableHeavy = true;

		bool _enableCustomAllocators = false;

		std::chrono::steady_clock::time_point last = std::chrono::steady_clock::now();
		uint64_t lasttasks = 0;

		friend class TaskEvent;

		/// <summary>
		/// stacks of the fibers, recycled
		/// </summary>
		std::shared_ptr<StackPool> _stacks;
		/// <summary>
		/// tasks that suspended themselves and wait for an event. They own the fibers.
		/// </summary>
		std::unordered_map<TaskRun*, std::shared_ptr<TaskRun>> _parked;
		std::mutex _parkLock;
		/// <summary>
		/// tasks that stopped at a checkpoint because of a freeze request. They continue on Thaw().
		/// </summary>
		std::vector<std::shared_ptr<TaskRun>> _frozen;
		/// <summary>
		/// puts the tasks that stopped at a checkpoint back into the queues, if the controller is not frozen anymore
		/// </summary>
		void ReleaseFrozen();

		/// <summary>
		/// deadlines of parked tasks
		/// </summary>
		std::multimap<std::chrono::steady_clock::time_point, std::weak_ptr<TaskEvent>> _timers;
		std::mutex _timerLock;
		std::condition_variable _timerCond;
		std::thread _timerThread;
		bool _timerStop = false;
		void TimerLoop();
		void AddTimer(std::chrono::steady_clock::time_point deadline, std::shared_ptr<TaskEvent> event);
		void StopTimer();

		/// <summary>
		/// puts the entry into the queue of its function type
		/// </summary>
		void Enqueue(TaskEntry entry, bool front);
		/// <summary>
		/// runs (or continues) the entry on the calling worker until it finishes or suspends itself
		/// </summary>
		void Execute(TaskEntry entry, int32_t worker);
		/// <summary>
		/// worker side of a suspension: the task of [run] waits on [event]
		/// </summary>
		void Park(std::shared_ptr<TaskRun> run);
		/// <summary>
		/// continues the parked task [run] (called when its event is set or timed out)
		/// </summary>
		void Resume(TaskRun* run);
		/// <summary>
		/// destroys all parked tasks (their stacks are unwound)
		/// </summary>
		void DropParked();
		void DisposeEntry(TaskEntry& entry);
		/// <summary>
		/// all tasks that can be saved: queued and parked ones, sorted by function type
		/// </summary>
		void CollectTasks(std::vector<std::shared_ptr<IFunction>>& heavy, std::vector<std::shared_ptr<IFunction>>& medium, std::vector<std::shared_ptr<IFunction>>& light);

	public:
		/// <summary>
		/// Whether the calling code runs inside a task of a TaskController (on a fiber)
		/// </summary>
		static bool InTask();
		/// <summary>
		/// The controller that runs the calling task, nullptr outside of a task
		/// </summary>
		static TaskController* CurrentController();
		/// <summary>
		/// Lets other queued tasks run first: the calling task suspends and goes to the end of its queue.
		/// Outside of a task this does nothing.
		/// </summary>
		static void YieldTask();
		/// <summary>
		/// Safe point for long running tasks. If a freeze has been requested the calling task stops here (its worker thread
		/// is free for the freeze to complete) and continues after Thaw(). Call it between steps, where the task, including
		/// the state value of the IFunction, is consistent: this is where a save sees the task. Outside of a task this does nothing.
		/// </summary>
		static void Checkpoint();

		static const uint32_t kFormType = FormType::TaskController;


		/// <summary>
		/// Returns a singleton for the TaskController class
		/// </summary>
		/// <returns></returns>
		static TaskController* GetSingleton();

		/// <summary>
		/// Adds a new task to the execution queue
		/// </summary>
		/// <param name="a_task"></param>
		template <class T, typename = std::enable_if<std::is_base_of<IFunction, T>::value>>
		void AddTask(std::shared_ptr<T> a_task, bool bypass = false)
		{
			if (a_task) {
				Enqueue(TaskEntry{ a_task, nullptr }, bypass);
				std::unique_lock<std::mutex> execLock(_executedTasksLock);
				int32_t type = (int32_t)a_task->GetType();
				std::string name = std::string(a_task->GetName() /*typeid(T).name()) + " | " + std::string((char*)&type* 4*/);
				auto itr = _executedTasks.find(name);
				if (itr != _executedTasks.end())
					_executedTasks.insert_or_assign(name, itr->second + 1);
				else
					_executedTasks.insert_or_assign(name, 1);
			} else {
				logcritical("Tried to add nullptr as task to taskcontroller");
			}
		}

		int32_t GetNumThreads()
		{
			return _numThreads;
		}

		void LockExecutedTasks()
		{
			_executedTasksLock.lock();
		}

		void UnlockExecutedTasks()
		{
			_executedTasksLock.unlock();
		}

		auto BeginExecutedTasks()
		{
			return _executedTasks.begin();
		}

		auto EndExecutedTasks()
		{
			return _executedTasks.end();
		}
#ifndef NDEBUG

		void LockFinishedTasks()
		{
			_finishedTasksLock.lock();
		}

		void UnlockFinishedTasks()
		{
			_finishedTasksLock.unlock();
		}

		auto BeginFinishedTasks()
		{
			return _finishedTasks.begin();
		}

		auto EndFinishedTasks()
		{
			return _finishedTasks.end();
		}
#endif
		/// <summary>
		/// Starts the TaskController
		/// </summary>
		/// <param name="numthreads"></param>
		void Start(std::shared_ptr<ISettings> settings);
		/// <summary>
		/// Starts the TaskController
		/// </summary>
		/// <param name="numthreads"></param>
		void Start(std::shared_ptr<ISettings> settings, int32_t numthreads);
		/// <summary>
		/// Starts the TaskController
		/// </summary>
		/// <param name="session"></param>
		/// <param name="numthreads"></param>
		void Start(std::shared_ptr<ISettings> settings, int32_t numLightThreads, int32_t numMediumThreads, int32_t numHeavyThreads, int32_t numAllThreads);
		/// <summary>
		/// Stops the TaskController, optionally waiting for the completion of all tasks
		/// </summary>
		/// <param name="completeall"></param>
		void Stop(bool completeall = true);

		/// <summary>
		/// returns the number of threads handling heavy tasks
		/// </summary>
		/// <returns></returns>
		int32_t GetHeavyThreadCount();
		/// <summary>
		/// returns the number of threads handling medium tasks
		/// </summary>
		/// <returns></returns>
		int32_t GetMediumThreadCount();
		/// <summary>
		/// returns the number of threads handling light tasks
		/// </summary>
		/// <returns></returns>
		int32_t GetLightThreadCount();

		virtual ~TaskController();

		/// <summary>
		/// Checks whether there are tasks being executed or currently waiting
		/// </summary>
		/// <returns></returns>
		bool Busy();

		/// <summary>
		/// instead of waiting for the controller to freeze, the function returns after notifying the threads of the freeze
		/// </summary>
		void RequestFreeze();
		/// <summary>
		/// Freezes task execution: waits until every running task has finished, suspended itself (wait, yield) or reached a
		/// Checkpoint(). A task that calls Freeze itself is not waited for. Tasks that do not reach a checkpoint are reported
		/// in the log every 5 seconds.
		/// </summary>
		/// <param name="timeout">longest time to wait, the default waits forever</param>
		/// <returns>false if the controller did not freeze in time; it stays frozen until Thaw()</returns>
		bool Freeze(std::chrono::milliseconds timeout = std::chrono::milliseconds::max());
		/// <summary>
		/// Resumes task execution
		/// </summary>
		void Thaw();

		/// <summary>
		/// Clears all waiting tasks
		/// </summary>
		void ClearTasks();

		/// <summary>
		/// returns whether the controller is currently frozen
		/// </summary>
		/// <returns></returns>
		bool IsFrozen();

		/// <summary>
		/// Disables Lua support
		/// </summary>
		inline void SetDisableLua() { _disableLua = true; }

		/// <summary>
		/// Returns the number of completed jobs
		/// </summary>
		/// <returns></returns>
		uint64_t GetCompletedJobs();
		/// <summary>
		/// Returns the number of waiting jobs
		/// </summary>
		/// <returns></returns>
		int32_t GetWaitingJobs();
		int32_t GetWaitingLightJobs();
		int32_t GetWaitingMediumJobs();
		int32_t GetWaitingHeavyJobs();

		std::pair<bool, uint64_t> IsActive();
		int64_t Working();

		void GetThreadStatus(std::vector<ThreadStatus>& status, std::vector<const char*>& names, std::vector<std::string>& time);

#pragma region InheritedForm

		size_t GetDataSize() override;
		bool WriteData(Buffer::ArrayBuffer& buffer) override;
		bool ReadData(Buffer::ArrayBuffer& buffer, LoadResolver* resolver) override;
		virtual size_t Hash();
		virtual void CopyTo(ISerializable* other) override;

		/// <summary>
		/// Early initialiazation pass [is executed once all forms have been loaded
		/// </summary>
		/// <param name="resolver"></param>
		void InitializeEarly(LoadResolver* resolver) override;
		/// <summary>
		/// late initialization pass [is executed once all Initialize Early has been called for all forms]
		/// </summary>
		/// <param name="resolver"></param>
		void InitializeLate(LoadResolver* resolver) override;
		uint32_t GetType() override
		{
			return FormType::TaskController;
		}
		static int32_t GetTypeStatic()
		{
			return FormType::TaskController;
		}
		void Delete() override;
		void Clear() override;
		inline static bool _registeredFactories = false;
		static void RegisterFactories();
		size_t MemorySize() override;
		void ClearChanged() override;

#pragma endregion
	};

	class TaskControllerFactory : public ISerializableFactory
	{
	public:
		// Inherited via ISerializableFactory
		ISerializable* CreateForm(IData* data) override;

		static TaskControllerFactory* GetSingleton();
	};
}
