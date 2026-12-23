/*
* Copyright		@Kai Münch		2026
* This is a preexisting file.
*/

#include "CommonLib/Data.h"
#include "CommonLib/ExecutionHandler.h"
#include "CommonLib/Processes.h"
#include "CommonLib/Logging.h"
#include "CommonLib/Data.h"
#include "CommonLib/BufferOperations.h"
#include "CommonLib/IPCommManager.h"
#include "CommonLib/Settings.h"
#include "CommonLib/LoadResolver.h"
#include "CommonLib/TaskController.h"
#include "CommonLib/Utility.h"
#include <functional>
//#include <io.h>

namespace CommonLib
{

	ExecutionHandler::ExecutionHandler()
	{
	}
	ExecutionHandler::~ExecutionHandler()
	{
		Clear();
		if (_loadData)
			delete _loadData;
	}

	void ExecutionHandler::Init(std::shared_ptr<ISettings> settings, Ref<TaskController> threadpool, std::shared_ptr<IData> data)
	{
		loginfo("Init execution handler");
		_maxConcurrentExecutions = settings->Execution_MaxConcurrentExecutions() > 0 ? settings->Execution_MaxConcurrentExecutions() : 1;
		_populationSize = _maxConcurrentExecutions * 2;
		_threadpool = threadpool;
		_settings = settings;
		_data = data;
	}

	ExecutionHandler* ExecutionHandler::GetSingleton()
	{
		static ExecutionHandler handler;
		return std::addressof(handler);
	}

	#if defined(unix) || defined(__unix__) || defined(__unix)
	#	pragma GCC diagnostic push
	#	pragma GCC diagnostic ignored "-Wunused-parameter"
	#elif defined(_WIN32) || defined(_WIN64) || defined(__CYGWIN__)
	#	pragma warning(push)
	#	pragma warning(disable: 4100)
	#endif
	void ExecutionHandler::SetEnableFragments(bool enable)
	{
	#if defined(unix) || defined(__unix__) || defined(__unix)
		_enableFragments = enable;
	#elif defined(_WIN32) || defined(_WIN64) || defined(__CYGWIN__)
		_enableFragments = false;
		logcritical("Fragments are not available under windows");
	#endif
	}
	#if defined(unix) || defined(__unix__) || defined(__unix)
	#	pragma GCC diagnostic pop
	#elif defined(_WIN32) || defined(_WIN64) || defined(__CYGWIN__)
	#	pragma warning(pop)
	#endif

	void ExecutionHandler::Clear()
	{
		if (_threadStopToken)
			_threadStopToken->request_stop();

		if (_thread.joinable())
			_thread.detach();
		_waitforjob.notify_all();
		_thread = {};
		if (_threadTSStopToken)
			_threadTSStopToken->request_stop();
		if (_threadTS.joinable())
			_threadTS.detach();
		_startingLockCond.notify_all();
		_threadTS = {};
		if (_threadExecutionStopToken)
			_threadExecutionStopToken->request_stop();
		if (_threadExecution.joinable())
			_threadExecution.detach();
	#if defined(unix) || defined(__unix__) || defined(__unix)
		_waitCond.notify_all();
	#endif
		_threadExecution = {};
		ISerializable::ClearForm();
		_cleared = true;
		while (!_waitingExecutions.empty())
		{
			Ref<Execution> exec = _waitingExecutions.front();
			_waitingExecutions.pop_front();
			if (exec && _data)
				_data->DeleteForm(exec);
		}
		while (!_waitingExecutionsExec.empty()) {
			Ref<Execution> test = _waitingExecutionsExec.front();
			_waitingExecutionsExec.pop_front();
			if (test && _data)
				_data->DeleteForm(test);
		}
		for (auto exec : _runningExecutions) {
			exec->KillProcess();
			StopExecution(exec);
		}
		_runningExecutions.clear();
		_handleExecutions.clear();
		while (_startingExecutions.size() > 0)
			_startingExecutions.pop();
		for (auto exec : _stoppingExecutions)
		{
			StopExecution(exec);
		}
		_settings.reset();
		_threadpool.reset();
		_stoppingExecutions.clear();
		_currentExecutions = 0;
		_active = false;
		_nextid = 1;
		_enableFragments = false;
		_stopHandler = true;
		_finishexecutions = false;
	}

	void ExecutionHandler::CopyTo(ISerializable* other)
	{
		throw std::runtime_error("ExecutionHandler can not be copied");
	}

	void ExecutionHandler::RegisterFactories()
	{
		if (!_registeredFactories) {
			_registeredFactories = !_registeredFactories;
			Data::RegisterFunctionFactory(ExecInitExecutionsCallback::GetTypeStatic(), ExecInitExecutionsCallbackFunctionFactory::GetSingleton());
			Data::RegisterFunctionFactory(WriteExecutionInputCallback::GetTypeStatic(), WriteExecutionInputCallbackFunctionFactory::GetSingleton());
		}
	}


	void ExecutionHandler::SetMaxConcurrentExecutions(int32_t maxConcurrentExecutions)
	{
		loginfo("Set max concurrent execs to {}", maxConcurrentExecutions);
		_maxConcurrentExecutions = maxConcurrentExecutions > 0 ? maxConcurrentExecutions : 1;
		_handleExecutions.resize(_maxConcurrentExecutions);
		_populationSize = _maxConcurrentExecutions * 2;
	}

