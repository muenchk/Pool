#include <csignal>
#include <cstdlib>
#include <iostream>

#include "server.h"
#include "ServerController.h"
#include "MessageHandler.h"
#include "Settings.h"
#include "Objects/User.h"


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
	std::shared_ptr<CommonLib::Data> session = CommonLib::InitCommonLib(settings);
	session->SetFormCreateCallback(FormCreated);
	session->SetFormDeleteCallback(FormDeleted);
	session->Load(settings);
	auto computers = session->GetFormsOfType<Computer>();
	MessageHandler::GetSingleton()->SetData(session);
	for (auto computer : computers) {
		MessageHandler::GetSingleton()->RegisterComputer(computer);
	}

	if (argc == 2 && (std::string(argv[1]) == "--help" || std::string(argv[1]) == "-h")) {
		std::cerr << "usage: " << argv[0] << " [--new-token <client-name>]\n";
		return 1;
	}
	std::cout << argc << "\n";
	if (argc >= 3 && std::string(argv[1]) == "--new-token") {
		CertificateManager certs(settings->GetCertificatePath());
		const uint16_t port = settings->GetPort();

		// 1. Certificate bootstrap: CA and server certificate are created on first start.
		const char* san = std::getenv("SERVER_SAN");
		certs.ensureCA();
		certs.ensureServerCert(san ? san : "DNS:localhost,IP:127.0.0.1");

		std::cout << "Enrollment token for '" << argv[2] << "': " << certs.createEnrollmentToken(argv[2])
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
}
