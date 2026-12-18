// TPM 2.0 device key for Windows 11, via CNG and the "Microsoft Platform Crypto Provider" (PCP).
// Link: ncrypt.lib bcrypt.lib
//
// The device key is an ECDSA P-256 key created inside the TPM and non-exportable.
//
// Attestation (so the server can prove the key is in a genuine TPM, exactly like on Linux):
//   * EK     : RSA-2048 endorsement key public (+ EK certificate from NV) read from the provider.
//   * AIK    : an RSA-2048 PCP "identity key" (a TPM restricted signing key) created by us.
//   * Activation: the server wraps a secret to {EK, AIK name} (TPM2_MakeCredential); the TPM
//     releases it only if EK and AIK are in the same chip (PCP_TPM12_IDACTIVATION property).
//   * Key attestation: NCryptCreateClaim makes the AIK sign a TPM2_Certify structure of the
//     device key over the server's nonce.
// All the evidence is standard TPM 2.0 structures, verified by the same DeviceRegistry code as on
// Linux. The PCP calls return Windows-specific wrappers whose layout is not guaranteed by this
// code, so structures are located BY CONTENT (tpm::findPublic / findAttest / findSignature) and
// cross-checked against keys we know before anything is sent; the server re-verifies everything,
// so a wrong guess here can only make enrollment fail (and say why), never weaken it.
// Set FLEET_ATTEST_DEBUG=1 to log the raw blobs' headers if attestation fails on a given machine.
//
// If attestation cannot be produced the client enrolls WITHOUT evidence; the server then records
// the key as TrustLevel::Unattested (and refuses it if a minimum trust is configured).
#if defined(_WIN32)

#include "CommonLib/Logging.h"
#include "CommonLib/Network/DeviceKey.h"
#include "CommonLib/Network/TpmStructs.h"
#include "CommonLib/Network/Wire.h"
#include "CommonLib/Privileges.h"

#define NOMINMAX
#include <windows.h>
#include <bcrypt.h>
#include <ncrypt.h>
#include <tbs.h>

#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

#ifndef NCRYPT_CLAIM_AUTHORITY_AND_SUBJECT
#define NCRYPT_CLAIM_AUTHORITY_AND_SUBJECT 0x00000003  // documented values (older SDK headers lack them)
#endif
#ifndef NCRYPT_CLAIM_PLATFORM
#define NCRYPT_CLAIM_PLATFORM 0x00010000
#endif

namespace CommonLib
{
	namespace Network
	{
		namespace
		{
			// Property names and values of the Platform Crypto Provider (stable, documented strings).
			constexpr const wchar_t* kPropEkPub = L"PCP_EKPUB";
			constexpr const wchar_t* kPropEkNvCert = L"PCP_EKNVCERT";
			constexpr const wchar_t* kPropRsaEkNvCert = L"PCP_RSA_EKNVCERT";
			constexpr const wchar_t* kPropUsagePolicy = L"PCP_KEY_USAGE_POLICY";
			constexpr const wchar_t* kPropIdBinding = L"PCP_TPM12_IDBINDING";
			constexpr const wchar_t* kPropIdActivation = L"PCP_TPM12_IDACTIVATION";
			constexpr DWORD kUsageSignature = 0x1;
			constexpr DWORD kUsageIdentity = 0x8;