	void ExecutionHandler::StartHandlerAsIs()
	{
		if (_cleared) {
			logcritical("Cannot Start Handler on a cleared class.");
			return;
		}
		loginfo("Start execution handler");
		// check that the handler isn't active already
		{
			std::unique_lock<std::mutex> guard(_toplevelsync);
			if (_active) {
				logcritical("ExecutionHandler is already running");
				return;
			} else {
				_active = true;
				loginfo("Started Execution Handler");
			}
		}
		// start thread
		_threadStopToken = std::make_shared<stop_token>();
		_threadTSStopToken = std::make_shared<stop_token>();
		_thread = std::thread(std::bind(&ExecutionHandler::InternalLoop, this, std::placeholders::_1), _threadStopToken);
		_threadTS = std::thread(std::bind(&ExecutionHandler::ExecutionStarter, this, std::placeholders::_1), _threadTSStopToken);
		_threadExecutionStopToken = std::make_shared<stop_token>();
	#if defined(unix) || defined(__unix__) || defined(__unix)
		_threadTest = std::thread(std::bind(&ExecutionHandler::ExecutionWaiter, this, std::placeholders::_1), _threadExecutionStopToken);
	#endif
	}

	void ExecutionHandler::StartHandler()
	{
		if (_cleared) {
			logcritical("Cannot Start Handler on a cleared class.");
			return;
		}
		loginfo("Start execution handler");
		// check that the handler isn't active already
		{
			std::unique_lock<std::mutex> guard(_toplevelsync);
			if (_active) {
				logcritical("ExecutionHandler is already running");
				return;
			} else {
				_active = true;
				loginfo("Started Execution Handler");
			}
		}
		// reset internal class values
		{
			std::unique_lock<std::mutex> guard(_lockqueue);
			_currentExecutions = 0;
			// delete all waiting tests
			while (_waitingExecutions.empty() == false) {
				auto exec = _waitingExecutions.front();
				_waitingExecutions.pop_front();
				exec->_exitreason = Execution::ExitReason::InitError;
				// call _callback if exec has finished
				_threadpool->AddTask(exec->_callback);
			}
			// delete all waiting initialized exec
			while (_waitingExecutionsExec.empty() == false) {
				auto exec = _waitingExecutionsExec.front();
				_waitingExecutionsExec.pop_front();
				exec->_exitreason = Execution::ExitReason::InitError;
				exec->InValidate();
				// call _callback if exec has finished
				_threadpool->AddTask(exec->_callback);
			}
			// delete all running tests
			for (Ref<Execution> exec : _runningExecutions) {
				exec->KillProcess();
				exec->_exitreason = Execution::ExitReason::InitError;
				exec->InValidate();
				// call _callback if test has finished
				_threadpool->AddTask(exec->_callback);
			}
			_runningExecutions.clear();
			// wake anything that may sleep here
			_waitforhandler.notify_all();
			_waitforjob.notify_all();
			// don't reset nextid, as it should be unique as long as the class exists
			// _nextid = 0;
			_stopHandler = false;
			_finishexecutions = false;
			_thread = {};
		}
		// start thread
		_threadStopToken = std::make_shared<stop_token>();
		_threadTSStopToken = std::make_shared<stop_token>();
		_thread = std::thread(std::bind(&ExecutionHandler::InternalLoop, this, std::placeholders::_1), _threadStopToken);
		_threadTS = std::thread(std::bind(&ExecutionHandler::ExecutionStarter, this, std::placeholders::_1), _threadTSStopToken);
		_threadExecutionStopToken = std::make_shared<stop_token>();
	#if defined(unix) || defined(__unix__) || defined(__unix)
		_threadExecution = std::thread(std::bind(&ExecutionHandler::ExecutionWaiter, this, std::placeholders::_1), _threadExecutionStopToken);
	#endif
	}

	void ExecutionHandler::ReinitHandler()
	{
		_threadStopToken->request_stop();
		_stale = true;
		_threadStopToken = std::make_shared<stop_token>();
		_thread.detach();
		_thread = std::thread(std::bind(&ExecutionHandler::InternalLoop, this, std::placeholders::_1), _threadStopToken);
	}

	void ExecutionHandler::StopHandler()
	{
		_stopHandler = true;
		_waitforjob.notify_all();
		_startingLockCond.notify_all();
	}

	void ExecutionHandler::WaitOnHandler()
	{
		std::unique_lock<std::mutex> guard(_toplevelsync);
		if (!_active)
			return;
		else {
			_waitforhandler.wait(guard);
			return;
		}
	}

	void ExecutionHandler::StopHandlerAfterExecutionsFinishAndWait()
	{
		_finishexecutions = true;
		_stopHandler = true;
		std::unique_lock<std::mutex> guard(_toplevelsync);
		if (!_active)
			return;
		else {
			_waitforhandler.wait(guard);
			return;
		}
	}

	bool ExecutionHandler::IsStale(std::chrono::milliseconds dur)
	{
		return (std::chrono::steady_clock::now() - _lastExec) > dur;
	}

	bool ExecutionHandler::AddTest(Ref<IInput> input, std::shared_ptr<IFunction> callback, bool bypass, bool replay)
	{
		StartProfiling;

		if (!input) {
			logcritical("Trying to add empty test");
			return false;
		}
		if (!callback)
		{
			logcritical("Trying to add test with empty callback");
			return false;
		}
		loginfo("{}: Adding new test", ISerializable::PrintForm(input));

		if (input->GetSequenceLength() == 0)
			return false;

		uint64_t id = 0;
		{
			std::unique_lock<std::mutex> guard(_lockqueue);
			id = _nextid++;
		}
		Ref<Execution> test = _data->CreateForm<Execution>();
		test->SetFlag(ISerializable::SerializableFlags::DoNotFree);
		test->Init(callback, id);
		if (test->_exitreason & Execution::ExitReason::InitError) {
			_data->DeleteForm(test);
			return false;
		}
		test->_running = false;
		test->_input = input;
		test->_reactiontime = {};
		test->_output.clear();
		test->_output.shrink_to_fit();

		bool stateerror = false;
		//if (_oracle->GetOracletype() == Oracle::PUTType::Script)
		//	test->_scriptArgs = Lua::GetScriptArgs(std::bind(&Oracle::GetScriptArgs, _oracle, std::placeholders::_1, std::placeholders::_2), test, stateerror);
		if (stateerror) {
			logcritical("Add Execution cannot be completed, as the calling thread lacks a lua context.");
			_data->DeleteForm(test);
			return false;
		}
		{
			std::unique_lock<std::mutex> guard(_lockqueue);
			if (bypass)
				_waitingExecutions.push_front(test);
			else
				_waitingExecutions.push_back(test);
		}
		_waitforjob.notify_all();
		_startingLockCond.notify_all();
		PROF_3(TimeProfiling, "");
		LOG_1("{}: Finished adding new test", ISerializable::PrintForm(input));
		return true;
	}

