#include "CommonLib/CommonLib.h"


namespace CommonLib
{
	std::shared_ptr<Data> InitCommonLib(std::shared_ptr<Settings> settings, std::filesystem::path log_directory)
	{
		Logging::log_directory = log_directory;
		Logging::BeginLogging();
		// initialize data storage, save intervals etc. 

		std::shared_ptr<Data> data = std::make_shared<Data>();



		// ...


		return data;
	}
}
