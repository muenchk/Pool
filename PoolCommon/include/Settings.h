#pragma once

namespace CommonLib
{
	class Settings
	{
	private:
		bool _resetTasks = false;


		bool _execution_disableExecHandlerSleep = false;
		int32_t _execution_maxUsedMemory = 200*1024*1024;
		bool _execution_useFragmentTimeout = false;
		std::chrono::microseconds _execution_fragmentTimeout;
		std::chrono::microseconds _execution_timeout;
	public:
		bool ResetTasks() { return _resetTasks; }

		bool Execution_DisableExecutionHandlerSleep() { return _execution_disableExecHandlerSleep; }

		uint32_t Execution_MaxUsedMemory() { return _execution_maxUsedMemory; }
		bool Execution_UseFragmentTimeout() { return _execution_useFragmentTimeout; }
		std::chrono::microseconds Execution_FragmentTimeout() { return _execution_fragmentTimeout; }
		bool Execution_UseTimeout() { return _execution_timeout != std::chrono::microseconds(0); }
		std::chrono::microseconds Execution_Timeout() { return _execution_timeout; }
	};
}