	void ExecutionHandler::InitExecutions()
	{
		while (_waitingExecutionsExec.size() < _populationSize && _waitingExecutions.size() > 0) {
			Ref<Execution> exec;
			{
				std::unique_lock<std::mutex> guard(_lockqueue);
				if (_waitingExecutions.size() > 0) {
					exec = _waitingExecutions.front();
					_waitingExecutions.pop_front();
				} else
					return;
			}
			exec->PrepareForExecution();
			// if we cannot initialize pipes and status just call callback and be done with it
			if (exec->_exitreason & Execution::ExitReason::InitError) {
				_threadpool->AddTask(exec->_callback);
				LOG_3("test cannot be initialized");
				return;
			}
			{
				std::unique_lock<std::mutex> guard(_lockqueue);
				_waitingExecutionsExec.push_back(exec);
			}
		}
	}

	void ExecutionHandler::InitExecutionsLockFree()
	{
		while (_waitingExecutionsExec.size() < _populationSize && _waitingExecutions.size() > 0) {
			Ref<Execution> exec = _waitingExecutions.front();
			_waitingExecutions.pop_front();
			exec->PrepareForExecution();
			// if we cannot initialize pipes and status just call callback and be done with it
			if (exec->_exitreason & Execution::ExitReason::InitError) {
				_threadpool->AddTask(exec->_callback);
				LOG_3("test cannot be initialized");
				return;
			}
			_waitingExecutionsExec.push_back(exec);
		}
	}

	bool ExecutionHandler::StartExecution(Ref<Execution> exec)
	{
		StartProfiling;

		LOG_3("start test {}", uintptr_t(exec.get()));
		// start test
		// if successful: add test to list of active tests and update _currentTests
		// give test its first _input on startup
		// if unsuccessful: report error and complete test-case as failed
		if (!Processes::StartPUTProcess(exec.get()))
		{
			exec->_exitreason = Execution::ExitReason::InitError;
			// invalidate so no more functions can be called on the test
			exec->InValidate();
			// call _callback if test has finished
			_threadpool->AddTask(exec->_callback);
			LOG_3("test cannot be started");
			PROF_3(TimeProfiling, "");
			return false;
		}
		LOG_4("started process");
		exec->_running = true;
		exec->_starttime = std::chrono::steady_clock::now();
		exec->_timeouttime = exec->_starttime + std::chrono::nanoseconds(_settings->Execution_Timeout());
		if (exec->_executable->GetApplicationType() != Executable::ApplicationType::CMD && exec->_executable->GetApplicationType() != Executable::ApplicationType::Script) {
			if (_enableFragments) {
				bool error = false;
				exec->SendNext(error);
			} else {
				std::string all = "";
				while (exec->_input->HasNextInput())
					all += exec->_input->GetNextInput();
				IPCommManager::GetSingleton()->Write(exec, all.c_str(), 0, all.size());
			}
		} else if (exec->_executable->GetApplicationType() == Executable::ApplicationType::Script) {
			// if it is a script we can dump a special string onto the stdin of the put
			//test->WriteInput(test->_scriptArgs, true);

	#if defined(unix) || defined(__unix__) || defined(__unix)
			//if (test->_scriptArgs.size() >= PIPE_SIZE_LINUX) {
			auto callback = _data->CreateFunction<WriteExecutionInputCallbackFunctionFactory, WriteExecutionInputCallback>();
					(Functions::WriteTestInputCallback::Create());
				callback->_test = test;
				callback->length = test->_scriptArgs.size();
				callback->data = new char[test->_scriptArgs.size()];
				memcpy(callback->data, test->_scriptArgs.c_str(), test->_scriptArgs.size());
				_threadpool->AddTask(callback, true);
			//} else {
		
			//	IPCommManager::GetSingleton()->Write(test, test->_scriptArgs.c_str(), 0, test->_scriptArgs.size());
				/* size_t offset = 0;
				long written = 1;
				size_t length = test->_scriptArgs.size();
				while (written != 0 && length > 0) {
					written = test->Write(test->_scriptArgs.c_str(), offset, length);
					// update write information
					offset += written;
					length -= written;
					if (written == -1) {
						break;
					} else if (length <= 0) {
						break;
					}
				}*/
			//}
	#elif defined(_WIN32) || defined(_WIN64) || defined(__CYGWIN__)
			IPCommManager::GetSingleton()->Write(exec, exec->_scriptArgs.c_str(), 0, exec->_scriptArgs.size());
	#endif
		}
		_currentExecutions++;
		exec->_exitreason = Execution::ExitReason::Running;
		LOG_3("test started");
		PROF_3(TimeProfiling, "");
		return true;
	}

