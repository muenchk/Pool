/*
*  Copyright @Kai Münch, University of Potsdam
* Derived from Test.h from TimeFuzz
*/

#pragma once

#include "CommonLib/Function.h"
#include "CommonLib/Executable.h"
#include "CommonLib/Input.h"
#include "CommonLib/CommandLineArgs.h"

namespace CommonLib
{
	class Execution;
}

namespace Hashing
{
	size_t hash(CommonLib::Execution* node);
}

namespace CommonLib
{
	class IInput;

	class ExecInput
	{
	};

	class Execution : public ISerializable
	{
	private:
		void Init();

		const uint32_t version = 0x1;

	public:
		struct ExitReason
		{
			enum ExitReasons
			{
				/// <summary>
				/// Process hasn't exited
				/// </summary>
				Running = 0,
				/// <summary>
				/// Process has exited naturally after finishing computation
				/// </summary>
				Natural = 1 << 0,
				/// <summary>
				/// Last input was written and worked and there wasn't a result
				/// </summary>
				LastInput = 1 << 1,
				/// <summary>
				/// Process has been terminated, for some reason
				/// </summary>
				Terminated = 1 << 2,
				/// <summary>
				/// Process has been terminated due to exceeding a timeout
				/// </summary>
				Timeout = 1 << 3,
				/// <summary>
				/// Process has been terminated due to exceeding timeout fragment
				/// </summary>
				FragmentTimeout = 1 << 4,
				/// <summary>
				/// Process has been terminated due to using up too much memory
				/// </summary>
				Memory = 1 << 5,
				/// <summary>
				/// Process has been terminated due to a pipe error
				/// </summary>
				Pipe = 1 << 6,
				/// <summary>
				/// An error occured when starting the test -> discard result
				/// </summary>
				InitError = 1 << 10,
				/// <summary>
				/// Not really an exit reason as this is decided by the oracle
				/// </summary>
				Repeat = 1 << 11,
			};
		};

		enum class Elevation
		{
			Unprivileged = 1,
			Privileged = 2,
		};

		Execution(std::shared_ptr<IFunction> a_callback, uint64_t id);
		Execution() {}
		virtual ~Execution();

		void Init(std::shared_ptr<IFunction> a_callback, uint64_t id);

		/// <summary>
		/// Prepares the instance for execution
		/// </summary>
		void PrepareForExecution() { Init(); }

		/// <summary>
		/// whether the execution is currently running
		/// </summary>
		bool _running = false;
		/// <summary>
		/// the time of the tests start
		/// </summary>
		std::chrono::steady_clock::time_point _starttime;
		/// <summary>
		/// the time of the tests end
		/// </summary>
		std::chrono::steady_clock::time_point _endtime;

		/// <summary>
		/// _runtime variable that defines when an input is considered timeouted
		/// </summary>
		std::chrono::steady_clock::time_point _timeouttime;

		/// <summary>
		/// time the last fragment was written to the application
		/// </summary>
		std::chrono::steady_clock::time_point _lasttime;

		/// <summary>
		/// reaction time for each fragment [on whole test this contains only one element]
		/// </summary>
		std::list<uint64_t> _reactiontime;
		/// <summary>
		/// called after the test has been finished
		/// </summary>
		std::shared_ptr<IFunction> _callback;
		
		/// <summary>
		/// command line args for the test
		/// </summary>
		CommandLineArgs _cmdArgs = CommandLineArgs("","");
		/// <summary>
		/// stdin arguments for scripts
		/// </summary>
		std::string _scriptArgs;

		Ref<IInput> _input;

		Ref<Executable> _executable;

		/// <summary>
		/// output of the PUT
		/// </summary>
		std::string _output;
		/// <summary>
		/// whether to store the put output
		/// </summary>
		bool _storeoutput;

		/// <summary>
		/// unique exec identifier
		/// </summary>
		uint64_t _identifier;

		/// <summary>
		/// reason the process has exited
		/// </summary>
		uint64_t _exitreason = ExitReason::Running;

		int32_t _exitcode = -1;

		Elevation _processElevation = Elevation::Privileged;

		// process stuff
#if defined(unix) || defined(__unix__) || defined(__unix)
		pid_t processid;
		int32_t red_input[2];
		int32_t red_output[2];
		int32_t exitcode = -1;
#elif defined(_WIN32) || defined(_WIN64) || defined(__CYGWIN__)
		STARTUPINFOW si;
		PROCESS_INFORMATION pi;
		HANDLE red_input[2];
		HANDLE red_output[2];
#endif

