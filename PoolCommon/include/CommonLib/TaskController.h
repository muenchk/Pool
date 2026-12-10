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

#include "CommonLib/Serializable.h"
#include "CommonLib/Settings.h"
#include "CommonLib/Function.h"
#include "CommonLib/Logging.h"


namespace CommonLib
{

	class LoadResolver;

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
		const uint32_t version = 0x2;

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
		bool _freeze = false;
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
		std::deque<std::shared_ptr<IFunction>> _tasks_light;
		/// <summary>
		/// medium queue, tasks will be handled before regular tasks if available
		/// </summary>
		std::deque<std::shared_ptr<IFunction>> _tasks_medium;
		/// <summary>
		/// regular queue, tasks will be handled first come first serve
		/// </summary>
		std::deque<std::shared_ptr<IFunction>> _tasks;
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

	public:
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
				if (_controlEnableFine) {
					FunctionType type = a_task->GetFunctionType();
					switch (type) {
					case FunctionType::Light:
						if (_controlEnableLight) {
							std::unique_lock<std::mutex> guard(_lockLight);
							if (!bypass) [[likely]]
								_tasks_light.push_back(a_task);
							else
								_tasks_light.push_front(a_task);
							_condition_light.notify_one();
							break;
						}
					case FunctionType::Medium:
						if (_controlEnableMedium) {
							std::unique_lock<std::mutex> guard(_lockMedium);
							if (!bypass) [[likely]]
								_tasks_medium.push_back(a_task);
							else
								_tasks_medium.push_front(a_task);
							_condition_medium.notify_one();
							break;
						}
					case FunctionType::Heavy:
						{
							std::unique_lock<std::mutex> guard(_lock);
							if (!bypass) [[likely]]
								_tasks.push_back(a_task);
							else
								_tasks.push_front(a_task);
							_condition.notify_one();
						}
						break;
					};
				} else {
					FunctionType type = a_task->GetFunctionType();
					switch (type) {
					case FunctionType::Light:
						if (_controlEnableLight) {
							std::unique_lock<std::mutex> guard(_lock);
							if (!bypass) [[likely]]
								_tasks_light.push_back(a_task);
							else
								_tasks_light.push_front(a_task);
							_condition.notify_one();
							break;
						}
					case FunctionType::Medium:
						if (_controlEnableMedium) {
							std::unique_lock<std::mutex> guard(_lock);
							if (!bypass) [[likely]]
								_tasks_medium.push_back(a_task);
							else
								_tasks_medium.push_front(a_task);
							_condition.notify_one();
							break;
						}
					case FunctionType::Heavy:
						{
							std::unique_lock<std::mutex> guard(_lock);
							if (!bypass) [[likely]]
								_tasks.push_back(a_task);
							else
								_tasks.push_front(a_task);
							_condition.notify_one();
						}
						break;
					};
				}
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
		/// Freezes task execution
		/// </summary>
		void Freeze();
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