	void ExecutionHandler::StopExecution(Ref<Execution> exec)
	{
		// clean up _input length (cut the sequence to last executed
		if (_enableFragments) {
			//exec->TrimInput();
		}
		exec->_exitcode = exec->GetExitCode();
		if (!exec->WaitAndKillProcess()) {
	#if defined(unix) || defined(__unix__) || defined(__unix)
			std::unique_lock<std::mutex> guards(_waitQueueLock);
			_waitQueue.push_back(exec->processid);
			//logmessage("Waiting Process, Queue: {}", _waitQueue.size());
			_waitCond.notify_one();
	#endif
		}
		// invalidate so no more functions can be called on the test
		exec->InValidate();
		// call _callback if test has finished
		_threadpool->AddTask(exec->_callback);
		_currentExecutions--;
	}

	void ExecutionHandler::ExecutionStarter(std::shared_ptr<stop_token> stoken)
	{
		std::chrono::nanoseconds waittime = std::chrono::microseconds(100);
		if (!_settings->Execution_DisableExecutionHandlerSleep())
			waittime = _waittime;
		Ref<Execution> test;
		Ref<Execution> testweak;
		int32_t newtests = 0;
		while (_stopHandler == false || _finishexecutions || stoken->stop_requested() == false) {
			std::unique_lock<std::mutex> guard(_startingLock);
			newtests = 0;
			if (_freeze)
			{
				_frozenStarter = true;
				if (!(_freeze_waitforexecutioncompletion == true && _waitingExecutionsExec.size() > 0 || _waitingExecutions.size() > 0)) {
					_freezecond.wait_for(guard, std::chrono::milliseconds(100), [this] { return _stopHandler || !_freeze; });
					if (_freeze)
						continue;
				}
			}
			else
			{
				if (_frozenStarter)
					_frozenStarter = false;
			}
		
			// while we are not at the max concurrent tests, there are tests waiting to be executed and we are not FROZEN
			if (_currentExecutions + newtests < _maxConcurrentExecutions && (_waitingExecutionsExec.size() > 0 || _waitingExecutions.size() > 0) && (!_frozen || _frozen && _freeze_waitforexecutioncompletion)) {
				std::unique_lock<std::mutex> guards(_lockqueue);
				while (_currentExecutions + newtests < _maxConcurrentExecutions && (_waitingExecutionsExec.size() > 0 || _waitingExecutions.size() > 0)) {
					testweak.reset();
					{
						if (_waitingExecutionsExec.size() > 0) {
							testweak = _waitingExecutionsExec.front();
							_waitingExecutionsExec.pop_front();
						} else {
							// if there aren't any tests ready for execution grab some that aren't and make them ready
							InitExecutionsLockFree();
							if (_waitingExecutionsExec.size() > 0) {
								testweak = _waitingExecutionsExec.front();
								_waitingExecutionsExec.pop_front();
							}
						}
					}
					_startingExecutions.push(testweak);
					newtests++;
				}
			}
			if (newtests > 0) {
				_threadpool->AddTask(_data->CreateFunction<ExecInitExecutionsCallbackFunctionFactory, IFunction>());
			}
				
			while (_startingExecutions.size() > 0)
			{
				test = _startingExecutions.front();
					_startingExecutions.pop();
				if (test) {
					if (StartExecution(test)) {
						Spinlock guardm(_runningExecutionsFlag);
						_runningExecutions.push_back(test);
						LOG_3("Added execution to running queue");
						_waitforjob.notify_all();
					}
				}
			}

			_startingLockCond.wait_for(guard, waittime, [this] { return _stopHandler || (!_waitingExecutions.empty() || !_waitingExecutionsExec.empty()) && _currentExecutions < _maxConcurrentExecutions; });
		}
	}

	void ExecutionHandler::ExecutionWaiter(std::shared_ptr<stop_token> stoken)
	{
		loginfo("Starting Test Waiter");
		if (stoken->stop_requested())
			return;
	#if defined(unix) || defined(__unix__) || defined(__unix)
		loginfo("Starting Test Waiter Unix");
		pid_t pid;
		std::deque<pid_t> internalQueue;
		while (_stopHandler == false || stoken->stop_requested() == false) {
			std::unique_lock<std::mutex> guard(_waitLock);
			_waitCond.wait_for(guard, std::chrono::milliseconds(100), [this] { return _stopHandler || !_waitQueue.empty(); });
			bool fail = false;
			/*
			bool fail = false;
			{
				std::unique_lock<std::mutex> guards(_waitQueueLock);
				try {
					pid = _waitQueue.ts_front();
					fail = false;
				} catch (std::exception&) {
					fail = true;
				}
			}
			if (!fail) {
				logmessage("Waiting for process");
				Processes::WaitProcess(pid, true);
			}*/
			{
				std::unique_lock<std::mutex> guards(_waitQueueLock);
				while (!_waitQueue.empty()) {
					internalQueue.push_back(_waitQueue.front());
					_waitQueue.pop_front();
				}
			}
			/*
			if (!fail) {
				logmessage("Waiting for process");
				//Processes::WaitProcess(pid, true);
			}*/
			{
				//std::unique_lock<std::mutex> guards(_waitQueueLock);
				auto itr = internalQueue.begin();
				while (itr != internalQueue.end())
				{
					if (Processes::WaitProcess(*itr, false) == true) {
						itr = internalQueue.erase(itr);
					} else
						itr++;
				}
			}
		}
	#endif
		loginfo("Ending Test Waiter");
	}

