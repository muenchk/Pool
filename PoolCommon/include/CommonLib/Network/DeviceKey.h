#pragma once
// ---------------------------------------------------------------------------------------------
// Device key management (client side).
//
// A *device key* is an EC P-256 key that identifies the MACHINE, separate from the TLS identity
// (see CertificateManager). Where possible it lives inside a TPM 2.0 and cannot be exported, so
// copying client.key/client.crt to another computer is useless: every connection must carry a
// signature from this key, bound to the TLS session (see connectionProofInput).
//
//   Linux   : TPM 2.0 via tpm2-tss (ESAPI). Build with -DFLEET_WITH_TPM2_TSS and link
//             tss2-esys tss2-mu tss2-tctildr tss2-rc. Full attestation (credential activation +
//             TPM2_Certify) is implemented.
//   Windows : TPM 2.0 via CNG "Microsoft Platform Crypto Provider" (NCrypt). The key is
//             non-exportable and TPM-resident, but this API does not give us a portable
//             attestation, so the server records it as TrustLevel::Unattested.
//   Fallback: software key in a 0600 file (TrustLevel::Unattested).
// ---------------------------------------------------------------------------------------------
#include <openssl/ssl.h>

#include "CommonLib/Network/PqSign.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>

namespace CommonLib
{
	namespace Network
	{
		enum class DeviceKeyKind : uint8_t
		{
			Software = 0,
			TpmLinux = 1,
			TpmWindows = 2
		};

		// What the server could actually verify about a device key at enrollment.
		enum class TrustLevel : uint8_t
		{
			Unattested = 0,      // software key, or TPM key that cannot be proven to be in a TPM
			TpmUnverifiedEk = 1,  // proven to be in *a* TPM (attestation OK) but EK not vendor-certified
			TpmAttested = 2       // in a genuine TPM: EK certificate chains to a trusted vendor root
		};
		const char* toString(TrustLevel t);

		class IDeviceKey
		{
		public:
			virtual ~IDeviceKey() = default;
			virtual DeviceKeyKind kind() const = 0;
			virtual std::string publicKeyDer() const = 0;           // SubjectPublicKeyInfo (EC P-256)
			virtual std::string sign(const std::string& msg) const = 0;  // ECDSA / SHA-256, DER encoded

			// Enrollment, step 1: evidence the server can check (opaque, kind specific). Empty if none.
			virtual std::string enrollmentEvidence() { return {}; }
			// Enrollment, step 2: answer the server's challenge (opaque, kind specific).
			virtual std::string answerChallenge(const std::string& /*challenge*/) { return {}; }
			// Public key (DER) of the post-quantum device key that must be bound into the TPM
			// attestation session (see devkey::enrollmentQualifyingData). Call before enrollmentEvidence().
			virtual void setEnrollmentBinding(const std::string& /*pqPublicKeyDer*/) {}
			// Give up TPM attestation: enrollmentEvidence() then returns nothing and the server records
			// the key as Unattested (or refuses it if it requires a TPM-attested key).
			virtual void disableAttestation() {}
		};

		enum class DeviceKeyPolicy
		{
			Auto,         // TPM if available, otherwise a software key
			RequireTpm,   // fail rather than fall back to a software key
			SoftwareOnly  // never touch the TPM
		};

		class DeviceKeyManager
		{
		public:
			explicit DeviceKeyManager(std::filesystem::path dir, DeviceKeyPolicy policy = DeviceKeyPolicy::Auto);

			// Opens the existing device key or creates one. Idempotent.
			// An existing TPM-bound key is NEVER silently replaced by a software key: if it cannot
			// be loaded (copied to another machine, TPM missing) this throws.
			void ensure();

			bool ready() const { return key_ != nullptr; }
			IDeviceKey& key();

			// The post-quantum (ML-DSA-65) device key, created next to the classical one. Its public
			// key is registered at enrollment; every connection must be signed with BOTH keys.
			PqKey& pqKey();
			std::string pqPublicKeyDer() { return pqKey().publicKeyDer(); }

			// Signs the connection proof for this TLS session: blob(ECDSA/TPM signature) ||
			// blob(ML-DSA signature), both over connectionProofInput(...).
			std::string signConnectionProof(SSL* ssl, const std::string& nonce, const std::string& certFingerprint);

		private:
			void ensureClassical();

			std::filesystem::path dir_;
			DeviceKeyPolicy policy_;
			std::unique_ptr<IDeviceKey> key_;
			std::unique_ptr<PqKey> pq_;
		};

		// The exact bytes both sides sign / verify: label || TLS exporter secret || nonce || cert fp.
		// The exporter value is unique to this TLS session, so a proof cannot be relayed.
		// `label` separates the client's proof from the server's (kClientProofLabel / kServerProofLabel).
		inline constexpr const char* kClientProofLabel = "fleet-device-proof-v2";
		inline constexpr const char* kServerProofLabel = "fleet-server-proof-v2";
		std::string connectionProofInput(SSL* ssl, const std::string& nonce, const std::string& certFingerprint,
			const char* label = kClientProofLabel);

		// Platform TPM backend (defined in DeviceKeyTpmLinux.cpp / DeviceKeyTpmWindows.cpp, or a
		// stub that throws when TPM support was not compiled in). create=false only opens an
		// existing key. Throws if the TPM is unavailable or the key cannot be loaded.
		std::unique_ptr<IDeviceKey> openTpmDeviceKey(const std::filesystem::path& dir, bool create);

		// ------------------------------------------------------------------ shared crypto helpers
		namespace devkey
		{
			std::string sha256(const std::string& data);
			std::string toHex(const std::string& bytes);
			std::string fromHex(const std::string& hex);  // throws on bad input
			// ECDSA signature (r, s as big-endian magnitudes) -> DER.
			std::string ecdsaRawToDer(const std::string& r, const std::string& s);
			// Uncompressed P-256 point -> SubjectPublicKeyInfo DER (throws if not on the curve).
			std::string p256PointToSpki(const std::string& x, const std::string& y);
			// Data the TPM must sign (TPM2_Certify qualifying data) at enrollment:
			// SHA-256(nonce || SHA-256(pqPublicKeyDer)). It ties the post-quantum device key to the
			// attested TPM session. With no PQ key (empty) it is the raw nonce.
			std::string enrollmentQualifyingData(const std::string& nonce, const std::string& pqPublicKeyDer);
			// RSA public key (big-endian modulus and exponent) -> SubjectPublicKeyInfo DER.
			std::string rsaToSpki(const std::string& modulus, const std::string& exponent);
			// True if `spkiDer` is a valid EC P-256 public key.
			bool isP256Spki(const std::string& spkiDer);
			bool verifyEcdsaSha256(const std::string& spkiDer, const std::string& msg, const std::string& sigDer);
		}
	}
}