			std::string hexOf(SECURITY_STATUS s)
			{
				char b[16];
				std::snprintf(b, sizeof b, "0x%08lX", static_cast<unsigned long>(s));
				return b;
			}
			// 0x8028xxxx values are TPM response codes passed through by Windows (TPM 2.0 "format one" codes).
			std::string describe(SECURITY_STATUS s)
			{
				std::string out = hexOf(s);
				if ((static_cast<unsigned long>(s) & 0xFFFFF000UL) == 0x80280000UL) {
					switch (static_cast<unsigned long>(s) & 0xFFFUL) {
					case 0x084: out += " = TPM_RC_VALUE (rejected value; for credential activation Windows returns this when the process is NOT elevated - EK use needs administrator rights)"; break;
					case 0x095: out += " = TPM_RC_SIZE (a structure had the wrong size)"; break;
					case 0x08E: case 0x98E: out += " = TPM_RC_AUTH_FAIL (authorization failed)"; break;
					case 0x09D: out += " = TPM_RC_POLICY_FAIL"; break;
					case 0x09F: out += " = TPM_RC_INTEGRITY (credential does not match this EK/AIK name)"; break;
					case 0x400: out += " = command blocked by Windows (TBS policy)"; break;
					default: break;
					}
				}
				return out;
			}
			void check(SECURITY_STATUS s, const char* what)
			{
				if (s != ERROR_SUCCESS)
					throw std::runtime_error(std::string("CNG/TPM: ") + what + " failed (" + describe(s) + ")");
			}
			bool debug() { static const bool d = std::getenv("FLEET_ATTEST_DEBUG") != nullptr; return d; }
			void dump(const char* what, const std::string& b)
			{
				if (debug())
					loginfo("[attest-debug] {} ({} bytes): {}", std::string(what), std::to_string(b.size()), devkey::toHex(b.substr(0, 2048)));
			}

			std::string getProp(NCRYPT_HANDLE h, LPCWSTR name)
			{
				DWORD cb = 0;
				check(NCryptGetProperty(h, name, nullptr, 0, &cb, 0), "read property");
				std::string out(cb, '\0');
				check(NCryptGetProperty(h, name, reinterpret_cast<PBYTE>(out.data()), cb, &cb, 0), "read property");
				out.resize(cb);
				return out;
			}
			// Single-pass read into a preallocated buffer. Needed for PCP_TPM12_IDACTIVATION: reading that
			// property EXECUTES TPM2_ActivateCredential, so a size query (null buffer) would fail with
			// TPM_E_COMMAND_SIZE or consume the one-shot activation.
			std::string getPropFixed(NCRYPT_HANDLE h, LPCWSTR name, DWORD maxSize = 256)
			{
				std::string out(maxSize, '\0');
				DWORD cb = 0;
				check(NCryptGetProperty(h, name, reinterpret_cast<PBYTE>(out.data()), maxSize, &cb, 0), "read property");
				if (cb > maxSize)
					throw std::runtime_error("CNG/TPM: property larger than buffer");
				out.resize(cb);
				return out;
			}
			void setProp(NCRYPT_HANDLE h, LPCWSTR name, const void* data, DWORD len, DWORD flags = 0)
			{
				check(NCryptSetProperty(h, name, reinterpret_cast<PBYTE>(const_cast<void*>(data)), len, flags), "set property");
			}
			std::string exportBlob(NCRYPT_KEY_HANDLE k, LPCWSTR type)
			{
				DWORD cb = 0;
				check(NCryptExportKey(k, 0, type, nullptr, nullptr, 0, &cb, 0), "export key");
				std::string out(cb, '\0');
				check(NCryptExportKey(k, 0, type, nullptr, reinterpret_cast<PBYTE>(out.data()), cb, &cb, 0), "export key");
				out.resize(cb);
				return out;
			}

			// BCRYPT_RSAKEY_BLOB (public): header, exponent, modulus (big endian).
			bool parseRsaBlob(const std::string& b, std::string& n, std::string& e)
			{
				if (b.size() < sizeof(BCRYPT_RSAKEY_BLOB))
					return false;
				const auto* h = reinterpret_cast<const BCRYPT_RSAKEY_BLOB*>(b.data());
				if (h->Magic != BCRYPT_RSAPUBLIC_MAGIC || b.size() < sizeof(BCRYPT_RSAKEY_BLOB) + h->cbPublicExp + h->cbModulus)
					return false;
				e = b.substr(sizeof(BCRYPT_RSAKEY_BLOB), h->cbPublicExp);
				n = b.substr(sizeof(BCRYPT_RSAKEY_BLOB) + h->cbPublicExp, h->cbModulus);
				return true;
			}
			std::string rsaSpkiOf(NCRYPT_KEY_HANDLE k)
			{
				std::string n, e;
				if (!parseRsaBlob(exportBlob(k, BCRYPT_RSAPUBLIC_BLOB), n, e))
					throw std::runtime_error("unexpected RSA key blob");
				return devkey::rsaToSpki(n, e);
			}
		}  // namespace

