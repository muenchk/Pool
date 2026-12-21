#include <csignal>
#include <filesystem>
#include <cstdlib>
#include <iostream>

#include "client.h"
#include "MessageHandler.h"
#include "Communication.h"
#include "UI/UIMain.h"
#include "Settings.h"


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

static std::shared_ptr<ClientConnection> conn;

int error = -1;

void RunClient(int argc, char** argv, std::shared_ptr<Settings> settings, std::shared_ptr<CommonLib::Data> session)
{
	const std::string host = settings->GetServerIP();
	const uint16_t port = settings->GetPort();

	try {
		if (std::filesystem::exists(settings->GetCertificatePath()) == false)
			std::filesystem::create_directories(settings->GetCertificatePath());
		CertificateManager certs(settings->GetCertificatePath());

		// 1. The pinned CA certificate is the trust anchor and must be provisioned beforehand.
		if (!std::filesystem::exists(certs.caCertPath())) {
			std::cerr << "missing " << certs.caCertPath() << " - copy the server's ca.crt there first\n";
			error = 1;
			return;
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
			if (argc < 2) {
				std::cerr << "no valid client certificate - run again with an enrollment token\n";
				error = 1;
				return;
			}
			loginfo("[client] enrolling...");
			conn->enroll(argv[1]);
			loginfo("[client] enrollment successful, certificate stored");
		}

		// 4. Application traffic: say hello on every (re)connect, then report status every 10 s.
		conn->onConnect([] { Communication::GetSingleton()->PostClientInfo(); });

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
		error = 1;
		return;
	}
	MessageHandler::GetSingleton()->StopAsyncHandler();
	error = 0;
}

#include <csignal>
#if defined(_WIN32) || defined(_WIN64) || defined(__CYGWIN__)
#else
//#	include <signal.h>
extern "C" void signal_callback_handler(int signum)
{
	printf("Caught signal SIGSEGV %d\n", signum);
	std::cout << boost::stacktrace::stacktrace();
}
#endif

int main(int argc, char** argv)
{
#if defined(_WIN32) || defined(_WIN64) || defined(__CYGWIN__)
	Crash::Install(std::filesystem::current_path().string());
#elif defined(unix) || defined(__unix__) || defined(__unix)
	Debug::DeathHandler deathhandler;
#endif

	
#if defined(_WIN32) || defined(_WIN64) || defined(__CYGWIN__)
#else
#	define _XOPEN_SOURCE 700
	//#	include <features.h>
	//#	include <signal.h>
	//#   include <stdio.h>
	//    #include <stdlib.h>
	//   #include <unistd.h>
	//struct signaction action
	//{
	//	SIG_IGN
	//};
	//sigaction(SIGPIPE, &(action), NULL);
	loginfo("install signal handler for SIGPIPE");
	//signal(SIGPIPE, signal_callback_handler);
	//struct sigaction act;
	//memset(&act, 0, sizeof(act));
	//act.sa_handler = SIG_IGN;
	//act.sa_flags = SA_RESTART;
	//int r = sigaction(SIGPIPE, &act, NULL);
	//if (r)
	//	logcritical("error sigaction");
	std::signal(SIGPIPE, signal_callback_handler);
#endif
#if defined(unix) || defined(__unix__) || defined(__unix)
	loginfo("install signal handler for SIGPIPE unix");
	std::signal(SIGPIPE, SIG_IGN);
//std::signal(SIGSEGV, signal_callback_handler);
#endif

	std::shared_ptr<Settings> settings = std::make_shared<Settings>();
	std::shared_ptr<CommonLib::Data> session = CommonLib::InitCommonLib(settings);

	std::thread th(std::bind(RunClient, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4), argc, argv, settings, session);
	// if error is set to 1 -> error in connection establishment etc.
	// if error is set to 0 -> exited successfully
	// if error < 0 -> nothing yet


	ClientN::UI::GetSingleton()->Main();

	if (conn)
		conn->stop();

	if (th.joinable())
		th.join();

	return 0;
}
