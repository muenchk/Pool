#pragma once

namespace CommonLib
{
	struct TaskControllerSettings
	{
		int32_t numLightThreads = 0;
		int32_t numMediumThreads = 0;
		int32_t numHeavyThreads = 0;
		int32_t numAllThreads = 0;
	};

	struct ExecutionHandlerSettings
	{
		int32_t maxConcurrentExecutions = 5;
		bool enableFragments = false;

		bool disableExecutionHandlerSleep = false;

		int32_t maxUsedMemoryPerExecution = 200 * 1024 * 1024;
		bool useFragmentTimeout = false;
		std::chrono::microseconds fragmentTimeout = std::chrono::microseconds(0);
		std::chrono::microseconds timeout = std::chrono::microseconds(0);

	};

	struct GlobalSettings
	{
		bool _resetTasks = false;
	};

	class Settings
	{
	private:

	protected:
		GlobalSettings global;
		TaskControllerSettings task;
		ExecutionHandlerSettings exec;

	public:
		bool ResetTasks() { return global._resetTasks; }

		bool Execution_DisableExecutionHandlerSleep() { return exec.disableExecutionHandlerSleep; }

		uint32_t Execution_MaxUsedMemory() { return exec.maxUsedMemoryPerExecution; }
		bool Execution_UseFragmentTimeout() { return exec.useFragmentTimeout; }
		std::chrono::microseconds Execution_FragmentTimeout() { return exec.fragmentTimeout; }
		bool Execution_UseTimeout() { return exec.timeout != std::chrono::microseconds(0); }
		std::chrono::microseconds Execution_Timeout() { return exec.timeout; }
	};
}