		class TpmDeviceKeyWin : public IDeviceKey
		{
		public:
			TpmDeviceKeyWin(const std::wstring& keyName, bool create) : aikName_(keyName + L"-aik")
			{
				try {
					check(NCryptOpenStorageProvider(&prov_, MS_PLATFORM_CRYPTO_PROVIDER, 0), "open Platform Crypto Provider (no TPM?)");
					SECURITY_STATUS s = NCryptOpenKey(prov_, &key_, keyName.c_str(), 0, 0);
					if (s == NTE_BAD_KEYSET || s == NTE_NO_KEY) {
						if (!create)
							throw std::runtime_error("TPM device key not found");
						check(NCryptCreatePersistedKey(prov_, &key_, BCRYPT_ECDSA_P256_ALGORITHM, keyName.c_str(), 0, 0), "create key");
						DWORD usage = kUsageSignature;
						NCryptSetProperty(key_, kPropUsagePolicy, reinterpret_cast<PBYTE>(&usage), sizeof usage, 0);  // best effort
						check(NCryptFinalizeKey(key_, 0), "finalize key");
					} else {
						check(s, "open key");
					}
					// Refuse a key that could be exported.
					DWORD policy = 0, cb = 0;
					check(NCryptGetProperty(key_, NCRYPT_EXPORT_POLICY_PROPERTY, reinterpret_cast<PBYTE>(&policy), sizeof policy, &cb, 0), "read export policy");
					if (policy != 0)
						throw std::runtime_error("device key is exportable - refusing to use it");

					const std::string blob = exportBlob(key_, BCRYPT_ECCPUBLIC_BLOB);
					const auto* hdr = reinterpret_cast<const BCRYPT_ECCKEY_BLOB*>(blob.data());
					if (blob.size() < sizeof(BCRYPT_ECCKEY_BLOB) + 64 || hdr->dwMagic != BCRYPT_ECDSA_PUBLIC_P256_MAGIC || hdr->cbKey != 32)
						throw std::runtime_error("unexpected key type");
					spki_ = devkey::p256PointToSpki(blob.substr(sizeof(BCRYPT_ECCKEY_BLOB), 32), blob.substr(sizeof(BCRYPT_ECCKEY_BLOB) + 32, 32));
				} catch (...) {
					cleanup();
					throw;
				}
			}
			~TpmDeviceKeyWin() override { cleanup(); }

			DeviceKeyKind kind() const override { return DeviceKeyKind::TpmWindows; }
			void setEnrollmentBinding(const std::string& pq) override { binding_ = pq; }
			std::string publicKeyDer() const override { return spki_; }

			std::string sign(const std::string& msg) const override
			{
				const std::string h = devkey::sha256(msg);
				DWORD cb = 0;
				check(NCryptSignHash(key_, nullptr, reinterpret_cast<PBYTE>(const_cast<char*>(h.data())), static_cast<DWORD>(h.size()), nullptr, 0, &cb, 0), "sign");
				std::string raw(cb, '\0');
				check(NCryptSignHash(key_, nullptr, reinterpret_cast<PBYTE>(const_cast<char*>(h.data())), static_cast<DWORD>(h.size()),
					      reinterpret_cast<PBYTE>(raw.data()), cb, &cb, 0), "sign");
				if (cb != 64)
					throw std::runtime_error("unexpected signature size");
				return devkey::ecdsaRawToDer(raw.substr(0, 32), raw.substr(32, 32));  // CNG returns r||s
			}

			// ---- enrollment ------------------------------------------------------------------
			void disableAttestation() override { noAttest_ = true; attested_ = false; }

