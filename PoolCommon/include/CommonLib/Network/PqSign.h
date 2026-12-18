#pragma once
// ML-DSA-65 (FIPS 204) signatures via OpenSSL 3.5+. Used for
//   * post-quantum mutual authentication on top of TLS (device key and server key),
//   * the post-quantum half of hybrid task signatures.
#include <filesystem>
#include <string>

#include "CommonLib/Network/CertificateManager.h"

namespace CommonLib
{
	namespace Network
	{
		class PqKey
		{
		public:
			static constexpr const char* kAlg = "ML-DSA-65";

			// Loads a PEM private key or generates one (file mode 0600). Throws if OpenSSL < 3.5.
			static PqKey loadOrCreate(const std::filesystem::path& keyFile);
			// Verify-only key from a PEM public key.
			static PqKey fromPublicPem(const std::string& pem);
			static PqKey fromPublicDer(const std::string& spkiDer);

			PqKey(PqKey&&) = default;
			PqKey& operator=(PqKey&&) = default;

			bool hasPrivate() const { return hasPrivate_; }
			std::string sign(const std::string& msg) const;  // throws if verify-only
			bool verify(const std::string& msg, const std::string& sig) const;
			std::string publicKeyDer() const;  // SubjectPublicKeyInfo
			std::string publicKeyPem() const;

			static bool isMlDsa65Spki(const std::string& spkiDer);
			static bool verifyWithSpki(const std::string& spkiDer, const std::string& msg, const std::string& sig);

		private:
			PqKey(PKey k, bool priv) : key_(std::move(k)), hasPrivate_(priv) {}
			PKey key_;
			bool hasPrivate_ = false;
		};
	}
}