	void ExecutionHandler::InternalLoop(std::shared_ptr<stop_token> stoken)
	{
		// time_point used to record enter times and to calculate timeouts
		auto time = std::chrono::steady_clock::now();
		// time of last iteration
		auto lasttime = time;
		// difference between last and current period
		std::chrono::nanoseconds diff;
		// tmp diff between two fragments
		std::chrono::microseconds difffrag;
		// time giver for period
		auto steady = time;
		// time diff between last cycle and this one doesn't exist. -1 is the value for unknown #Don'tApplyTimeouts
		int64_t nano = -1; 
		// used for sleep time calculation
		std::chrono::nanoseconds sleep = std::chrono::nanoseconds(-1);
		// tmp test var

		// if handler has been stale account for timeout times
		if (_stale) {
			// time handler has been stale
			std::chrono::nanoseconds stalediff = std::chrono::steady_clock::now() - _lastExec;
			auto itr = _runningExecutions.begin();
			while (itr != _runningExecutions.end()) {
				// account for total timeout
				(*itr)->_timeouttime += stalediff;
				// account for fragment timeout
				(*itr)->_lasttime += stalediff;
				itr++;
			}
			_stale = false;
		}

		_handleExecutions.resize(_maxConcurrentExecutions);
		int32_t tohandle = 0;

		auto settings = _settings;

		LOG_1("Entering loop");
		int32_t newtests = 0;
		while (_stopHandler == false || _finishexecutions || stoken->stop_requested() == false) {
			StartProfiling;
			LOG_3("find new tests");
			_lastExec = std::chrono::steady_clock::now();
			_tstatus = ExecHandlerStatus::MainLoop;
			if (_freeze)
				_frozen = true;
			else {
				// when not in freeze anymore, but still frozen, we have to catch up on tests that should have been stopped
				if (_frozen)
				{
					_frozen = false;
					for (auto tst : _stoppingExecutions)
						StopExecution(tst);
					_stoppingExecutions.clear();
				}
			}

			IPCommManager::GetSingleton()->PerformWrites();

			lasttime = time;
			time = std::chrono::steady_clock::now();  // record the enter time
			diff = std::chrono::duration_cast<std::chrono::nanoseconds>(time - lasttime);
			LOG_3("time diff: {}ns", diff.count());
			// when applying timeouts we must take the timedifference between cycles into account
			// if we are simply slower in computation

			// exit condition wait until tests have finished
			if (_currentExecutions == 0 && _stopHandler == true && _finishexecutions == true)
			{
				loginfo("Finished all tests -> Exiting Handler");
				_tstatus = ExecHandlerStatus::Exitted;
				goto ExitHandler;
			}

			// get tests to handle this round
			{
				tohandle = 0;
				Spinlock guard(_runningExecutionsFlag);
				auto itr = _runningExecutions.begin();
				while (itr != _runningExecutions.end() && tohandle < _maxConcurrentExecutions) {
					auto ptr = *itr;
					if (ptr->_running == false) {
						itr = _runningExecutions.erase(itr);
						continue;
					} else {
						_handleExecutions[tohandle] = ptr;
						tohandle++;
					}
					itr++;
				}
			}

			// check if we are running tests, if not wait until we are given one to run
			// if we found some above it was started and this should be above 0
			if (!settings->Execution_DisableExecutionHandlerSleep() && _currentExecutions == 0 && tohandle == 0) {
				LOG_3("no tests active -> wait for new tests");
				std::unique_lock<std::mutex> guard(_lockqueue);
				_tstatus = ExecHandlerStatus::Waiting;
				_waitforjob.wait_for(guard, std::chrono::milliseconds(200), [this] { return !_runningExecutions.empty() || !_waitingExecutions.empty() || !_waitingExecutionsExec.empty() || _stopHandler; });
				if (_stopHandler && _finishexecutions == false) {
					PROF_3(TimeProfiling, "Round");
					break;
				} else {
					
					PROF_3(TimeProfiling, "Round");
					continue;
				}
			}
			LOG_3("Handling running executions: {}", _currentExecutions.load());

			for (int32_t i = 0; i < tohandle; i++) {
				if (stoken->stop_requested()) {
					return;
				}
				_tstatus = ExecHandlerStatus::HandlingTests;
				auto ptr = _handleExecutions[i];
				LOG_3("Handling execution {}", ptr->_identifier);
				if (ptr->PipeError())
				{
					ptr->KillProcess();
					ptr->_exitreason = Execution::ExitReason::Pipe;
					goto ExecutionFinished;
				}
				// read _output accumulated in the mean-time
				// if process has ended there still may be something left over to read anyway
				ptr->_output += ptr->ReceiveOutput();
				LOG_3("Read Output {}", ptr->_identifier);
				// check for running
				if (ptr->IsRunning() == false) {
					// test has finished. Get exit code and check end conditions
					ptr->_exitreason = Execution::ExitReason::Natural;
					goto ExecutionFinished;
				}
				// check for memory consumption
				if (settings->Execution_MaxUsedMemory() != 0) {
					// memory limitation enabled

					if (ptr->GetMemoryConsumption() > settings->Execution_MaxUsedMemory()) {
						_tstatus = ExecHandlerStatus::KillingProcessMemory;
						ptr->KillProcess();
						// process killed, now set flags for oracle
						ptr->_exitreason = Execution::ExitReason::Memory;
						goto ExecutionFinished;
					}
				}
				// check for fragment completion
				if (_enableFragments && ptr->CheckInput()) {
					_tstatus = ExecHandlerStatus::WriteFragment;
					// fragment has been completed
					bool error = false; 
					// iff writenext and error flag are false the last fragment has been completed
					// otherwise it just couldn't be written
					if (ptr->SendNext(error) == false && error == false && settings->Execution_UseFragmentTimeout() && std::chrono::duration_cast<std::chrono::microseconds>(time - ptr->_lasttime) > settings->Execution_FragmentTimeout()) {
						ptr->_exitreason = Execution::ExitReason::Natural | Execution::ExitReason::LastInput;
						goto ExecutionFinished;
					}
				}
				if (stoken->stop_requested()) {
					return;
				}
				LOG_3("Checked Input {}", ptr->_identifier);
				// compute timeouts
				if (_enableFragments && settings->Execution_UseFragmentTimeout()) {
					difffrag = std::chrono::duration_cast<std::chrono::microseconds>(time - ptr->_lasttime);
					if (difffrag > settings->Execution_FragmentTimeout()) {
						_tstatus = ExecHandlerStatus::KillingProcessTimeout;
						ptr->KillProcess();
						ptr->_exitreason = Execution::ExitReason::FragmentTimeout;
						goto ExecutionFinished;
					}
				}
				if (settings->Execution_UseTimeout()) {
					difffrag = std::chrono::duration_cast<std::chrono::microseconds>(time - ptr->_starttime);
					if (difffrag > settings->Execution_Timeout()) {
						_tstatus = ExecHandlerStatus::KillingProcessTimeout;
						ptr->KillProcess();
						ptr->_exitreason = Execution::ExitReason::Timeout;
						goto ExecutionFinished;
					}
				}
				goto ExecutionRunning;
	ExecutionFinished:
				if (stoken->stop_requested())
					return;
				{
					_tstatus = ExecHandlerStatus::StoppingTest;
					ptr->_running = false;
					LOG_3("Test {} has ended", ptr->_identifier);
					// if not frozen, or if it is frozen but we are waiting for test completion, stop test
					if (!_frozen || _frozen && _freeze_waitforexecutioncompletion)
						StopExecution(ptr);
					// otherwise save test to stop it later
					else {
						std::unique_lock<std::mutex> guard(_freezelock);
						_stoppingExecutions.push_back(ptr);
					}
					continue;
				}
	ExecutionRunning:;
			}

			// calculate the difference between the cycle period and what we used doing the cycle
			sleep = _waittime - std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - steady);
			// if we wasted large amounts of time, we would have a "catch up" effect with just this calculation
			// we update steady to last period skipped, so that we go forward
			if (sleep.count() >> (sizeof(sleep.count()) * CHAR_BIT - 1)) [[likely]] {
				// positive number: just advance period
				steady += _waittime;
			} else {
				// negative number: our value is the time we are hanging behind. Computer last actual period time
				steady += std::chrono::nanoseconds((abs(sleep.count()) / _waittimeL) * _waittimeL);
			}
			// go to sleep until the next period.
			LOG_3("sleeping for {} ns", sleep.count());
			PROF_2(TimeProfiling, "Round");
			if (sleep > 0ns && sleep < _waittime) {
				_tstatus = ExecHandlerStatus::Sleeping;
				std::this_thread::sleep_for(sleep);
			}
		}