			std::string enrollmentEvidence() override
			{
				if (noAttest_)
					return {};
				// The Platform Crypto Provider only lets an elevated process use the EK (credential
				// activation). From a normal process the TPM answers with a misleading TPM_RC_VALUE.
				if (!CommonLib::Privileges::IsRunningElevated()) {
					logwarn("[devkey] TPM attestation needs an elevated (administrator) process on Windows - enrolling as UNATTESTED");
					return {};
				}
				try {
					return buildEvidence();
				} catch (const std::exception& e) {
					attested_ = false;
					logwarn("[devkey] TPM attestation unavailable, enrolling as UNATTESTED: {}", std::string(e.what()));
					return {};
				}
			}

			std::string answerChallenge(const std::string& challenge) override
			{
				if (!attested_ || challenge.empty())
					return {};
				WireReader r(challenge);
				const std::string idObject = r.blob(1024), secret = r.blob(512), nonce = r.blob(64);
				r.expectEnd();

				// 1. Credential activation: only a TPM holding both EK and AIK can release the secret.
				const std::string activation = WireWriter().u16(static_cast<uint16_t>(idObject.size())).raw(idObject)
				                                   .u16(static_cast<uint16_t>(secret.size())).raw(secret).take();
				dump("activation blob sent to the TPM", activation);
				std::string credential;
				try {
					setProp(aik_, kPropIdActivation, activation.data(), static_cast<DWORD>(activation.size()));
					credential = getPropFixed(aik_, kPropIdActivation);  // this is where the TPM executes TPM2_ActivateCredential
				} catch (const std::exception& e) {
					throw std::runtime_error(std::string("TPM credential activation was rejected by the TPM: ") + e.what());
				}
				dump("activation result", credential);
				// The result may be the bare 32-byte credential or a TPM2B_DIGEST (u16 size prefix).
				if (credential.size() == 34 && static_cast<uint8_t>(credential[0]) == 0x00 && static_cast<uint8_t>(credential[1]) == 0x20)
					credential.erase(0, 2);
				else if (credential.size() > 32)
					credential.resize(32);  // tolerate padding

				// 2. The AIK signs a TPM2_Certify of the device key over the server's nonce. NCryptCreateClaim is
				//    not usable for this: with a TPM key as subject it signs with a key of its own choosing, not
				//    with our (EK-activated) AIK. So the command goes straight to the TPM through the provider's TBS
				//    context, using the TPM handles PCP has loaded for the two keys.
				std::string attest, sigBlob;
				certifyDeviceKey(devkey::enrollmentQualifyingData(nonce, binding_), attest, sigBlob);
				// Sanity: it must certify OUR device key.
				if (tpm::parseAttest(attest).certifiedName != devPublic_.name)
					throw std::runtime_error("TPM certified a different key than the device key");

				return WireWriter().blob(credential).blob(attest).blob(sigBlob).take();
			}

