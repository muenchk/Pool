#pragma once
// ---------------------------------------------------------------------------------------------
// Device registry (server side): which device key belongs to which enrolled client name, and how
// much the server was able to verify about it.
//
// Enrollment protocol for TPM keys (all structures are standard TPM 2.0 ones, so the verifier
// is platform independent):
//   1. client sends EK public (RSA-2048 or ECC P-256), (optional) EK certificate, AK public (RSA or
//      ECC, restricted signing key), device-key public (ECC P-256)
//   2. server picks a random credential + nonce, wraps the credential to {EK, AK name}
//      (TPM2_MakeCredential, done in software) and sends it with the nonce
//   3. client: TPM2_ActivateCredential (proves AK and EK are in the SAME TPM) and
//      TPM2_Certify(device key, signed by AK, qualifying data = nonce) (proves the device key
//      is a non-duplicable, TPM-generated key of that TPM and that the answer is fresh)
//   4. server verifies both. If the EK certificate chains to a root in <dir>/ek_roots the key is
//      TrustLevel::TpmAttested, otherwise TpmUnverifiedEk.
// ---------------------------------------------------------------------------------------------
#include "CommonLib/Network/DeviceKey.h"
#include "CommonLib/Network/CertificateManager.h"

#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>

namespace CommonLib
{
	namespace Network
	{
		struct DeviceRecord
		{
			std::string name;
			DeviceKeyKind kind = DeviceKeyKind::Software;
			TrustLevel trust = TrustLevel::Unattested;
			std::string spkiDer;    // device public key (ECDSA P-256)
			std::string pqSpkiDer;  // post-quantum device public key (ML-DSA-65)
			std::string ekId;     // SHA-256 of the EK public area (TPM only), for duplicate-TPM detection
			std::string role = kRoleAgent;  // kRoleAgent | kRoleClient: set from the enrollment token
		};

		class DeviceRegistry
		{
		public:
			// State of one enrollment in progress (lives in the connection's coroutine).
			struct Pending
			{
				DeviceKeyKind kind = DeviceKeyKind::Software;
				TrustLevel trust = TrustLevel::Unattested;
				std::string spkiDer, pqSpkiDer, ekId;
				std::string role = kRoleAgent;  // from the enrollment token, set by the server before store()
				// TPM only:
				std::string credential, nonce, devicePublic, akSpki;
				uint16_t akSchemeHash = 0;  // hash of the AK's fixed signing scheme (0 = none declared)
			};

			// Records live in <dir>/devices.txt; vendor EK roots (PEM) in <dir>/ek_roots/.
			explicit DeviceRegistry(std::filesystem::path dir);

			// Step 1. Validates the evidence; `challengeOut` is what to send to the client
			// (empty for kinds that need no challenge). Throws on anything suspicious.
			Pending begin(DeviceKeyKind kind, const std::string& spkiDer, const std::string& pqSpkiDer,
				const std::string& evidence, std::string& challengeOut) const;

			// Step 2. Validates the client's answer. Throws on failure.
			void finish(const Pending& p, const std::string& response) const;

			// Persists the record (replaces any previous device of that name).
			void store(const std::string& name, const Pending& p);

			std::optional<DeviceRecord> find(const std::string& name) const;

			// Verifies the per-connection proof: BOTH the classical (ECDSA) and the post-quantum
			// (ML-DSA) signature must be valid. `sigBlob` = blob(ecdsa) || blob(mldsa).
			static bool verifyProof(const DeviceRecord& rec, const std::string& proofInput, const std::string& sigBlob);

		private:
			void load();
			void save() const;  // caller holds mu_

			std::filesystem::path dir_;
			mutable std::mutex mu_;
			std::unordered_map<std::string, DeviceRecord> records_;
		};
	}
}
