#include <atomic>
#include <csignal>
#include <filesystem>
#include <cstdlib>
#include <iostream>
#include <string>

#include "client.h"
#include "MessageHandler.h"
#include "Communication.h"
#include "Settings.h"
#include "Data.h"
#ifdef POOL_AGENT
#	include "CommonLib/FunctionTask.h"
#endif

#ifdef POOL_CLIENT
#	include "UI/UIMain.h"
#	include "UserSession.h"
#	include "ServerData.h"
#	include "UnitData.h"
#endif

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

namespace
{
	// The live connection, so the UI / service control / signals can stop it from another thread.
	std::atomic<std::shared_ptr<ClientConnection>> g_conn;
	std::atomic<bool> g_stopRequested = false;
	std::atomic<int> g_error = -1;  // <0 running, 0 exited cleanly, 1 error

	void RequestStop()
	{
		g_stopRequested = true;
		if (auto conn = g_conn.load(); conn)
			conn->stop();
	}

	// First argument that is not an option (--service ...) is the one-time enrollment token.
	std::string FindEnrollmentToken(int argc, char** argv)
	{
		for (int i = 1; i < argc; i++) {
			if (std::string_view(argv[i]).rfind("--", 0) != 0)
				return argv[i];
		}
		return {};
	}

	// Connects to the server (enrolling first if needed) and blocks until stopped.
	void RunConnection(const std::string& token, std::shared_ptr<Settings> settings, std::shared_ptr<ClientN::DataClient> session)
	{
		const std::string host = settings->GetServerIP();
		const uint16_t port = settings->GetPort();

		// The work of the program (answering the server, fetching forms, reporting status) runs on a TaskController. Nothing is ever saved on this side:
		// forms come from the server. The guard stops the controller on every way out of this function.
		session->CreateSession(settings);
		session->Run();
		Communication::GetSingleton()->SetFormData(session);
#ifdef POOL_AGENT
		Communication::GetSingleton()->SetTaskController(session->GetTaskController().get());
#endif
		struct SessionGuard
		{
			std::shared_ptr<ClientN::DataClient> session;
			~SessionGuard()
			{
#ifdef POOL_AGENT
				Communication::GetSingleton()->SetTaskController(nullptr);
#endif
				Communication::GetSingleton()->SetFormData(nullptr);
				session->Stop(true);
				session->Dispose();
			}
		} sessionGuard{ session };

		try {
			const auto certDir = settings->GetCertificatePath();
			if (std::filesystem::exists(certDir) == false)
				std::filesystem::create_directories(certDir);
			CertificateManager certs(certDir);

			// 1. The pinned CA certificate is the trust anchor and must be provisioned beforehand.
			if (!std::filesystem::exists(certs.caCertPath())) {
				logcritical("missing {} - copy the server's ca.crt there first", certs.caCertPath());
				g_error = 1;
				return;
			}

			// 2. Own keypair for TLS (generated locally; the private key never leaves this machine).
			certs.ensureClientKey();

			// 2b. Device key: what actually ties this identity to THIS machine.
#ifdef POOL_AGENT
			//     An agent should use a TPM-resident, non-exportable key where available
			//     (FLEET_DEVICEKEY=auto|tpm|software, default auto); the server may require it.
			DeviceKeyPolicy policy = DeviceKeyPolicy::Auto;
			if (const char* p = std::getenv("FLEET_DEVICEKEY")) {
				const std::string v = p;
				if (v == "tpm")
					policy = DeviceKeyPolicy::RequireTpm;
				else if (v == "software")
					policy = DeviceKeyPolicy::SoftwareOnly;
			}
#else
			//     The UI client may run on any machine: a plain software key, no TPM and no attestation needed.
			//     (The server does not require TPM trust from enrollments made with a "client" token.)
			const DeviceKeyPolicy policy = DeviceKeyPolicy::SoftwareOnly;
#endif
			DeviceKeyManager devkey(certDir, policy);
			devkey.ensure();

			auto conn = std::make_shared<ClientConnection>(certs, devkey, host, port);
			g_conn = conn;
			if (g_stopRequested)  // stop arrived while we were setting up
				return;

			// 3. Certificate: reuse if valid, otherwise enroll with the one-time token.
			if (!certs.hasValidClientCert()) {
				if (token.empty()) {
					logcritical("no valid client certificate - run again with an enrollment token");
					g_error = 1;
					return;
				}
				loginfo("[{}] enrolling...", Settings::GetApplicationName());
				conn->enroll(token);
				loginfo("[{}] enrollment successful, certificate stored", Settings::GetApplicationName());
			}

			// 4. Application traffic: the agent says hello on every (re)connect.
#ifdef POOL_AGENT
			conn->onConnect([] { Communication::GetSingleton()->RunAsTask("PostClientInfo", [] { Communication::GetSingleton()->PostClientInfo(); }); });
			conn->onDisconnect([] { Communication::GetSingleton()->FormsDisconnected(); });
#else
			// The server remembers a login per connection: a new connection starts logged out.
			conn->onConnect([] { Communication::GetSingleton()->ResetCorrespondences(); ServerData::GetSingleton()->Reset(); UnitData::GetSingleton()->Reset(); UserSession::GetSingleton()->Reset(); });
			conn->onDisconnect([] { Communication::GetSingleton()->FormsDisconnected(); Communication::GetSingleton()->ResetCorrespondences(); ServerData::GetSingleton()->Reset(); UnitData::GetSingleton()->Reset(); UserSession::GetSingleton()->Reset("disconnected from the server"); });
#endif

			// The agent additionally reports its status periodically. The UI client has no machine status to report.
#ifdef POOL_AGENT
			// a task on the controller, suspended between two reports (it does not occupy a worker thread)
			auto statsTask = std::make_shared<CommonLib::PeriodicFunction>("PostClientStats", std::chrono::seconds(10), [](std::chrono::nanoseconds) { Communication::GetSingleton()->PostClientStats(); });
			session->GetTaskController()->AddTask(statsTask);
#endif

			asio::signal_set signals(conn->io(), SIGINT, SIGTERM);
			signals.async_wait([&](const error_code&, int) {
#ifdef POOL_AGENT
				statsTask->Stop();
#endif
				conn->stop();
			});

			MessageHandler::GetSingleton()->SetClientConnection(conn);
			MessageHandler::GetSingleton()->StartAsyncHandler();

			// 5. Connect with mutual TLS; reconnects automatically whenever the link drops.
			conn->run();
#ifdef POOL_AGENT
			statsTask->Stop();
#endif
		} catch (const std::exception& e) {
			logcritical("fatal: {}", e.what());
			MessageHandler::GetSingleton()->StopAsyncHandler();
			g_error = 1;
			return;
		}
		MessageHandler::GetSingleton()->StopAsyncHandler();
		g_error = 0;
	}

