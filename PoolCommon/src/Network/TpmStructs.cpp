#include "CommonLib/Network/TpmStructs.h"

#include "CommonLib/Network/CertificateManager.h"
#include "CommonLib/Network/DeviceKey.h"
#include "CommonLib/Network/Wire.h"

#include <openssl/evp.h>
#include <openssl/err.h>
#include <openssl/rsa.h>

#include <stdexcept>

namespace CommonLib
{
	namespace Network
	{
		namespace tpm
		{
			using namespace devkey;

			Public parsePublic(std::string_view data, size_t* used)
			{
				WireReader r(data);
				Public p;
				p.type = r.u16();
				if (r.u16() != ALG_SHA256)
					throw std::runtime_error("TPM object name algorithm is not SHA-256");
				p.attrs = r.u32();
				r.raw(r.u16());  // authPolicy
				if (p.type == ALG_ECC) {
					if (const uint16_t sym = r.u16(); sym != ALG_NULL) { r.u16(); r.u16(); }  // TPMT_SYM_DEF_OBJECT
					if (r.u16() != ALG_NULL) r.u16();                                          // TPMT_ECC_SCHEME (+ hash)
					if (r.u16() != ECC_NIST_P256)
						throw std::runtime_error("TPM ECC key is not on P-256");
					if (r.u16() != ALG_NULL) r.u16();                                          // KDF scheme
					p.x = r.raw(r.u16());
					p.y = r.raw(r.u16());
					p.spki = p256PointToSpki(p.x, p.y);
				} else if (p.type == ALG_RSA) {
					if (const uint16_t sym = r.u16(); sym != ALG_NULL) { r.u16(); r.u16(); }
					if (const uint16_t sch = r.u16(); sch != ALG_NULL) { p.schemeAlg = sch; p.schemeHash = r.u16(); }  // TPMT_RSA_SCHEME (+ hash)
					if (r.u16() != 2048)
						throw std::runtime_error("TPM RSA key is not 2048 bits");
					uint32_t e = r.u32();
					if (e == 0)
						e = 65537;  // TPM encoding of the default exponent
					p.n = r.raw(r.u16());
					if (p.n.size() != 256)
						throw std::runtime_error("unexpected RSA modulus size");
					p.spki = rsaToSpki(p.n, WireWriter().u32(e).take());
				} else {
					throw std::runtime_error("unsupported TPM key type");
				}
				const size_t consumed = data.size() - r.remaining();
				if (used)
					*used = consumed;
				else if (r.remaining() != 0)
					throw std::runtime_error("trailing data after TPMT_PUBLIC");
				p.raw = std::string(data.substr(0, consumed));
				p.name = WireWriter().u16(ALG_SHA256).raw(sha256(p.raw)).take();
				return p;
			}

			Public parse2bPublic(const std::string& tpm2b)
			{
				WireReader r(tpm2b);
				const std::string raw = r.raw(r.u16());
				r.expectEnd();
				return parsePublic(raw);
			}

			std::string makeRsaEkTpm2bPublic(const std::string& modulus)
			{
				// TCG EK Credential Profile, RSA 2048 "low range" template.
				static const unsigned char policy[32] = { 0x83, 0x71, 0x97, 0x67, 0x44, 0x84, 0xb3, 0xf8, 0x1a, 0x90, 0xcc, 0x8d, 0x46, 0xa5, 0xd7, 0x24,
					0xfd, 0x52, 0xd7, 0x6e, 0x06, 0x52, 0x0b, 0x64, 0xf2, 0xa1, 0xda, 0x1b, 0x33, 0x14, 0x69, 0xaa };
				if (modulus.size() != 256)
					throw std::runtime_error("EK is not RSA-2048");
				WireWriter w;
				w.u16(ALG_RSA).u16(ALG_SHA256).u32(0x000300B2).u16(32).raw(std::string(reinterpret_cast<const char*>(policy), 32));
				w.u16(0x0006).u16(128).u16(0x0043);  // AES-128-CFB
				w.u16(ALG_NULL);                       // scheme
				w.u16(2048).u32(0);                    // keyBits, default exponent
				w.u16(256).raw(modulus);
				const std::string pub = w.take();
				return WireWriter().u16(static_cast<uint16_t>(pub.size())).raw(pub).take();
			}

			std::optional<Public> findPublic(const std::string& blob, const std::string& wantSpki)
			{
				for (size_t i = 0; i + 4 <= blob.size(); ++i) {
					const uint8_t t0 = static_cast<uint8_t>(blob[i]), t1 = static_cast<uint8_t>(blob[i + 1]);
					const bool typeOk = (t0 == 0x00 && (t1 == 0x01 || t1 == 0x23));
					if (!typeOk || static_cast<uint8_t>(blob[i + 2]) != 0x00 || static_cast<uint8_t>(blob[i + 3]) != 0x0B)
						continue;
					try {
						size_t used = 0;
						Public p = parsePublic(std::string_view(blob).substr(i), &used);
						if (p.spki == wantSpki)
							return p;
					} catch (const std::exception&) {
					}
				}
				return std::nullopt;
			}

