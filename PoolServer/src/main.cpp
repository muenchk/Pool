#include <csignal>
#include <cstdlib>
#include <iostream>

#include "server.h"
#include "ServerController.h"
#include "MessageHandler.h"
#include "Settings.h"
#include "Objects/User.h"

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
	for (auto computer : computers) {
		MessageHandler::GetSingleton()->RegisterComputer(computer);
	}

	if (argc == 2 && (std::string(argv[1]) == "--help" || std::string(argv[1]) == "-h")) {
		std::cerr << "usage: " << argv[0] << " [--new-token <client-name>]\n";
		return 1;
	}
	if (argc >= 5 && std::string(argv[3]) == "--new-token") {
		CertificateManager certs(argv[1]);
		const uint16_t port = static_cast<uint16_t>(std::stoi(argv[2]));

		// 1. Certificate bootstrap: CA and server certificate are created on first start.
		const char* san = std::getenv("SERVER_SAN");
		certs.ensureCA();
		certs.ensureServerCert(san ? san : "DNS:localhost,IP:127.0.0.1");

		std::cout << "Enrollment token for '" << argv[4] << "': " << certs.createEnrollmentToken(argv[4])
				  << "\nCopy " << certs.caCertPath() << " to the client's data dir as ca.crt.\n";
		return 0;
	}
	auto controller = ServerController::GetSingleton();
	auto th = std::thread([controller, settings]() {
		controller->StartServer(settings);
	});
	th.join();
}