		private:
			std::string buildEvidence()
			{
				// EK (RSA-2048) as a synthesized TCG-template TPM2B_PUBLIC, plus its certificate.
				const std::string ekBlob = getProp(prov_, kPropEkPub);
				dump("EK public", ekBlob);
				dump("EK public SHA-256 (compare with Get-TpmEndorsementKeyInfo)", devkey::sha256(ekBlob));
				std::string n, e, ekPub;
				if (parseRsaBlob(ekBlob, n, e)) {
					ekPub = tpm::makeRsaEkTpm2bPublic(n);
				} else {  // maybe already a TPM structure
					bool found = false;
					for (size_t i = 0; i + 4 <= ekBlob.size() && !found; ++i) {
						try {
							size_t used = 0;
							auto p = tpm::parsePublic(std::string_view(ekBlob).substr(i), &used);
							if (p.type == tpm::ALG_RSA) {
								ekPub = tpm::makeRsaEkTpm2bPublic(p.n);
								found = true;
							}
						} catch (const std::exception&) {
						}
					}
					if (!found)
						throw std::runtime_error("cannot interpret the EK public key");
				}
				std::string ekCert;
				for (LPCWSTR prop : { kPropRsaEkNvCert, kPropEkNvCert }) {
					try {
						ekCert = getProp(prov_, prop);
						if (!ekCert.empty())
							break;
					} catch (const std::exception&) {
					}
				}
				dump("EK certificate", ekCert);

				// AIK (RSA-2048 identity key) and its TPMT_PUBLIC.
				openAik();
				const std::string akSpki = rsaSpkiOf(aik_);
				std::string akPublic;
				{
					std::vector<std::string> sources;
					try { sources.push_back(getProp(aik_, kPropIdBinding)); } catch (const std::exception&) {}
					try { sources.push_back(exportBlob(aik_, BCRYPT_OPAQUE_KEY_BLOB)); } catch (const std::exception&) {}
					for (const auto& b : sources) {
						dump("AIK source blob", b);
						if (auto p = tpm::findPublic(b, akSpki)) {
							akPublic_ = *p;
							akPublic = WireWriter().u16(static_cast<uint16_t>(p->raw.size())).raw(p->raw).take();
							break;
						}
					}
					if (akPublic.empty())
						throw std::runtime_error("cannot locate the AIK's TPM public area");
				}

				// Device key TPMT_PUBLIC: from the opaque key blob, else from a throw-away claim.
				std::string devPub;
				{
					std::vector<std::string> sources;
					try { sources.push_back(exportBlob(key_, BCRYPT_OPAQUE_KEY_BLOB)); } catch (const std::exception&) {}
					try { sources.push_back(createClaim(NCRYPT_CLAIM_AUTHORITY_AND_SUBJECT, std::string(32, '\0'))); } catch (const std::exception&) {}
					for (const auto& b : sources) {
						dump("device key source blob", b);
						if (auto p = tpm::findPublic(b, spki_)) {
							devPublic_ = *p;
							devPub = WireWriter().u16(static_cast<uint16_t>(p->raw.size())).raw(p->raw).take();
							break;
						}
					}
					if (devPub.empty())
						throw std::runtime_error("cannot locate the device key's TPM public area");
				}
				attested_ = true;
				return WireWriter().blob(ekPub).blob(ekCert).blob(akPublic).blob(devPub).take();
			}

			void openAik()
			{
				if (aik_)
					return;
				SECURITY_STATUS s = NCryptOpenKey(prov_, &aik_, aikName_.c_str(), 0, 0);
				if (s == NTE_BAD_KEYSET || s == NTE_NO_KEY) {
					check(NCryptCreatePersistedKey(prov_, &aik_, BCRYPT_RSA_ALGORITHM, aikName_.c_str(), 0, 0), "create AIK");
					DWORD usage = kUsageIdentity, bits = 2048;
					setProp(aik_, kPropUsagePolicy, &usage, sizeof usage);
					setProp(aik_, NCRYPT_LENGTH_PROPERTY, &bits, sizeof bits);
					check(NCryptFinalizeKey(aik_, 0), "finalize AIK");
				} else {
					check(s, "open AIK");
				}
			}

