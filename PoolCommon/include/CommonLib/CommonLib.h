#pragma once

#include "CommonLib/BufferOperations.h"
#include "CommonLib/Cryptography.h"
#include "CommonLib/Data.h"
#include "CommonLib/Executable.h"
#include "CommonLib/Execution.h"
#include "CommonLib/ExecutionHandler.h"
#include "CommonLib/Function.h"
#include "CommonLib/Input.h"
#include "CommonLib/Logging.h"
#include "CommonLib/Privileges.h"
#include "CommonLib/Processes.h"
#include "CommonLib/Serializable.h"
#include "CommonLib/Settings.h"
#include "CommonLib/TaskController.h"
#include "CommonLib/Threading.h"
#include "CommonLib/Types.h"
#include "CommonLib/Utility.h"

#include "CommonLib/Network/CertificateManager.h"
#include "CommonLib/Network/Channel.h"
#include "CommonLib/Network/Common.h"
#include "CommonLib/Network/Computer.h"
#include "CommonLib/Network/Pool.h"
#include "CommonLib/Network/Communication.h"

namespace CommonLib
{
	std::shared_ptr<Data> InitCommonLib(std::shared_ptr<ISettings> settings, std::filesystem::path log_directory = ".");
	/// <summary>
	/// For programs that keep their forms on a server (client, agent): starts logging and registers the form factories and
	/// messages for [data], which is not a Data.
	/// </summary>
	void InitCommonLibClient(std::shared_ptr<IData> data, std::filesystem::path log_directory = ".");
	/// <summary>
	/// Registers the form factories and the network messages
	/// </summary>
	void RegisterCommonFactories(std::shared_ptr<IData> data);
}