	void InstallCrashHandling()
	{
#if defined(_WIN32) || defined(_WIN64) || defined(__CYGWIN__)
		Crash::Install(std::filesystem::current_path().string());
#elif defined(unix) || defined(__unix__) || defined(__unix)
		static Debug::DeathHandler deathhandler;
		std::signal(SIGPIPE, SIG_IGN);
#endif
	}
}

// ======================================================================================
//  PoolAgent: headless. Runs as a Windows service (--service) or in the foreground
//  (console, systemd unit, ...). On Linux run it under systemd / a daemon supervisor.
// ======================================================================================
#ifdef POOL_AGENT

#	if defined(_WIN32) || defined(_WIN64) || defined(__CYGWIN__)
namespace
{
	const wchar_t* kServiceName = L"PoolAgent";
	SERVICE_STATUS_HANDLE g_statusHandle = nullptr;
	std::shared_ptr<Settings> g_settings;
	std::string g_token;
	std::shared_ptr<ClientN::DataClient> g_session;

	void ReportStatus(DWORD state)
	{
		SERVICE_STATUS status{};
		status.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
		status.dwCurrentState = state;
		status.dwControlsAccepted = (state == SERVICE_START_PENDING) ? 0 : (SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN);
		if (state == SERVICE_START_PENDING || state == SERVICE_STOP_PENDING)
			status.dwWaitHint = 10000;
		SetServiceStatus(g_statusHandle, &status);
	}

	void WINAPI ServiceCtrlHandler(DWORD control)
	{
		if (control == SERVICE_CONTROL_STOP || control == SERVICE_CONTROL_SHUTDOWN) {
			ReportStatus(SERVICE_STOP_PENDING);
			RequestStop();
		}
	}

	void WINAPI ServiceMain(DWORD, LPWSTR*)
	{
		g_statusHandle = RegisterServiceCtrlHandlerW(kServiceName, ServiceCtrlHandler);
		if (!g_statusHandle)
			return;
		ReportStatus(SERVICE_START_PENDING);
		ReportStatus(SERVICE_RUNNING);
		RunConnection(g_token, g_settings, g_session);
		ReportStatus(SERVICE_STOPPED);
	}
}
#	endif

int main(int argc, char** argv)
{
	InstallCrashHandling();

	std::shared_ptr<Settings> settings = std::make_shared<Settings>();
	auto session = std::make_shared<ClientN::DataClient>();
	CommonLib::InitCommonLibClient(session);
	const std::string token = FindEnrollmentToken(argc, argv);

#	if defined(_WIN32) || defined(_WIN64) || defined(__CYGWIN__)
	for (int i = 1; i < argc; i++) {
		if (std::string_view(argv[i]) == "--service") {
			g_settings = settings;
			g_token = token;
			g_session = session;
			SERVICE_TABLE_ENTRYW table[] = { { const_cast<LPWSTR>(kServiceName), ServiceMain }, { nullptr, nullptr } };
			if (!StartServiceCtrlDispatcherW(table)) {
				logcritical("--service: not started by the service control manager");
				return 1;
			}
			return g_error == 0 ? 0 : 1;
		}
	}
#	endif

	// Foreground mode: Ctrl+C / SIGTERM stop it (handled inside RunConnection).
	RunConnection(token, settings, session);
	return g_error == 0 ? 0 : 1;
}

// ======================================================================================
//  PoolClient: UI application. The network connection runs on a worker thread,
//  the UI owns the main thread.
// ======================================================================================
#else  // POOL_CLIENT

int main(int argc, char** argv)
{
	InstallCrashHandling();

	std::shared_ptr<Settings> settings = std::make_shared<Settings>();
	auto session = std::make_shared<ClientN::DataClient>();
	CommonLib::InitCommonLibClient(session);
	const std::string token = FindEnrollmentToken(argc, argv);

	std::thread th(RunConnection, token, settings, session);

	// g_error: <0 still running, 0 exited cleanly, 1 connection setup failed
	ClientN::UI::GetSingleton()->Main();

	RequestStop();
	if (th.joinable())
		th.join();

	return g_error == 1 ? 1 : 0;
}

#endif