		// we will only get here once we terminate the handler
	//KillRunningTests:

		// kill all running tests
		for (auto ptr : _runningExecutions) {
				ptr->KillProcess();
		}
		_runningExecutions.clear();
	
	ExitHandler:
		// mark thread as inactive
		{
			loginfo("Exiting thread");
			std::unique_lock<std::mutex> guard(_toplevelsync);
			if (!_active) {
				logcritical("ExecutionHandler is marked as finished, before actually finishing");
				return;
			} else {
				_active = false;
				_waitforhandler.notify_all();
				_startingLockCond.notify_all();
				loginfo("Finished Execution Handler");
			}
		}
	}

	void ExecutionHandler::Freeze(bool waitforexecutioncompletion)
	{
		loginfo("Freezing execution...");
		_freeze_waitforexecutioncompletion = waitforexecutioncompletion;
		//if (_sessiondata->GetGenerationEnding())
		//	_freeze_waitfortestcompletion = true;
		_freeze = true;
		while ((_frozen == false || _freeze_waitforexecutioncompletion == true && WaitingTasks() > 0) && _active == true)
			;
		loginfo("Frozen execution.");
	}

	bool ExecutionHandler::IsFrozen()
	{
		return _freeze;
	}

	void ExecutionHandler::Thaw()
	{
		loginfo("Thawing execution...");
		_freeze = false;
		_freezecond.notify_all();
		loginfo("Resumed execution.");
	}

	int32_t ExecutionHandler::GetWaitingExecutions()
	{
		return (int32_t)_waitingExecutions.size();
	}

	int32_t ExecutionHandler::GetInitializedExecutions()
	{
		return (int32_t)_waitingExecutionsExec.size();
	}

	int32_t ExecutionHandler::GetRunningExecutions()
	{
		return (int32_t)_runningExecutions.size();
	}

	int32_t ExecutionHandler::GetStoppingExecutions()
	{
		return (int32_t)_stoppingExecutions.size();
	}

	void ExecutionHandler::ClearExecutions()
	{
		// get top level lock so we cannot get into conflict with top level functions when erasing the tests
		std::unique_lock<std::mutex> guardtop(_toplevelsync);
		// get lock on queue so we do not conflict with AddTests
		std::unique_lock<std::mutex> guardqueue(_lockqueue);

		std::unique_lock<std::mutex> guardstart(_startingLock);
		_waitingExecutions.clear();
		while (!_waitingExecutionsExec.empty()) {
			Ref<Execution> exec = _waitingExecutionsExec.front();
			_waitingExecutionsExec.pop_front();
			exec->InValidatePreExec();
		}
		{
			Spinlock guard(_runningExecutionsFlag);
			auto itr = _runningExecutions.begin();
			while (itr != _runningExecutions.end()) {
				if ( *itr && (*itr)->IsRunning()) {
					(*itr)->KillProcess();
					StopExecution(*itr);
				}
				if (!_runningExecutions.empty())
					_runningExecutions.pop_front();
				itr = _runningExecutions.begin();
			}
		}
		while (!_startingExecutions.empty()) {
			Ref<Execution> exec = _startingExecutions.front();
			_startingExecutions.pop();
			exec->InValidatePreExec();

		}
		_currentExecutions = 0;
	}

	size_t ExecutionHandler::GetDataSize()
	{
		size_t size = ISerializable::GetDataSize() + 4  // version
		              + 1                               // enableFragments
		              + 8                               // waittimeL
		              + 1                               // cleared
		              + 8                               // nextid
		              + 1                               // active
		              + 4;                              // maxConcurrentExecutions

		size += 8 /*len of ids*/ + _stoppingExecutions.size() * 8       //
		        + 8 /*len of ids*/ + _runningExecutions.size() * 8      //
		        + 8 /*len of ids*/ + _waitingExecutions.size() * 8      //
		        + 8 /*len of ids*/ + _waitingExecutionsExec.size() * 8  //
			;
		return size;
	}

	bool ExecutionHandler::WriteData(Buffer::ArrayBuffer& buffer)
	{
		SAVE_WRITE_EXPR(ISerializable::WriteData(buffer));

		SAVE_WRITE(buffer, uint32_t, version);
		SAVE_WRITE(buffer, bool, _enableFragments);
		SAVE_WRITE(buffer, int64_t, _waittimeL);
		SAVE_WRITE(buffer, bool, _cleared);
		SAVE_WRITE(buffer, uint64_t, _nextid);
		SAVE_WRITE(buffer, bool, _active);
		SAVE_WRITE(buffer, int32_t, _maxConcurrentExecutions);
		SAVE_WRITE(buffer, size_t, _waitingExecutions.size());
		for (auto exec : _waitingExecutions) {
			if (exec->HasFlag(ISerializable::SerializableFlags::Deleted) == false) {
				SAVE_WRITE(buffer, FormID, exec->GetFormID());
			} else
				SAVE_WRITE(buffer, FormID, 0);
		}
		SAVE_WRITE(buffer, size_t, _waitingExecutionsExec.size());
		for (auto exec : _waitingExecutionsExec) {
			if (exec->HasFlag(ISerializable::SerializableFlags::Deleted) == false) {
				SAVE_WRITE(buffer, FormID, exec->GetFormID());
			} else
				SAVE_WRITE(buffer, FormID, 0);
		}
		SAVE_WRITE(buffer, size_t, _stoppingExecutions.size());
		for (auto exec : _stoppingExecutions) {
			if (exec->HasFlag(ISerializable::SerializableFlags::Deleted) == false) {
				SAVE_WRITE(buffer, FormID, exec->GetFormID());
			} else
				SAVE_WRITE(buffer, FormID, 0);
		}
		SAVE_WRITE(buffer, size_t, _runningExecutions.size());
		for (auto exec : _runningExecutions) {
			if (exec->HasFlag(ISerializable::SerializableFlags::Deleted) == false) {
				SAVE_WRITE(buffer, FormID, exec->GetFormID());
			} else
				SAVE_WRITE(buffer, FormID, 0);
		}

		return true;
	}

	bool ExecutionHandler::ReadData(Buffer::ArrayBuffer& buffer, LoadResolver* resolver)
	{
		SetChanged();
		ClearExecutions();
		if (_loadData)
			delete _loadData;
		_loadData = new LoadData();

		ISerializable::ReadData(buffer, resolver);

		int32_t vers = buffer.Read<uint32_t>();
		switch (vers) {
		case 0x1:
			{
				_enableFragments = buffer.Read<bool>();
				_waittimeL = buffer.Read<int64_t>();
				_waittime = std::chrono::nanoseconds(_waittimeL);
				_cleared = buffer.Read<bool>();
				_nextid = buffer.Read<uint64_t>();
				_active = buffer.Read<bool>();
				_maxConcurrentExecutions = buffer.Read<int32_t>();
				// waiting tests
				size_t len = buffer.Read<size_t>();
				for (int32_t i = 0; i < (int32_t)len; i++)
					_loadData->ids.push_back(buffer.Read<FormID>());
				// waiting tests exec
				len = buffer.Read<size_t>();
				for (int32_t i = 0; i < (int32_t)len; i++)
					_loadData->ids.push_back(buffer.Read<FormID>());
				// stopping tests
				len = buffer.Read<size_t>();
				for (int32_t i = 0; i < (int32_t)len; i++)
					_loadData->ids.push_back(buffer.Read<FormID>());
				// running tests
				len = buffer.Read<size_t>();
				for (int32_t i = 0; i < (int32_t)len; i++)
					_loadData->ids.push_back(buffer.Read<FormID>());
				return true;
			}
			break;
		default:
			return false;
		}
	}

	size_t ExecutionHandler::Hash()
	{
		// similar to the task controller, the assumption is that the executionhandler can never really be in the same state 
		// well except if the session was loaded, NOT startd, and directly saved. which is probably an edge case that is not
		// worth wasting performance for hashing on
		return Utility::RandomInt(0, INT32_MAX);
	}

	void ExecutionHandler::InitializeEarly(LoadResolver* resolver)
	{
		_data = resolver->GetData();
	}

	void ExecutionHandler::InitializeLate(LoadResolver* resolver)
	{
		if (_loadData) {
			resolver->SetCurrent("ExecutionHandler Late");
			bool stateerror = false;
			_settings = resolver->GetSettings();
			_threadpool = resolver->GetTaskController();
			for (int32_t i = 0; i < (int32_t)_loadData->ids.size(); i++) {
				if (!_settings->ResetTasks()) {
					if (_loadData->ids[i] != 0) {
						auto exec = resolver->ResolveFormID<Execution>(_loadData->ids[i]);
						if (!exec)
							continue;
						if (exec-> HasFlag(ISerializable::SerializableFlags::DoNotFree) == false)
							exec->SetFlag(ISerializable::SerializableFlags::DoNotFree);
						exec->Init(exec->_callback, exec->_identifier);
						_waitingExecutions.push_back(exec);
					} else
						logcritical("ExecutionHandler::Load cannot resolve test");
				}
			}
			// make the first batch of tests ready for execution
			InitExecutions();
			if (_active) {
				_active = false;
			}

			delete _loadData;
			_loadData = nullptr;
		}
	}


	void ExecutionHandler::Delete()
	{
		StopHandler();
		Clear();
		_data.reset();
	}

	void ExecutionHandler::ClearChanged()
	{
		ISerializable::ClearChanged();
		SetChanged();
	}

	void ExecutionHandler::SetPeriod(std::chrono::nanoseconds period)
	{
		_waittime = period;
		_waittimeL = period.count();
	}

	ExecHandlerStatus ExecutionHandler::GetThreadStatus()
	{
		return _tstatus;
	}

	
	void ExecInitExecutionsCallback::Run()
	{
		_exechandler->InitExecutions();
	}

	std::shared_ptr<IFunction> ExecInitExecutionsCallback::DeepCopy()
	{
		auto ptr = std::make_shared<ExecInitExecutionsCallback>();
		ptr->_exechandler = _exechandler;
		return dynamic_pointer_cast<IFunction>(ptr);
	}

	bool ExecInitExecutionsCallback::ReadData(Buffer::ArrayBuffer& buffer, LoadResolver* resolver)
	{
		uint32_t vers = buffer.Read<uint32_t>();
		switch (vers) {
		case 0x1:
			{
				FormID formid = buffer.Read<FormID>();
				// get id of saved controller and resolve link
				if (resolver->ResetTasks() == false) {
					resolver->AddTask([this, resolver, formid]() {
						this->_exechandler = resolver->ResolveFormID<ExecutionHandler>(formid);
					});
				}
			}
			return true;
		default:
			return false;
		}
		return true;
	}

	bool ExecInitExecutionsCallback::WriteData(Buffer::ArrayBuffer& buffer)
	{
		SAVE_WRITE_EXPR(IFunction::WriteData(buffer));
		SAVE_WRITE(buffer, uint32_t, version);
		SAVE_WRITE(buffer, FormID, _exechandler->GetFormID());
		return true;
	}

	unsigned char* ExecInitExecutionsCallback::GetData(size_t& size)
	{
		unsigned char* buffer = new unsigned char[GetLength()];
		size_t offset = 0;
		Buffer::Write(GetType(), buffer, offset);
		size = GetLength();
		return buffer;
	}

	size_t ExecInitExecutionsCallback::GetLength()
	{
		return IFunction::GetLength()  // base length
			    + 4                        // version
			    + 8                        // exec handler formid
			;
	}

	void ExecInitExecutionsCallback::Dispose()
	{
		_exechandler.reset();
	}

	ExecInitExecutionsCallbackFunctionFactory* ExecInitExecutionsCallbackFunctionFactory::GetSingleton()
	{
		static ExecInitExecutionsCallbackFunctionFactory factory;
		return std::addressof(factory);
	}
	std::shared_ptr<IFunction> ExecInitExecutionsCallbackFunctionFactory::CreateFunction(IData* data)
	{
		auto function = std::make_shared<ExecInitExecutionsCallback>();
		function->_exechandler = data->GetExecutionHandler();
		return dynamic_pointer_cast<IFunction>(function);
	}

	void WriteExecutionInputCallback::Run()
	{
		if (_exec && data != nullptr) {
			size_t offset = 0;
			size_t written = 1;
			while (written != 0 && length > 0) {
				written = _exec->Send(data, offset, length);
				// update write information
				offset += written;
				length -= written;
				if (written == -1) {
					break;
				} else if (length <= 0) {
					break;
				}
			}
			if (data != nullptr) {
				delete[] data;
				data = nullptr;
			}
		} else if (data != nullptr) {
			delete[] data;
			data = nullptr;
		}
	}

	std::shared_ptr<IFunction> WriteExecutionInputCallback::DeepCopy()
	{
		// not copyable
		auto ptr = std::make_shared<WriteExecutionInputCallback>();
		return dynamic_pointer_cast<IFunction>(ptr);
	}

	bool WriteExecutionInputCallback::ReadData(Buffer::ArrayBuffer& buffer, LoadResolver*)
	{
		_exec = {};
		return true;
	}

	bool WriteExecutionInputCallback::WriteData(Buffer::ArrayBuffer& buffer)
	{
		SAVE_WRITE_EXPR(IFunction::WriteData(buffer));
		return true;
	}

	unsigned char* WriteExecutionInputCallback::GetData(size_t& size)
	{
		unsigned char* buffer = new unsigned char[GetLength()];
		size_t offset = 0;
		Buffer::Write(GetType(), buffer, offset);
		size = GetLength();
		return buffer;
	}

	size_t WriteExecutionInputCallback::GetLength()
	{
		return IFunction::GetLength();
	}

	void WriteExecutionInputCallback::Dispose()
	{
		_exec.reset();
		if (data != nullptr)
			delete[] data;
		data = nullptr;
	}

	WriteExecutionInputCallbackFunctionFactory* WriteExecutionInputCallbackFunctionFactory::GetSingleton()
	{
		static WriteExecutionInputCallbackFunctionFactory factory;
		return std::addressof(factory);
	}

	std::shared_ptr<IFunction> WriteExecutionInputCallbackFunctionFactory::CreateFunction(IData* data)
	{
		return dynamic_pointer_cast<IFunction>(std::make_shared<WriteExecutionInputCallback>());
	}

	ISerializable* ExecutionHandlerFactory::CreateForm(IData* data)
	{
		return new ExecutionHandler;
	}
	ExecutionHandlerFactory* ExecutionHandlerFactory::GetSingleton()
	{
		static ExecutionHandlerFactory factory;
		return std::addressof(factory);
	}
}
