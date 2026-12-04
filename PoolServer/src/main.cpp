#include <csignal>
#include <cstdlib>
#include <iostream>

#include "server.h"
#include "ServerController.h"
#include "Settings.h"

using namespace PoolServer;
using CertificateManager = CommonLib::Network::CertificateManager;

int main(int argc, char** argv)
{
	std::shared_ptr<Settings> settings = std::make_shared<Settings>();
	std::shared_ptr<CommonLib::Data> session = CommonLib::InitCommonLib(settings);

	if (argc < 3) {
		std::cerr << "usage: " << argv[0] << " <data_dir> <port> [--new-token <client-name>]\n";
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
