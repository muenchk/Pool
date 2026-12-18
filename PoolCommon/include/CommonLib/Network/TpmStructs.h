#pragma once
// Platform independent parsing of the TPM 2.0 structures that appear in enrollment evidence.
// Used by the server (verification) and by the Windows client (to locate structures inside
// opaque Platform Crypto Provider blobs). Pure C++/OpenSSL, no TPM access.
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace CommonLib
{
	namespace Network
	{
		namespace tpm
		{
			constexpr uint16_t ALG_RSA = 0x0001, ALG_SHA1 = 0x0004, ALG_NULL = 0x0010, ALG_SHA256 = 0x000B,
			                   ALG_RSASSA = 0x0014, ALG_RSAPSS = 0x0016, ALG_ECDSA = 0x0018, ALG_ECC = 0x0023;
			constexpr uint16_t ECC_NIST_P256 = 0x0003;
			constexpr uint32_t GENERATED_MAGIC = 0xFF544347;
			constexpr uint16_t ST_ATTEST_CERTIFY = 0x8017;

			constexpr uint32_t A_FIXEDTPM = 0x00000002, A_FIXEDPARENT = 0x00000010, A_SENSITIVEDATAORIGIN = 0x00000020,
			                   A_RESTRICTED = 0x00010000, A_DECRYPT = 0x00020000, A_SIGN = 0x00040000;

			// A parsed TPMT_PUBLIC (RSA-2048 or ECC P-256, SHA-256 named).
			struct Public
			{
				uint16_t type = 0;
				uint32_t attrs = 0;
				std::string x, y;  // ECC
				std::string n;     // RSA modulus
				std::string spki;  // SubjectPublicKeyInfo of the public key (either type)
				std::string raw;   // the TPMT_PUBLIC bytes
				std::string name;  // nameAlg || SHA-256(raw): the TPM "name"
				uint16_t schemeAlg = 0, schemeHash = 0;  // RSA: the key's fixed signing scheme (0 = TPM_ALG_NULL)
			};

			// Parses one TPMT_PUBLIC at the start of `data`. If `used` is null the structure must
			// span all of `data`; otherwise the number of bytes consumed is stored there.
			// Throws std::runtime_error if malformed or not a supported key type.
			Public parsePublic(std::string_view data, size_t* used = nullptr);
			Public parse2bPublic(const std::string& tpm2b);  // u16 size || TPMT_PUBLIC

			// The TCG default RSA-2048 EK template with `modulus` filled in, as TPM2B_PUBLIC.
			// (Windows exposes only n and e of the EK; everything else in the template is fixed.)
			std::string makeRsaEkTpm2bPublic(const std::string& modulus);

			// Finds, anywhere inside `blob`, a TPMT_PUBLIC whose public key equals `wantSpki`.
			std::optional<Public> findPublic(const std::string& blob, const std::string& wantSpki);

			struct Attest
			{
				std::string extraData;      // qualifying data the TPM signed over
				std::string certifiedName;  // name of the certified object
			};
			// Parses a TPMS_ATTEST of type CERTIFY; `used` as for parsePublic.
			Attest parseAttest(std::string_view data, size_t* used = nullptr);

			// Finds a TPMS_ATTEST (certify) inside a blob: {offset, length}.
			std::optional<std::pair<size_t, size_t>> findAttest(const std::string& blob);

			struct Signature
			{
				uint16_t alg = 0, hash = 0;
				std::string data;  // ECDSA: DER; RSASSA/RSAPSS: raw signature bytes
			};
			// Parses a TPMT_SIGNATURE (ECDSA / RSASSA / RSAPSS); `used` as above.
			Signature parseSignature(std::string_view data, size_t* used = nullptr);
			// Finds a TPMT_SIGNATURE in blob[from, from+window): {offset, length}.
			std::optional<std::pair<size_t, size_t>> findSignature(const std::string& blob, size_t from, size_t window);

			// Verifies `sig` over `msg` with the attestation key `akSpki` (SHA-256, or SHA-1 for RSA AKs).
			bool verifySignature(const std::string& akSpki, const Signature& sig, const std::string& msg);
		}
	}
}
