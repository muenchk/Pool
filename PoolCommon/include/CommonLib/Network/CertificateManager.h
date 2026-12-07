#pragma once

#include <openssl/evp.h>
#include <openssl/x509.h>

#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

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

		class CertificateManager
		{
		public:
			explicit CertificateManager(std::filesystem::path dir);

			std::string caCertPath() const;
			std::string serverCertPath() const;
			std::string serverKeyPath() const;
			std::string clientCertPath() const;
			std::string clientKeyPath() const;

			// ---------------- server side ----------------

			// Creates the private CA (EC P-256 key + self-signed cert) if it doesn't exist.
			void ensureCA();

			// Creates the server key + cert signed by our CA if missing, invalid or
			// expiring within 30 days. `san` is an OpenSSL SAN string, e.g.
			// "DNS:fleet.example.com,IP:10.0.0.5" - clients verify the name they dial against it.
			void ensureServerCert(const std::string& san);

			// Creates a single-use enrollment token bound to a client name (this becomes
			// the CN of the client's certificate). Hand it to the client out of band.
			std::string createEnrollmentToken(const std::string& clientName);

			// Atomically burns the token and returns the client name it was bound to.
			std::optional<std::string> consumeEnrollmentToken(const std::string& token);

			// Validates the CSR (syntax, signature = proof of key possession, key type)
			// and returns a PEM client certificate. The subject in the CSR is IGNORED;
			// the CN is whatever the server bound to the token.
			std::string signCsr(const std::string& csrPem, const std::string& clientName);

			// Revocation = a fingerprint in revoked.txt (one per line).
			bool isRevoked(const std::string& fingerprint) const;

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

			// ---------------- shared ----------------
			static std::string fingerprint(X509* cert);  // hex SHA-256 of the DER cert
			static std::string commonName(X509* cert);

		private:
			std::string tokensPath() const;
			std::string revokedPath() const;

			std::filesystem::path dir_;
			mutable std::mutex mu_;  // guards token + revocation files
		};
	}
}
