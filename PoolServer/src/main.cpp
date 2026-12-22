#include <csignal>
#include <cstdlib>
#include <iostream>

#include "server.h"
#include "ServerController.h"
#include "MessageHandler.h"
#include "Settings.h"
#include "Objects/User.h"
#include "Objects/AdministrativeSchedule.h"
#include "UserManager.h"
#include "UnitManager.h"


#if defined(unix) || defined(__unix__) || defined(__unix)
#	include "death_handler.h"
#endif

#if defined(_WIN32) || defined(_WIN64) || defined(__CYGWIN__)
#	include "../CrashHandler/ChrashHandlerINCL.h"
#endif

using namespace ServerN;
using CertificateManager = CommonLib::Network::CertificateManager;

using Data = CommonLib::Data;

std::vector<std::string> _configPathLocal = {
	".\\data\\config.json"
};

std::vector<std::string> _configPaths = {
	"C:\\ProgramData\\Pool\\PoolServer\\config.json",
	"/etc/pool/poolserver/config.json"
};

void RegisterFactories()
{
	Data::RegisterFormFactory(User::kFormType, UserFactory::GetSingleton());
	Data::RegisterFormFactory(AdministrativeSchedule::kFormType, AdministrativeScheduleFactory::GetSingleton());
}

void FormCreated(CommonLib::Ref<CommonLib::ISerializable> ref, uint64_t type)
{
	switch (type) {
	case CommonLib::FormType::Computer:
		MessageHandler::GetSingleton()->RegisterComputer(ref->As<CommonLib::Network::Computer>());
		break;
	}
}
void FormDeleted(CommonLib::FormID formid, uint64_t type)
{
	switch (type) {
	case CommonLib::FormType::Computer:
		MessageHandler::GetSingleton()->UnregisterComputer(formid);
		break;
	}
}

int main(int argc, char** argv)
{
#if defined(_WIN32) || defined(_WIN64) || defined(__CYGWIN__)
	Crash::Install(std::filesystem::current_path().string());
#elif defined(unix) || defined(__unix__) || defined(__unix)
	Debug::DeathHandler deathhandler;
#endif

	// Log lines must not get stuck in a buffer when stdout is redirected to a file/pipe or the process is killed.
	std::cout << std::unitbuf;
	std::shared_ptr<Settings> settings = std::make_shared<Settings>();

	auto findPath = [&](std::vector<std::string>& vec) -> std::filesystem::path {
		for (auto& path : vec) {
			if (std::filesystem::exists(path))
				return path;
		}
		return "";
	};
	std::filesystem::path settingspath = findPath(CommonLib::Privileges::IsRunningElevated() ? _configPaths : _configPathLocal);

	settings->LoadSettings(settingspath);
	settings->SaveSettings(settingspath);
	std::shared_ptr<CommonLib::Data> session = CommonLib::InitCommonLib(settings);
	RegisterFactories();  // server specific forms (User) must be known before the save is loaded
	session->SetFormCreateCallback(FormCreated);
	session->SetFormDeleteCallback(FormDeleted);
	if (!session->Load(settings)) {
		session->CreateSession(settings);
	}
	// init session dependents
	AdministrativeSchedule::Open(session);
	auto computers = session->GetFormsOfType<Computer>();
	MessageHandler::GetSingleton()->SetData(session);
	UserManager::GetSingleton()->SetData(session);
	UnitManager::GetSingleton()->SetData(session);
	for (auto computer : computers) {
		MessageHandler::GetSingleton()->RegisterComputer(computer);
	}

	// begin session
	session->Run();

	if (argc == 2 && (std::string(argv[1]) == "--help" || std::string(argv[1]) == "-h")) {
		std::cerr << "usage: " << argv[0] << " [--new-token <client-name> [agent|client]] | [--reset-admin-password]\n";
		return 1;
	}

	if (argc == 2 && std::string(argv[1]) == "--reset-admin-password") {
		const std::string password = UserManager::GetSingleton()->ResetAdministratorPassword();
		if (password.empty())
			return 1;
		std::cout << "New password for '" << CommonLib::kAdministratorName << "': " << password << "\n(shown once; it is not stored anywhere in clear text)\n";
		return 0;
	}

	// First start: create the default Administrator account.
	if (const std::string password = UserManager::GetSingleton()->EnsureAdministrator(); !password.empty()) {
		std::cout << "\n=====================================================================\n"
				  << " Default account created:  " << CommonLib::kAdministratorName << "\n"
				  << " Password:                 " << password << "\n"
				  << " Shown once (not stored in clear text). This account can only log in\n"
				  << " from the machine the server runs on. Lost it? Run the server with\n"
				  << " --reset-admin-password\n"
				  << "=====================================================================\n\n";
	}

	std::cout << argc << "\n";
	if (argc >= 3 && std::string(argv[1]) == "--new-token") {
		CertificateManager certs(settings->GetCertificatePath());
		const uint16_t port = settings->GetPort();

		// 1. Certificate bootstrap: CA and server certificate are created on first start.
		const char* san = std::getenv("SERVER_SAN");
		certs.ensureCA();
		certs.ensureServerCert(san ? san : "DNS:localhost,IP:127.0.0.1");

		const std::string role = argc >= 4 ? argv[3] : CommonLib::Network::kRoleAgent;
		if (role != CommonLib::Network::kRoleAgent && role != CommonLib::Network::kRoleClient) {
			std::cerr << "role must be \"agent\" or \"client\"\n";
			return 1;
		}
		std::cout << "Enrollment token for " << role << " '" << argv[2] << "': " << certs.createEnrollmentToken(argv[2], role)
				  << "\nCopy " << certs.caCertPath() << " to the client's data dir as ca.crt.\n";
		return 0;
	}
	MessageHandler::GetSingleton()->StartAsyncHandler();
	auto controller = ServerController::GetSingleton();
	auto th = std::thread([controller, settings]() {
		controller->StartServer(settings);
	});
	th.join();
	MessageHandler::GetSingleton()->StopAsyncHandler();
	session->Save(nullptr);
	session->Stop(true);
	session->Dispose();
}
