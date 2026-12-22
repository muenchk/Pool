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
#include "Supervisor.h"
#include "Communication.h"
#include "ServerControl.h"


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
	ServerControl::GetSingleton()->SetExecutable(argv[0]);
	ServerControl::GetSingleton()->CleanupOldExecutable();
	std::shared_ptr<Settings> settings = std::make_shared<Settings>();

	auto findPath = [&](std::vector<std::string>& vec) -> std::filesystem::path {
		for (auto& path : vec) {
			if (std::filesystem::exists(path))
				return path;
		}
		return "";
	};
	std::filesystem::path settingspath = findPath(CommonLib::Privileges::IsRunningElevated() ? _configPaths : _configPathLocal);

	// --restore-from-backup [N]: the backup (the last one, or number N) is copied back as the newest save and loaded below
	bool restoreBackup = false;
	int32_t restoreNumber = 0;
	for (int i = 1; i < argc; i++) {
		const std::string arg = argv[i];
		if (arg == "--restore-from-backup") {
			restoreBackup = true;
			if (i + 1 < argc && argv[i + 1][0] != '-') {
				const std::string value = argv[i + 1];
				if (value.find_first_not_of("0123456789") != std::string::npos || value.size() > 9 || std::stoi(value) < 1) {
					std::cerr << "--restore-from-backup expects a backup number (1 or more), got \"" << value << "\"\n";
					return 1;
				}
				restoreNumber = std::stoi(value);
			}
		}
	}
	if (restoreBackup) {
		for (int i = 1; i < argc; i++) {
			if (std::string(argv[i]) == "--new-token" || std::string(argv[i]) == "--reset-admin-password") {
				std::cerr << "--restore-from-backup cannot be combined with " << argv[i] << "\n";
				return 1;
			}
		}
	}

	settings->LoadSettings(settingspath);
	settings->SaveSettings(settingspath);
	if (restoreBackup && !Data::RestoreBackup(settings, restoreNumber))
		return 1;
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
	Communication::GetSingleton()->SetData(session);
	for (auto computer : computers) {
		MessageHandler::GetSingleton()->RegisterComputer(computer);
	}

	// begin session
	session->Run();

	if (argc == 2 && (std::string(argv[1]) == "--help" || std::string(argv[1]) == "-h")) {
		std::cerr << "usage: " << argv[0] << " [--new-token <client-name> [agent|client]] | [--reset-admin-password] | [--restore-from-backup [N]]\n";
		return 1;
	}

	if (argc == 2 && std::string(argv[1]) == "--reset-admin-password") {
		const std::string password = UserManager::GetSingleton()->ResetAdministratorPassword();
		if (password.empty())
			return 1;
		std::cout << "New password for '" << CommonLib::kAdministratorName << "': " << password << "\n(shown once; it is not stored anywhere in clear text)\n";
		// the supervision loop is not running here
		Supervisor::SaveIfRequested(*session);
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
		// the account must be on disk before the server runs, not up to a second later
		Supervisor::SaveIfRequested(*session);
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
	// main supervises the running server: saves when asked, expires handles, watches the settings, makes backups
	Supervisor supervisor(session, settings, settingspath);
	auto th = std::thread([controller, settings, &supervisor]() {
		controller->StartServer(settings);
		supervisor.Stop();
	});
	supervisor.Run();
	th.join();
	MessageHandler::GetSingleton()->StopAsyncHandler();
	session->Save(nullptr);
	session->Stop(true);
	session->Dispose();

	// what the administrator asked for decides the exit code the supervising service sees
	switch (ServerControl::GetSingleton()->PendingExit()) {
	case ServerControl::Exit::Restart:
		return kExitRestart;
	case ServerControl::Exit::Update:
		return ServerControl::GetSingleton()->ApplyStagedUpdate() ? kExitRestart : kExitFailure;
	default:
		return kExitShutdown;
	}
}