			Attest parseAttest(std::string_view data, size_t* used)
			{
				WireReader r(data);
				if (r.u32() != GENERATED_MAGIC || r.u16() != ST_ATTEST_CERTIFY)
					throw std::runtime_error("not a TPM certify structure");
				r.raw(r.u16());  // qualifiedSigner
				Attest a;
				a.extraData = r.raw(r.u16());
				r.raw(8 + 4 + 4 + 1);  // clockInfo
				r.raw(8);              // firmwareVersion
				a.certifiedName = r.raw(r.u16());
				r.raw(r.u16());  // qualifiedName
				const size_t consumed = data.size() - r.remaining();
				if (used)
					*used = consumed;
				else if (r.remaining() != 0)
					throw std::runtime_error("trailing data after TPMS_ATTEST");
				return a;
			}

			std::optional<std::pair<size_t, size_t>> findAttest(const std::string& blob)
			{
				static const char magic[6] = { char(0xFF), 0x54, 0x43, 0x47, char(0x80), 0x17 };
				for (size_t i = blob.find(std::string(magic, 6)); i != std::string::npos; i = blob.find(std::string(magic, 6), i + 1)) {
					try {
						size_t used = 0;
						parseAttest(std::string_view(blob).substr(i), &used);
						return std::make_pair(i, used);
					} catch (const std::exception&) {
					}
				}
				return std::nullopt;
			}

			Signature parseSignature(std::string_view data, size_t* used)
			{
				WireReader r(data);
				Signature s;
				s.alg = r.u16();
				s.hash = r.u16();
				// SHA-1 is only accepted for RSA attestation keys whose own (restricted) scheme is SHA-1:
				// Windows PCP creates its AIKs that way. DeviceRegistry::finish pins it to the AK scheme.
				if (s.hash != ALG_SHA256 && s.hash != ALG_SHA1)
					throw std::runtime_error("unsupported signature hash (only SHA-256 / SHA-1)");
				if (s.alg == ALG_ECDSA) {
					const std::string rr = r.raw(r.u16()), ss = r.raw(r.u16());
					s.data = ecdsaRawToDer(rr, ss);
				} else if (s.alg == ALG_RSASSA || s.alg == ALG_RSAPSS) {
					s.data = r.raw(r.u16());
				} else {
					throw std::runtime_error("unsupported signature algorithm");
				}
				const size_t consumed = data.size() - r.remaining();
				if (used)
					*used = consumed;
				else if (r.remaining() != 0)
					throw std::runtime_error("trailing data after TPMT_SIGNATURE");
				return s;
			}

			std::optional<std::pair<size_t, size_t>> findSignature(const std::string& blob, size_t from, size_t window)
			{
				for (size_t i = from; i < blob.size() && i < from + window; ++i) {
					try {
						size_t used = 0;
						parseSignature(std::string_view(blob).substr(i), &used);
						return std::make_pair(i, used);
					} catch (const std::exception&) {
					}
				}
				return std::nullopt;
			}

			bool verifySignature(const std::string& akSpki, const Signature& sig, const std::string& msg)
			{
				const unsigned char* sp = reinterpret_cast<const unsigned char*>(akSpki.data());
				PKey key(d2i_PUBKEY(nullptr, &sp, static_cast<long>(akSpki.size())));
				if (!key)
					return false;
				const bool isRsa = EVP_PKEY_is_a(key.get(), "RSA") == 1;
				if ((sig.alg == ALG_ECDSA) == isRsa)  // key type must match the signature algorithm
					return false;
				std::unique_ptr<EVP_MD_CTX, D<EVP_MD_CTX_free>> md(EVP_MD_CTX_new());
				EVP_PKEY_CTX* pctx = nullptr;
				bool ok = md && EVP_DigestVerifyInit(md.get(), &pctx, sig.hash == ALG_SHA1 ? EVP_sha1() : EVP_sha256(), nullptr, key.get()) == 1;
				if (ok && sig.alg == ALG_RSAPSS)
					ok = EVP_PKEY_CTX_set_rsa_padding(pctx, RSA_PKCS1_PSS_PADDING) > 0 &&
					     EVP_PKEY_CTX_set_rsa_pss_saltlen(pctx, RSA_PSS_SALTLEN_AUTO) > 0;
				ok = ok && EVP_DigestVerify(md.get(), reinterpret_cast<const unsigned char*>(sig.data.data()), sig.data.size(),
					                   reinterpret_cast<const unsigned char*>(msg.data()), msg.size()) == 1;
				ERR_clear_error();
				return ok;
			}
		}
	}
}
