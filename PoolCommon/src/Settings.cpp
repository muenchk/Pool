#include "CommonLib/Settings.h"
#include "CommonLib/Json.h"

#define TaskControllerSection "TaskController"
#define ExecutionHandlerSection "ExecutionHandler"
#define GlobalSection "Global"
#define DataSection "Data"

namespace CommonLib
{

	void ISettings::LoadSettings(json& j)
	{
		// Task Controller
		task.numLightThreads = Json::GetInt("numLightThreads", j[TaskControllerSection], task.numLightThreads);
		task.numMediumThreads = Json::GetInt("numMediumThreads", j[TaskControllerSection], task.numMediumThreads);
		task.numHeavyThreads = Json::GetInt("numHeavyThreads", j[TaskControllerSection], task.numHeavyThreads);
		task.numAllThreads = Json::GetInt("numAllThreads", j[TaskControllerSection], task.numAllThreads);

		// execution handler
		exec.maxConcurrentExecutions = Json::GetInt("maxConcurrentExecutions", j[ExecutionHandlerSection], exec.maxConcurrentExecutions);
		exec.enableFragments = Json::GetBool("enableFragments", j[ExecutionHandlerSection], exec.enableFragments);
		exec.disableExecutionHandlerSleep = Json::GetBool("disableExecutionHandlerSleep", j[ExecutionHandlerSection], exec.disableExecutionHandlerSleep);
		exec.maxUsedMemoryPerExecution = Json::GetLong("maxUsedMemoryPerExecution", j[ExecutionHandlerSection], exec.maxUsedMemoryPerExecution);
		exec.useFragmentTimeout = Json::GetBool("useFragmentTimeout", j[ExecutionHandlerSection], exec.useFragmentTimeout);
		exec.fragmentTimeout = Json::GetMicroSeconds("fragmentTimeout", j[ExecutionHandlerSection], exec.fragmentTimeout);
		exec.timeout = Json::GetMicroSeconds("timeout", j[ExecutionHandlerSection], exec.timeout);

		// global
		global._resetTasks = Json::GetBool("_resetTasks", j[GlobalSection], global._resetTasks);

		// data
		data._savePath = Json::GetStdStr("_savePath", j[DataSection], data._savePath.string());
		data._backupPath = Json::GetStdStr("_backupPath", j[DataSection], data._backupPath.string());
		data._saveExtension = Json::GetStdStr("_saveExtension", j[DataSection], data._saveExtension.string());
		data._saveFileName = Json::GetStdStr("_saveFileName", j[DataSection], data._saveFileName.string());
		data._saveToLoad = Json::GetInt("_saveToLoad", j[DataSection], data._saveToLoad);
		data._saveFrequency = Json::GetSeconds("_saveFrequency", j[DataSection], data._saveFrequency);
		data._backupFrequency = Json::GetSeconds("_backupFrequency", j[DataSection], data._backupFrequency);
		data._backupsToKeep = Json::GetInt("_backupsToKeep", j[DataSection], data._backupsToKeep);

		data._incrementalSaveFiles = Json::GetBool("_incrementalSaveFiles", j[DataSection], data._incrementalSaveFiles);
		data._createFullSaveEvery = Json::GetInt("_createFullSaveEvery", j[DataSection], data._createFullSaveEvery);

		data._compressionAlgorithm = (CompressionAlgorithm)Json::GetUInt("_compressionAlgorithm", j[DataSection], (uint32_t)data._compressionAlgorithm);
		data._compressionLevel = Json::GetInt("_compressionLevel", j[DataSection], data._compressionLevel);
	}
	void ISettings::SaveSettings(json& j)
	{
		// Task Controller
		j[TaskControllerSection]["numLightThreads"] = task.numLightThreads;
		j[TaskControllerSection]["numMediumThreads"] = task.numMediumThreads;
		j[TaskControllerSection]["numHeavyThreads"] = task.numHeavyThreads;
		j[TaskControllerSection]["numAllThreads"] = task.numAllThreads;

		// execution handler
		j[ExecutionHandlerSection]["maxConcurrentExecutions"] = exec.maxConcurrentExecutions;
		j[ExecutionHandlerSection]["enableFragments"] = exec.enableFragments;
		j[ExecutionHandlerSection]["disableExecutionHandlerSleep"] = exec.disableExecutionHandlerSleep;
		j[ExecutionHandlerSection]["maxUsedMemoryPerExecution"] = exec.maxUsedMemoryPerExecution;
		j[ExecutionHandlerSection]["useFragmentTimeout"] = exec.useFragmentTimeout;
		j[ExecutionHandlerSection]["fragmentTimeout"] = exec.fragmentTimeout.count();
		j[ExecutionHandlerSection]["timeout"] = exec.timeout.count();

		// global
		j[GlobalSection]["_resetTasks"] = global._resetTasks;

		// data
		j[DataSection]["_savePath"] = data._savePath.string();
		j[DataSection]["_backupPath"] = data._backupPath.string();
		j[DataSection]["_saveExtension"] = data._saveExtension.string();
		j[DataSection]["_saveFileName"] = data._saveFileName.string();
		j[DataSection]["_saveToLoad"] = data._saveToLoad;
		j[DataSection]["_saveFrequency"] = data._saveFrequency.count();
		j[DataSection]["_backupFrequency"] = data._backupFrequency.count();
		j[DataSection]["_backupsToKeep"] = data._backupsToKeep;
		j[DataSection]["_incrementalSaveFiles"] = data._incrementalSaveFiles;
		j[DataSection]["_createFullSaveEvery"] = data._createFullSaveEvery;
		j[DataSection]["_compressionAlgorithm"] = (uint32_t)data._compressionAlgorithm;
		j[DataSection]["_compressionLevel"] = data._compressionLevel;
	}
}
