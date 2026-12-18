#include <csignal>
#include <filesystem>
#include <cstdlib>
#include <iostream>

#include "client.h"
#include "MessageHandler.h"
#include "Communication.h"


#if defined(unix) || defined(__unix__) || defined(__unix)
#	include "death_handler.h"
#endif

#if defined(_WIN32) || defined(_WIN64) || defined(__CYGWIN__)
#	include "../CrashHandler/ChrashHandlerINCL.h"
#endif

using namespace ClientN;

using CertificateManager = CommonLib::Network::CertificateManager;
using DeviceKeyManager = CommonLib::Network::DeviceKeyManager;
using DeviceKeyPolicy = CommonLib::Network::DeviceKeyPolicy;

int main(int argc, char** argv)
{
#if defined(_WIN32) || defined(_WIN64) || defined(__CYGWIN__)
	Crash::Install(std::filesystem::current_path().string());
#elif defined(unix) || defined(__unix__) || defined(__unix)
	Debug::DeathHandler deathhandler;
#endif

	std::shared_ptr<CommonLib::ISettings> settings = std::make_shared<CommonLib::ISettings>();
	std::shared_ptr<CommonLib::Data> session = CommonLib::InitCommonLib(settings);

	if (argc < 4) {
		std::cerr << "usage: " << argv[0] << " <data_dir> <host> <port> [enrollment_token]\n";
		return 1;
	}
	const std::string host = argv[2];
	const uint16_t port = static_cast<uint16_t>(std::stoi(argv[3]));

	try {
		CertificateManager certs(argv[1]);

		// 1. The pinned CA certificate is the trust anchor and must be provisioned beforehand.
		if (!std::filesystem::exists(certs.caCertPath())) {
			std::cerr << "missing " << certs.caCertPath() << " - copy the server's ca.crt, server_pq.pub and task_keys/*.pub there first, over an authenticated channel\n";
			return 1;
		}

		// 2. Own keypair for TLS (generated locally; the private key never leaves this machine).
		certs.ensureClientKey();

		// 2b. Device key: what actually ties this identity to THIS machine. A TPM-resident,
		//     non-exportable key where available (FLEET_DEVICEKEY=auto|tpm|software, default auto).
		DeviceKeyPolicy policy = DeviceKeyPolicy::Auto;
		if (const char* p = std::getenv("FLEET_DEVICEKEY")) {
			const std::string v = p;
			if (v == "tpm") policy = DeviceKeyPolicy::RequireTpm;
			else if (v == "software") policy = DeviceKeyPolicy::SoftwareOnly;
		}
		DeviceKeyManager devkey(argv[1], policy);
		devkey.ensure();

		// This handler is called for EVERY message the server sends us.
		// Unsigned messages are information only - never execute anything based on them.
		auto conn = std::make_shared<ClientConnection>(certs, devkey, host, port);

		// 3. Certificate: reuse if valid, otherwise enroll with the one-time token.
		if (!certs.hasValidClientCert()) {
			if (argc < 5) {
				std::cerr << "no valid client certificate - run again with an enrollment token\n";
				return 1;
			}
			loginfo("[client] enrolling...");
			conn->enroll(argv[4]);
			loginfo("[client] enrollment successful, certificate stored");
		}

		// 4. Application traffic: say hello on every (re)connect, then report status every 10 s.
		conn->onConnect([&conn] { Communication::GetSingleton()->PostClientInfo(); });

		int counter = 0;
		asio::steady_timer ticker(conn->io());
		std::function<void()> tick = [&] {
			ticker.expires_after(std::chrono::seconds(10));
			ticker.async_wait([&](const error_code& ec) {
				if (ec)
					return;  // cancelled on shutdown
				//std::string dat = "status #" + std::to_string(++counter);
				//std::cout << "Sending: \"" << dat << "\"\n";
				//conn->send((unsigned char*)dat.data(), dat.size());
				//tick();
				Communication::GetSingleton()->PostClientStats();
				tick();
			});
		};
		tick();

		asio::signal_set signals(conn->io(), SIGINT, SIGTERM);
		signals.async_wait([&](const error_code&, int) {
			ticker.cancel();
			conn->stop();
		});

		MessageHandler::GetSingleton()->SetClientConnection(conn);
		MessageHandler::GetSingleton()->StartAsyncHandler();

		// 5. Connect with mutual TLS; reconnects automatically whenever the link drops.
		conn->run();
	} catch (const std::exception& e) {
		logcritical("fatal: {}", e.what());
		MessageHandler::GetSingleton()->StopAsyncHandler();
		return 1;
	}
	MessageHandler::GetSingleton()->StopAsyncHandler();
}
