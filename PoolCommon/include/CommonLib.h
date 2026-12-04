#pragma once

#include "BufferOperations.h"
#include "Data.h"
#include "Executable.h"
#include "Execution.h"
#include "ExecutionHandler.h"
#include "Function.h"
#include "Input.h"
#include "Logging.h"
#include "Serializable.h"
#include "Settings.h"
#include "TaskController.h"
#include "Utility.h"

#include "Network/CertificateManager.h"
#include "Network/Channel.h"
#include "Network/Common.h"
#include "Network/Computer.h"

namespace CommonLib
{
	std::shared_ptr<Data> InitCommonLib(std::shared_ptr<Settings> settings, std::filesystem::path log_directory = ".");
}
