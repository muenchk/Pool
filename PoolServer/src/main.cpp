#include <csignal>
#include <cstdlib>
#include <iostream>

#include "Settings.h"
#include "ServerController.h"

using namespace PoolServer;

using CertificateManager = CommonLib::Network::CertificateManager;

int main(int argc, char** argv)
{
	if (argc < 2) {
		std::cerr << "usage: " << argv[0] << " <config_file> [--new-token <client-name>]\n";
		return 1;
	}

	// init settings
	std::shared_ptr<PoolServer::Settings> settings = std::make_shared<PoolServer::Settings>();
	settings->LoadSettings(argv[1]);
	


	std::shared_ptr<CommonLib::Data> session = CommonLib::InitCommonLib(settings);


	ServerController* controller = ServerController::GetSingleton();
	controller->StartServer(settings);

		// 2. Admin action: issue an enrollment token for a new client.
	if (argc > 3 && std::string(argv[2]) == "--new-token") {
		std::cout << "Enrollment token for '" << argv[3] << "': " << controller->IssueEnrollmentToken(argv[3]) << "\n";
		return 0;
	}

	controller->Wait();
	return 0;
}
