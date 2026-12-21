#pragma once

#include <openssl/evp.h>
#include <openssl/x509.h>

#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_set>

namespace CommonLib
{
	namespace Network
	{
		// RAII wrappers: unique_ptr with a compile-time deleter.
		template <auto F>
		struct D {
			template <class T>
			void operator()(T* p) const { F(p); }
		};
		using PKey   = std::unique_ptr<EVP_PKEY, D<EVP_PKEY_free>>;
		using Cert   = std::unique_ptr<X509, D<X509_free>>;
		using Req    = std::unique_ptr<X509_REQ, D<X509_REQ_free>>;
		using Bio    = std::unique_ptr<BIO, D<BIO_free>>;

		// Certificate lifetimes. Short client certificates limit what a stolen one is worth;
		// connected clients renew them automatically (see Server::authenticateDevice).
		inline constexpr int kClientCertDays = 30;
		inline constexpr int kClientRenewWithinDays = 10;  // renew when fewer days are left
		inline constexpr int kServerCertDays = 90;
		inline constexpr int kServerRenewWithinDays = 30;

		// What kind of application an enrollment token (and so the device) is for.
		// Agents (headless machines) must meet the server's minimum device-key trust level (TPM);
		// UI clients may run anywhere, with a plain software device key.
		inline const std::string kRoleAgent = "agent";
		inline const std::string kRoleClient = "client";

		struct EnrollmentInfo
		{
			std::string name;  // becomes the CN of the certificate
			std::string role;  // kRoleAgent | kRoleClient
		};

		class CertificateManager
		{
		public:
			explicit CertificateManager(std::filesystem::path dir);

			const std::filesystem::path& dir() const { return dir_; }

			std::string caCertPath() const;
			std::string serverCertPath() const;
			std::string serverKeyPath() const;
			std::string clientCertPath() const;
			std::string clientKeyPath() const;

			// ---------------- server side ----------------

			// Creates the private CA (EC P-256 key + self-signed cert) if it doesn't exist.
			void ensureCA();

			// Creates the server key + cert signed by our CA if missing, invalid or
			// expiring within kServerRenewWithinDays. `san` is an OpenSSL SAN string, e.g.
			// "DNS:fleet.example.com,IP:10.0.0.5" - clients verify the name they dial against it.
			// Returns true if a new certificate was issued (a running server must reload it).
			bool ensureServerCert(const std::string& san);

			// Creates a single-use enrollment token bound to a client name (this becomes
			// the CN of the client's certificate). Hand it to the client out of band.
			std::string createEnrollmentToken(const std::string& clientName, const std::string& role = kRoleAgent);  // role: kRoleAgent or kRoleClient
			// Same as the two below, but also return the role the token was issued for.
			std::optional<EnrollmentInfo> peekEnrollment(const std::string& token) const;
			std::optional<EnrollmentInfo> consumeEnrollment(const std::string& token);

			// Returns the client name a valid token is bound to WITHOUT burning it.
			std::optional<std::string> peekEnrollmentToken(const std::string& token) const;

			// Atomically burns the token and returns the client name it was bound to.
			std::optional<std::string> consumeEnrollmentToken(const std::string& token);

			// Validates the CSR (syntax, signature = proof of key possession, key type)
			// and returns a PEM client certificate. The subject in the CSR is IGNORED;
			// the CN is whatever the server bound to the token.
			std::string signCsr(const std::string& csrPem, const std::string& clientName);

			// Re-issues the certificate of an authenticated client (same name, same public key,
			// fresh kClientCertDays validity). Only call for a client that passed all checks.
			std::string renewClientCert(X509* current);

			// True if `cert` expires within kClientRenewWithinDays.
			static bool needsRenewal(X509* cert);

			// Revocation = a fingerprint OR a client name in revoked.txt (one per line,
			// "<fingerprint|name> # reason"). The file is re-read when it changes.
			bool isRevoked(const std::string& fingerprint, const std::string& name = {}) const;

			// Appends an entry to revoked.txt (thread safe).
			void revoke(const std::string& fingerprintOrName, const std::string& reason);

			// ---------------- client side ----------------

			// Generates client.key (EC P-256, mode 0600) if it doesn't exist.
			// The private key never leaves this machine.
			void ensureClientKey();

			// True if client.crt exists, matches client.key and chains to ca.crt (and isn't expired).
			bool hasValidClientCert() const;

			// PEM certificate signing request for client.key.
			std::string createCsrPem() const;

			// Verifies the cert the server issued and stores it as client.crt.
			void installClientCert(const std::string& certPem);

			// True if our certificate should be renewed now (or cannot be read).
			bool clientCertNeedsRenewal() const;
			std::string clientCertFingerprint() const;  // of client.crt
			std::string clientCommonName() const;       // CN of client.crt

			// ---------------- shared ----------------
			static std::string fingerprint(X509* cert);  // hex SHA-256 of the DER cert
			static std::string commonName(X509* cert);

		private:
			std::string tokensPath() const;
			std::string revokedPath() const;

			std::filesystem::path dir_;
			mutable std::mutex mu_;  // guards token + revocation files
			mutable std::unordered_set<std::string> revoked_;  // cache of revoked.txt
			mutable std::filesystem::file_time_type revokedStamp_{};
			mutable std::uintmax_t revokedSize_ = 0;
			mutable bool revokedLoaded_ = false;
		};
	}
}