			// TPM2_Certify(objectHandle = device key, signHandle = AIK) sent through PCP's TBS context.
			// Both keys use password authorisation with an empty value (PCP keys are created that way).
			void certifyDeviceKey(const std::string& qualifying, std::string& attest, std::string& signature)
			{
				openAik();
				auto handleOf = [](NCRYPT_HANDLE h) {
					const std::string v = getProp(h, L"PCP_PLATFORMHANDLE");
					if (v.size() < 4)
						throw std::runtime_error("PCP did not return a TPM handle");
					uint32_t x = 0;
					std::memcpy(&x, v.data(), 4);
					return x;
				};
				const std::string ctxBytes = getProp(prov_, L"PCP_PLATFORMHANDLE");  // the provider's TBS context
				TBS_HCONTEXT ctx = 0;
				if (ctxBytes.size() < sizeof ctx)
					throw std::runtime_error("PCP did not return a TBS context");
				std::memcpy(&ctx, ctxBytes.data(), sizeof ctx);
				const uint32_t dev = handleOf(key_), aik = handleOf(aik_);

				constexpr uint32_t kRsPw = 0x40000009, kCcCertify = 0x00000148;
				WireWriter body;
				body.u32(dev).u32(aik);
				body.u32(2 * 9);  // authorization area: two empty password sessions
				for (int i = 0; i < 2; ++i)
					body.u32(kRsPw).u16(0).u8(0).u16(0);
				body.u16(static_cast<uint16_t>(qualifying.size())).raw(qualifying);
				body.u16(tpm::ALG_NULL);  // inScheme: use the AIK's own scheme
				const std::string cmd = WireWriter().u16(0x8002).u32(static_cast<uint32_t>(10 + body.str().size())).u32(kCcCertify).raw(body.str()).take();

				std::string rsp(4096, '\0');
				UINT32 rspLen = static_cast<UINT32>(rsp.size());
				const TBS_RESULT tr = Tbsip_Submit_Command(ctx, TBS_COMMAND_LOCALITY_ZERO, TBS_COMMAND_PRIORITY_NORMAL,
					reinterpret_cast<const BYTE*>(cmd.data()), static_cast<UINT32>(cmd.size()), reinterpret_cast<PBYTE>(rsp.data()), &rspLen);
				if (tr != TBS_SUCCESS)
					throw std::runtime_error("TBS submit failed (" + hexOf(static_cast<SECURITY_STATUS>(tr)) + ")");
				rsp.resize(rspLen);
				dump("TPM2_Certify response", rsp);

				WireReader r(rsp);
				const uint16_t tag = r.u16();
				r.u32();  // total size
				const uint32_t rc = r.u32();
				if (rc != 0)
					throw std::runtime_error("TPM2_Certify failed (" + describe(static_cast<SECURITY_STATUS>(0x80280000UL | rc)) + ")");
				if (tag != 0x8002)
					throw std::runtime_error("unexpected TPM response tag");
				const uint32_t paramSize = r.u32();
				const std::string params = r.raw(paramSize);
				WireReader pr(params);
				attest = pr.raw(pr.u16());
				signature = pr.raw(pr.remaining());  // TPMT_SIGNATURE
			}

			std::string createClaim(DWORD claimType, const std::string& nonce)
			{
#if defined(NCRYPTBUFFER_CLAIM_KEYATTESTATION_NONCE)
				NCryptBuffer buf;
				buf.cbBuffer = static_cast<ULONG>(nonce.size());
				buf.BufferType = NCRYPTBUFFER_CLAIM_KEYATTESTATION_NONCE;
				buf.pvBuffer = const_cast<char*>(nonce.data());
				NCryptBufferDesc desc;
				desc.ulVersion = NCRYPTBUFFER_VERSION;
				desc.cBuffers = 1;
				desc.pBuffers = &buf;
				openAik();
				DWORD cb = 0;
				check(NCryptCreateClaim(key_, aik_, claimType, &desc, nullptr, 0, &cb, 0), "create key attestation claim");
				std::string out(cb, '\0');
				check(NCryptCreateClaim(key_, aik_, claimType, &desc, reinterpret_cast<PBYTE>(out.data()), cb, &cb, 0), "create key attestation claim");
				out.resize(cb);
				return out;
#else
				(void)claimType; (void)nonce;
				throw std::runtime_error("this Windows SDK does not provide NCryptCreateClaim key attestation");
#endif
			}

			void cleanup()
			{
				if (aik_) NCryptFreeObject(aik_);
				if (key_) NCryptFreeObject(key_);
				if (prov_) NCryptFreeObject(prov_);
				aik_ = key_ = 0;
				prov_ = 0;
			}

			std::wstring aikName_;
			NCRYPT_PROV_HANDLE prov_ = 0;
			NCRYPT_KEY_HANDLE key_ = 0, aik_ = 0;
			std::string spki_, binding_;
			tpm::Public devPublic_, akPublic_;
			bool attested_ = false, noAttest_ = false;
		};

		std::unique_ptr<IDeviceKey> openTpmDeviceKey(const std::filesystem::path& dir, bool create)
		{
			// One TPM key per data directory.
			const std::string id = devkey::toHex(devkey::sha256(std::filesystem::absolute(dir).string())).substr(0, 16);
			const std::wstring name = L"FleetDevice-" + std::wstring(id.begin(), id.end());
			return std::make_unique<TpmDeviceKeyWin>(name, create);
		}
	}
}
#endif
