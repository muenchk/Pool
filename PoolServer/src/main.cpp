#include <csignal>
#include <cstdlib>
#include <iostream>

#include "server.h"

using CertificateManager = CommonLib::Network::CertificateManager;

int main(int argc, char** argv)
{
	std::shared_ptr<CommonLib::Settings> settings = std::make_shared<CommonLib::Settings>();
	std::shared_ptr<CommonLib::Data> session = CommonLib::InitCommonLib(settings);

	if (argc < 3) {
		std::cerr << "usage: " << argv[0] << " <data_dir> <port> [--new-token <client-name>]\n";
		return 1;
	}
	try {
		CertificateManager certs(argv[1]);
		const uint16_t port = static_cast<uint16_t>(std::stoi(argv[2]));

		// 1. Certificate bootstrap: CA and server certificate are created on first start.
		const char* san = std::getenv("SERVER_SAN");
		certs.ensureCA();
		certs.ensureServerCert(san ? san : "DNS:localhost,IP:127.0.0.1");

		// 2. Admin action: issue an enrollment token for a new client.
		if (argc >= 5 && std::string(argv[3]) == "--new-token") {
			std::cout << "Enrollment token for '" << argv[4] << "': " << certs.createEnrollmentToken(argv[4])
					  << "\nCopy " << certs.caCertPath() << " to the client's data dir as ca.crt.\n";
			return 0;
		}

		// 3. Run the server. This handler is called for EVERY message from an authenticated
		//    client, with an object identifying the client and the message itself.
		Server server(certs, port, [](Client& client, const std::string& message) {
			loginfo("[server] <{}> {}", client.name(), message);
			// client.id() / client.name() come from the verified certificate - never from `message`.
			client.send("ACK: " + message);  // reply to exactly this client
		});

		server.onConnect([](Client& c) {
			loginfo("{}", "[server] '" + c.name() + "' connected from " + c.address() + " (id " +
				   c.id().substr(0, 16) + "...)");
		});
		server.onDisconnect([](Client& c) { loginfo("[server] '{}' disconnected", c.name()); });

		asio::signal_set signals(server.io(), SIGINT, SIGTERM);
		signals.async_wait([&server](const error_code&, int) { server.stop(); });

		server.run();
	} catch (const std::exception& e) {
		logcritical("fatal: {}", e.what());
		return 1;
	}
}
