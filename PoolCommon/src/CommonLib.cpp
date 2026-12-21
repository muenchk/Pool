#include "CommonLib/CommonLib.h"


namespace CommonLib
{
	std::shared_ptr<Data> InitCommonLib(std::shared_ptr<ISettings> settings, std::filesystem::path log_directory)
	{
		Logging::log_directory = log_directory;
		Logging::BeginLogging();
		// initialize data storage, save intervals etc. 

		std::shared_ptr<Data> data = std::make_shared<Data>();

		// register form factories

		data->RegisterFormFactory(FormType::Executable, ExecutableFactory::GetSingleton());
		data->RegisterFormFactory(FormType::Execution, ExecutionFactory::GetSingleton());
		data->RegisterFormFactory(FormType::ExecutionHandler, ExecutionHandlerFactory::GetSingleton());
		data->RegisterFormFactory(FormType::InputSingle, InputSingleFactory::GetSingleton());
		data->RegisterFormFactory(FormType::InputMulti, InputMultiFactory::GetSingleton());
		data->RegisterFormFactory(FormType::TaskController, TaskControllerFactory::GetSingleton());
		data->RegisterFormFactory(FormType::Computer, Network::ComputerFactory::GetSingleton());
		data->RegisterFormFactory(FormType::Pool, Network::PoolFactory::GetSingleton());


		// register network functions
		Network::RegisterCommonCommunicationFunctions(data);



		// ...


		return data;
	}
}
