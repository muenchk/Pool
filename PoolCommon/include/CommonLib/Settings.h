#pragma once

#include <filesystem>
#include <nlohmann/json.hpp>

#include <chrono>

using json = nlohmann::json;

namespace CommonLib
{
	struct TaskControllerSettings
	{
		int32_t numLightThreads = 0;
		int32_t numMediumThreads = 0;
		int32_t numHeavyThreads = 0;
		int32_t numAllThreads = 1;
	};

	struct ExecutionHandlerSettings
	{
		int32_t maxConcurrentExecutions = 5;
		bool enableFragments = false;

		bool disableExecutionHandlerSleep = false;

		int64_t maxUsedMemoryPerExecution = 200 * 1024 * 1024;
		bool useFragmentTimeout = false;
		std::chrono::microseconds fragmentTimeout = std::chrono::microseconds(0);
		std::chrono::microseconds timeout = std::chrono::microseconds(0);

	};

	struct GlobalSettings
	{
		bool _resetTasks = false;
	};

	enum class CompressionAlgorithm
	{
		None,
		LZMA,
	};

	struct DataSettings
	{
		/// <summary>
		/// path where save files are stored
		/// </summary>
		std::filesystem::path _savePath = std::filesystem::path(".") / "saves";
		/// <summary>
		/// paths where backups are stored periodically
		/// </summary>
		std::filesystem::path _backupPath = std::filesystem::path(".") / "backups";
		/// <summary>
		/// file extension to be used for save files
		/// </summary>
		std::filesystem::path _saveExtension = ".save";
		/// <summary>
		/// base name of the save files
		/// </summary>
		std::filesystem::path _saveFileName = "save";
		/// <summary>
		/// save number to load.
		/// -1 <> load most recent
		/// </summary>
		int32_t _saveToLoad = -1;
		/// <summary>
		/// how often new save files are created
		/// </summary>
		std::chrono::seconds _saveFrequency = std::chrono::seconds(3600);
		/// <summary>
		/// how often full backups are created
		/// </summary>
		std::chrono::seconds _backupFrequency = std::chrono::seconds(3600 * 24);
		/// <summary>
		/// number of the newest backups that are kept, older ones are deleted. 0 keeps all.
		/// </summary>
		int32_t _backupsToKeep = 7;

		bool _incrementalSaveFiles = true;
		int32_t _createFullSaveEvery = 100;

		CompressionAlgorithm _compressionAlgorithm = CompressionAlgorithm::None;
		int32_t _compressionLevel = 0;
	};

	class ISettings
	{
	private:

	protected:
		GlobalSettings global;
		TaskControllerSettings task;
		ExecutionHandlerSettings exec;
		DataSettings data;

	public:
		bool ResetTasks() { return global._resetTasks; }

		int32_t Execution_MaxConcurrentExecutions() { return exec.maxConcurrentExecutions; }
		bool Execution_DisableExecutionHandlerSleep() { return exec.disableExecutionHandlerSleep; }

		uint32_t Execution_MaxUsedMemory() { return exec.maxUsedMemoryPerExecution; }
		bool Execution_UseFragmentTimeout() { return exec.useFragmentTimeout; }
		std::chrono::microseconds Execution_FragmentTimeout() { return exec.fragmentTimeout; }
		bool Execution_UseTimeout() { return exec.timeout != std::chrono::microseconds(0); }
		std::chrono::microseconds Execution_Timeout() { return exec.timeout; }

		DataSettings& GetDataSettings() { return data; }
		TaskControllerSettings& GetTaskControllerSettings() { return task; }

		void LoadSettings(json& j);
		void SaveSettings(json& j);
	};
}