		/// <summary>
		/// this is a flag indicating that this test was already run and no oracle is necessary
		/// </summary>
		bool _skipOracle = false;

		/// <summary>
		/// whether there was an error in the pipe
		/// </summary>
		bool _pipeError = false;

		/// <summary>
		/// Returns whether the test is still running
		/// </summary>
		/// <returns></returns>
		bool IsRunning();

		/// <summary>
		/// Writes input to the stdint of the PUT
		/// </summary>
		/// <param name=""></param>
		bool SendInput(std::string, bool waitwrite);
		/// <summary>
		/// Writes data to the stdint of the PUT
		/// </summary>
		/// <param name="data">the data to write</param>
		/// <param name="offset">the offset to start at</param>
		/// <param name="length">the number of bytes to write</param>
		/// <returns></returns>
		long Send(const char* data, size_t offset, size_t length);
		/// <summary>
		/// Writes next input to PUT
		/// </summary>
		bool SendNext(bool& error);
		/// <summary>
		/// Writes all input to PUT
		/// </summary>
		/// <returns></returns>
		bool SendAll();
		/// <summary>
		/// Checks whether the PUT has reacted to the last input, by reading from and rewriting to pipe.
		/// </summary>
		/// <returns>returns whether input has been handled</returns>
		bool CheckInput();

		/// <summary>
		/// reads the output of the PUT
		/// </summary>
		/// <returns></returns>
		std::string ReceiveOutput();

		/// <summary>
		/// returns the memory used by the process
		/// </summary>
		/// <returns></returns>
		int64_t GetMemoryConsumption();
		/// <summary>
		/// terminates the process
		/// </summary>
		/// <returns></returns>
		bool KillProcess();

		bool WaitAndKillProcess();

		/// <summary>
		/// returns the exitcode
		/// </summary>
		int32_t GetExitCode();

		/// <summary>
		/// invalidates the test [functions cannot be called anymore]
		/// </summary>
		void InValidate();
		/// <summary>
		/// invalidates the test [functions cannot be called anymore]
		/// </summary>
		void InValidatePreExec();

		/// <summary>
		/// returns whether the test is valid and still needs to be run
		/// </summary>
		/// <returns></returns>
		bool IsValid() { return _valid; }

		/// <summary>
		/// returns wether the test is valid and the pipes are initialized
		/// </summary>
		/// <returns></returns>
		bool IsInitialized() { return _valid && _pipeinit; }

		bool PipeError() { return _pipeError; }

		void DeepCopy(Ref<Execution> other);

	private:
		struct LoadData
		{
			FormID inputID = 0;
			FormID executableID = 0;
		};
		LoadData* _loadData;

		inline static bool _registeredFactories = false;
		bool _valid = true;
		bool _pipeinit = false;
		bool _avail = false;
		std::atomic_flag _availFlag = ATOMIC_FLAG_INIT;

		friend size_t Hashing::hash(Execution* node);

	public:
		static const uint32_t kFormType = FormType::Execution;

		size_t GetDataSize();
		virtual bool WriteData(Buffer::ArrayBuffer& buffer) override;
		virtual bool ReadData(Buffer::ArrayBuffer&, LoadResolver* resolver) override;
		/// <summary>
		/// Early initialiazation pass [is executed once all forms have been loaded
		/// </summary>
		/// <param name="resolver"></param>
		virtual void InitializeEarly(LoadResolver* resolver);
		/// <summary>
		/// late initialization pass [is executed once all Initialize Early has been called for all forms]
		/// </summary>
		/// <param name="resolver"></param>
		virtual void InitializeLate(LoadResolver* resolver);
		virtual uint32_t GetType()
		{
			return FormType::Execution;
		}
		void Delete() override;
		void Clear() override;
		virtual size_t Hash();
		virtual void CopyTo(ISerializable* other) override;

		static void RegisterFactories();

		virtual void FreeMemory() override;
		/// <summary>
		/// returns whether the memmory of this form has been freed
		/// </summary>
		/// <returns></returns>
		virtual bool Freed() override;
		virtual size_t MemorySize() override;

		virtual bool HasChanged() override;
	};

	class ExecutionFactory : public ISerializableFactory
	{
	public:
		// Inherited via ISerializableFactory
		ISerializable* CreateForm(IData* data) override;

		static ExecutionFactory* GetSingleton();
	};
}

