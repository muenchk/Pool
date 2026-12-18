// TPM 2.0 device key for Linux, on tpm2-tss (ESAPI).
// Build with -DFLEET_WITH_TPM2_TSS and link: tss2-esys tss2-mu tss2-tctildr tss2-rc.
//
// Layout: SRK (ECC P-256, owner hierarchy, re-created deterministically on every start)
//           |- AK         restricted signing key, used only to certify the device key
//           `- device key unrestricted signing key (ECDSA P-256), non-duplicable
// Only the TPM-wrapped blobs of AK/device key are stored on disk (device_tpm.bin): they are
// useless on any other TPM, which is exactly what makes the identity non-copyable.
//
// Environment: FLEET_TPM_TCTI (TCTI config, default = tss2 default search, e.g. "device:/dev/tpmrm0"),
//              FLEET_TPM_OWNER_AUTH / FLEET_TPM_ENDORSEMENT_AUTH (if the hierarchies have passwords).
#if defined(FLEET_WITH_TPM2_TSS) && !defined(_WIN32)

#include "CommonLib/Network/DeviceKey.h"
#include "CommonLib/Network/FileUtil.h"
#include "CommonLib/Network/Wire.h"

#include <tss2/tss2_esys.h>
#include <tss2/tss2_mu.h>
#include <tss2/tss2_rc.h>
#include <tss2/tss2_tctildr.h>

#include <cstdlib>
#include <cstring>
#include <stdexcept>

namespace CommonLib
{
	namespace Network
	{
		namespace
		{
			void check(TSS2_RC rc, const char* what)
			{
				if (rc != TSS2_RC_SUCCESS)
					throw std::runtime_error(std::string("TPM: ") + what + " failed: " + Tss2_RC_Decode(rc));
			}

			template <class T>
			struct EsysDel { void operator()(T* p) const { Esys_Free(p); } };
			template <class T>
			using EsysPtr = std::unique_ptr<T, EsysDel<T>>;
			template <class T>
			EsysPtr<T> own(T* p) { return EsysPtr<T>(p); }

			constexpr uint32_t kEkCertNvEccP256 = 0x01C0000A;  // TCG EK credential profile, ECC NIST P-256

			// SHA-256 PolicySecret(RH_ENDORSEMENT): the standard EK authPolicy.
			const uint8_t kEkPolicy[32] = { 0x83, 0x71, 0x97, 0x67, 0x44, 0x84, 0xb3, 0xf8, 0x1a, 0x90, 0xcc, 0x8d, 0x46, 0xa5, 0xd7, 0x24,
				0xfd, 0x52, 0xd7, 0x6e, 0x06, 0x52, 0x0b, 0x64, 0xf2, 0xa1, 0xda, 0x1b, 0x33, 0x14, 0x69, 0xaa };

			// TPMA_OBJECT bits
			constexpr uint32_t FIXEDTPM = 0x2, FIXEDPARENT = 0x10, SENSITIVEDATAORIGIN = 0x20, USERWITHAUTH = 0x40,
			                   ADMINWITHPOLICY = 0x80, NODA = 0x400, RESTRICTED = 0x10000, DECRYPT = 0x20000, SIGN = 0x40000;

			TPM2B_PUBLIC eccTemplate(uint32_t attrs)
			{
				TPM2B_PUBLIC t;
				std::memset(&t, 0, sizeof t);
				t.publicArea.type = TPM2_ALG_ECC;
				t.publicArea.nameAlg = TPM2_ALG_SHA256;
				t.publicArea.objectAttributes = attrs;
				t.publicArea.parameters.eccDetail.symmetric.algorithm = TPM2_ALG_NULL;
				t.publicArea.parameters.eccDetail.scheme.scheme = TPM2_ALG_NULL;
				t.publicArea.parameters.eccDetail.curveID = TPM2_ECC_NIST_P256;
				t.publicArea.parameters.eccDetail.kdf.scheme = TPM2_ALG_NULL;
				return t;
			}

			std::string marshalPublic(const TPM2B_PUBLIC& p)  // u16 size || TPMT_PUBLIC
			{
				uint8_t buf[sizeof(TPM2B_PUBLIC)];
				size_t off = 0;
				check(Tss2_MU_TPM2B_PUBLIC_Marshal(&p, buf, sizeof buf, &off), "marshal public");
				return std::string(reinterpret_cast<char*>(buf), off);
			}
			std::string marshalPrivate(const TPM2B_PRIVATE& p)
			{
				uint8_t buf[sizeof(TPM2B_PRIVATE)];
				size_t off = 0;
				check(Tss2_MU_TPM2B_PRIVATE_Marshal(&p, buf, sizeof buf, &off), "marshal private");
				return std::string(reinterpret_cast<char*>(buf), off);
			}

			std::string coord(const TPM2B_ECC_PARAMETER& c) { return std::string(reinterpret_cast<const char*>(c.buffer), c.size); }
		}  // namespace

		class TpmDeviceKey : public IDeviceKey
		{
		public:
			TpmDeviceKey(const std::filesystem::path& file, bool create) : file_(file)
			{
				try {
					connect();
					if (create)
						generate();
					else
						loadFromFile();
					dev_ = loadChild(devChild_);  // the only object kept loaded (raw TPMs have ~3 slots)
					spki_ = devkey::p256PointToSpki(coord(devChild_.pub.publicArea.unique.ecc.x), coord(devChild_.pub.publicArea.unique.ecc.y));
				} catch (...) {
					cleanup();
					throw;
				}
			}
			~TpmDeviceKey() override { cleanup(); }

			DeviceKeyKind kind() const override { return DeviceKeyKind::TpmLinux; }
			void setEnrollmentBinding(const std::string& pq) override { binding_ = pq; }
			std::string publicKeyDer() const override { return spki_; }

			std::string sign(const std::string& msg) const override
			{
				std::lock_guard<std::mutex> lock(mu_);
				const std::string h = devkey::sha256(msg);
				TPM2B_DIGEST digest;
				digest.size = static_cast<UINT16>(h.size());
				std::memcpy(digest.buffer, h.data(), h.size());
				TPMT_SIG_SCHEME scheme;
				std::memset(&scheme, 0, sizeof scheme);
				scheme.scheme = TPM2_ALG_ECDSA;
				scheme.details.ecdsa.hashAlg = TPM2_ALG_SHA256;
				TPMT_TK_HASHCHECK ticket;  // null ticket: allowed for unrestricted keys
				std::memset(&ticket, 0, sizeof ticket);
				ticket.tag = TPM2_ST_HASHCHECK;
				ticket.hierarchy = TPM2_RH_NULL;
				TPMT_SIGNATURE* sig = nullptr;
				check(Esys_Sign(esys_, dev_, ESYS_TR_PASSWORD, ESYS_TR_NONE, ESYS_TR_NONE, &digest, &scheme, &ticket, &sig), "Sign");
				auto g = own(sig);
				if (g->sigAlg != TPM2_ALG_ECDSA)
					throw std::runtime_error("TPM: unexpected signature algorithm");
				return devkey::ecdsaRawToDer(coord(g->signature.ecdsa.signatureR), coord(g->signature.ecdsa.signatureS));
			}

			// ---- enrollment ------------------------------------------------------------------
			std::string enrollmentEvidence() override
			{
				std::lock_guard<std::mutex> lock(mu_);
				TPM2B_PUBLIC ekPub{};
				ESYS_TR ek = createPrimary(ESYS_TR_RH_ENDORSEMENT, ekTemplate(), &ekPub);
				flush(ek);  // only the (deterministic) public part is needed here
				return WireWriter()
					.blob(marshalPublic(ekPub))
					.blob(readEkCert())
					.blob(marshalPublic(akChild_.pub))
					.blob(marshalPublic(devChild_.pub))
					.take();
			}

			std::string answerChallenge(const std::string& challenge) override
			{
				std::lock_guard<std::mutex> lock(mu_);
				WireReader r(challenge);
				const std::string idObject = r.blob(1024), secret = r.blob(512), nonce = r.blob(64);
				r.expectEnd();

				TPM2B_ID_OBJECT credBlob;
				TPM2B_ENCRYPTED_SECRET encSecret;
				if (idObject.size() > sizeof(credBlob.credential) || secret.size() > sizeof(encSecret.secret) || nonce.size() > sizeof(TPMU_HA))
					throw std::runtime_error("TPM: challenge too large");
				credBlob.size = static_cast<UINT16>(idObject.size());
				std::memcpy(credBlob.credential, idObject.data(), idObject.size());
				encSecret.size = static_cast<UINT16>(secret.size());
				std::memcpy(encSecret.secret, secret.data(), secret.size());

				ESYS_TR ak = loadChild(akChild_);
				struct Guard { TpmDeviceKey* self; ESYS_TR& h; ~Guard() { self->flush(h); } };
				ESYS_TR ek = ESYS_TR_NONE;
				Guard gAk{ this, ak }, gEk{ this, ek };

				// ActivateCredential: EK use needs a policy session (PolicySecret on the endorsement hierarchy)
				ek = createPrimary(ESYS_TR_RH_ENDORSEMENT, ekTemplate());
				ESYS_TR sess = ESYS_TR_NONE;
				TPMT_SYM_DEF sym;
				std::memset(&sym, 0, sizeof sym);
				sym.algorithm = TPM2_ALG_NULL;
				check(Esys_StartAuthSession(esys_, ESYS_TR_NONE, ESYS_TR_NONE, ESYS_TR_NONE, ESYS_TR_NONE, ESYS_TR_NONE, nullptr,
					      TPM2_SE_POLICY, &sym, TPM2_ALG_SHA256, &sess), "StartAuthSession");
				TPM2B_DIGEST* certInfo = nullptr;
				try {
					TPM2B_TIMEOUT* to = nullptr;
					TPMT_TK_AUTH* tk = nullptr;
					check(Esys_PolicySecret(esys_, ESYS_TR_RH_ENDORSEMENT, sess, ESYS_TR_PASSWORD, ESYS_TR_NONE, ESYS_TR_NONE,
						      nullptr, nullptr, nullptr, 0, &to, &tk), "PolicySecret");
					own(to);
					own(tk);
					check(Esys_ActivateCredential(esys_, ak, ek, ESYS_TR_PASSWORD, sess, ESYS_TR_NONE, &credBlob, &encSecret, &certInfo),
						"ActivateCredential");
				} catch (...) {
					Esys_FlushContext(esys_, sess);
					throw;
				}
				auto ci = own(certInfo);
				const std::string credential(reinterpret_cast<char*>(ci->buffer), ci->size);
				flush(ek);  // free the slot

				// Certify the device key with the AK, binding the server's nonce.
				// Qualifying data = SHA-256(nonce || SHA-256(PQ device public key)): the post-quantum key
				// becomes part of what the TPM attests.
				const std::string qd = devkey::enrollmentQualifyingData(nonce, binding_);
				TPM2B_DATA qualifying;
				qualifying.size = static_cast<UINT16>(qd.size());
				std::memcpy(qualifying.buffer, qd.data(), qd.size());
				TPMT_SIG_SCHEME inScheme;
				std::memset(&inScheme, 0, sizeof inScheme);
				inScheme.scheme = TPM2_ALG_NULL;  // use the AK's own scheme
				TPM2B_ATTEST* attest = nullptr;
				TPMT_SIGNATURE* sig = nullptr;
				check(Esys_Certify(esys_, dev_, ak, ESYS_TR_PASSWORD, ESYS_TR_PASSWORD, ESYS_TR_NONE, &qualifying, &inScheme, &attest, &sig),
					"Certify");
				auto a = own(attest);
				auto sg = own(sig);
				const std::string attestBytes(reinterpret_cast<char*>(a->attestationData), a->size);
				uint8_t sigBuf[sizeof(TPMT_SIGNATURE)];
				size_t sigOff = 0;
				check(Tss2_MU_TPMT_SIGNATURE_Marshal(sg.get(), sigBuf, sizeof sigBuf, &sigOff), "marshal signature");
				const std::string sigDer(reinterpret_cast<char*>(sigBuf), sigOff);  // TPMT_SIGNATURE as the TPM produced it
				return WireWriter().blob(credential).blob(attestBytes).blob(sigDer).take();
			}

		private:
			static TPM2B_PUBLIC srkTemplate()
			{
				TPM2B_PUBLIC t = eccTemplate(FIXEDTPM | FIXEDPARENT | SENSITIVEDATAORIGIN | USERWITHAUTH | NODA | RESTRICTED | DECRYPT);
				t.publicArea.parameters.eccDetail.symmetric.algorithm = TPM2_ALG_AES;
				t.publicArea.parameters.eccDetail.symmetric.keyBits.aes = 128;
				t.publicArea.parameters.eccDetail.symmetric.mode.aes = TPM2_ALG_CFB;
				return t;
			}
			static TPM2B_PUBLIC ekTemplate()
			{
				TPM2B_PUBLIC t = eccTemplate(FIXEDTPM | FIXEDPARENT | SENSITIVEDATAORIGIN | ADMINWITHPOLICY | RESTRICTED | DECRYPT);
				t.publicArea.authPolicy.size = sizeof kEkPolicy;
				std::memcpy(t.publicArea.authPolicy.buffer, kEkPolicy, sizeof kEkPolicy);
				t.publicArea.parameters.eccDetail.symmetric.algorithm = TPM2_ALG_AES;
				t.publicArea.parameters.eccDetail.symmetric.keyBits.aes = 128;
				t.publicArea.parameters.eccDetail.symmetric.mode.aes = TPM2_ALG_CFB;
				t.publicArea.unique.ecc.x.size = 32;  // TCG EK template: 32 zero bytes each
				t.publicArea.unique.ecc.y.size = 32;
				return t;
			}
			static TPM2B_PUBLIC akTemplate()
			{
				TPM2B_PUBLIC t = eccTemplate(FIXEDTPM | FIXEDPARENT | SENSITIVEDATAORIGIN | USERWITHAUTH | RESTRICTED | SIGN);
				t.publicArea.parameters.eccDetail.scheme.scheme = TPM2_ALG_ECDSA;
				t.publicArea.parameters.eccDetail.scheme.details.ecdsa.hashAlg = TPM2_ALG_SHA256;
				return t;
			}
			static TPM2B_PUBLIC deviceTemplate()
			{
				TPM2B_PUBLIC t = eccTemplate(FIXEDTPM | FIXEDPARENT | SENSITIVEDATAORIGIN | USERWITHAUTH | SIGN);
				// scheme stays NULL: the caller picks ECDSA/SHA-256 at signing time
				return t;
			}

			void connect()
			{
				const char* conf = std::getenv("FLEET_TPM_TCTI");
				check(Tss2_TctiLdr_Initialize(conf, &tcti_), "TCTI init (is a TPM / resource manager available?)");
				check(Esys_Initialize(&esys_, tcti_, nullptr), "Esys_Initialize");
				setAuth(ESYS_TR_RH_OWNER, "FLEET_TPM_OWNER_AUTH");
				setAuth(ESYS_TR_RH_ENDORSEMENT, "FLEET_TPM_ENDORSEMENT_AUTH");
			}

			void setAuth(ESYS_TR h, const char* envName)
			{
				const char* v = std::getenv(envName);
				if (!v)
					return;
				TPM2B_AUTH a;
				a.size = static_cast<UINT16>(std::min<size_t>(std::strlen(v), sizeof a.buffer));
				std::memcpy(a.buffer, v, a.size);
				check(Esys_TR_SetAuth(esys_, h, &a), "TR_SetAuth");
			}

			ESYS_TR createPrimary(ESYS_TR hierarchy, TPM2B_PUBLIC tmpl, TPM2B_PUBLIC* outPub = nullptr)
			{
				TPM2B_SENSITIVE_CREATE inSens;
				std::memset(&inSens, 0, sizeof inSens);
				TPM2B_DATA outside;
				outside.size = 0;
				TPML_PCR_SELECTION pcrs;
				std::memset(&pcrs, 0, sizeof pcrs);
				ESYS_TR h = ESYS_TR_NONE;
				TPM2B_PUBLIC* pub = nullptr;
				TPM2B_CREATION_DATA* cd = nullptr;
				TPM2B_DIGEST* ch = nullptr;
				TPMT_TK_CREATION* ct = nullptr;
				check(Esys_CreatePrimary(esys_, hierarchy, ESYS_TR_PASSWORD, ESYS_TR_NONE, ESYS_TR_NONE, &inSens, &tmpl, &outside, &pcrs,
					      &h, &pub, &cd, &ch, &ct), "CreatePrimary");
				auto p = own(pub);
				own(cd);
				own(ch);
				own(ct);
				if (outPub)
					*outPub = *p;
				return h;
			}

			struct Child
			{
				TPM2B_PUBLIC pub{};
				TPM2B_PRIVATE priv{};
			};
			Child createChild(ESYS_TR parent, TPM2B_PUBLIC tmpl)
			{
				TPM2B_SENSITIVE_CREATE inSens;
				std::memset(&inSens, 0, sizeof inSens);
				TPM2B_DATA outside;
				outside.size = 0;
				TPML_PCR_SELECTION pcrs;
				std::memset(&pcrs, 0, sizeof pcrs);
				TPM2B_PRIVATE* priv = nullptr;
				TPM2B_PUBLIC* pub = nullptr;
				TPM2B_CREATION_DATA* cd = nullptr;
				TPM2B_DIGEST* ch = nullptr;
				TPMT_TK_CREATION* ct = nullptr;
				check(Esys_Create(esys_, parent, ESYS_TR_PASSWORD, ESYS_TR_NONE, ESYS_TR_NONE, &inSens, &tmpl, &outside, &pcrs, &priv, &pub,
					      &cd, &ch, &ct), "Create");
				auto a = own(priv);
				auto b = own(pub);
				own(cd);
				own(ch);
				own(ct);
				Child c;
				c.priv = *a;
				c.pub = *b;
				return c;
			}

			// Loads a child under a transient SRK (re-created deterministically, flushed again).
			ESYS_TR loadChild(const Child& c)
			{
				ESYS_TR srk = createPrimary(ESYS_TR_RH_OWNER, srkTemplate());
				ESYS_TR h = ESYS_TR_NONE;
				const TSS2_RC rc = Esys_Load(esys_, srk, ESYS_TR_PASSWORD, ESYS_TR_NONE, ESYS_TR_NONE, &c.priv, &c.pub, &h);
				flush(srk);
				check(rc, "Load (key not loadable on this TPM?)");
				return h;
			}

			void generate()
			{
				ESYS_TR srk = createPrimary(ESYS_TR_RH_OWNER, srkTemplate());
				try {
					akChild_ = createChild(srk, akTemplate());
					devChild_ = createChild(srk, deviceTemplate());
				} catch (...) {
					flush(srk);
					throw;
				}
				flush(srk);
				writeFile(file_, WireWriter()
					.blob(marshalPrivate(akChild_.priv)).blob(marshalPublic(akChild_.pub))
					.blob(marshalPrivate(devChild_.priv)).blob(marshalPublic(devChild_.pub))
					.take(), 0600);
			}

			static void unmarshal(const std::string& priv, const std::string& pub, Child& out)
			{
				size_t off = 0;
				check(Tss2_MU_TPM2B_PRIVATE_Unmarshal(reinterpret_cast<const uint8_t*>(priv.data()), priv.size(), &off, &out.priv), "unmarshal private");
				off = 0;
				check(Tss2_MU_TPM2B_PUBLIC_Unmarshal(reinterpret_cast<const uint8_t*>(pub.data()), pub.size(), &off, &out.pub), "unmarshal public");
			}

			void loadFromFile()
			{
				const std::string data = readFile(file_);
				WireReader r(data);
				const std::string akPriv = r.blob(4096), akPub = r.blob(4096), devPriv = r.blob(4096), devPub = r.blob(4096);
				r.expectEnd();
				unmarshal(akPriv, akPub, akChild_);
				unmarshal(devPriv, devPub, devChild_);
			}

			// Best effort: the manufacturer's EK certificate from NV (empty if the TPM has none).
			std::string readEkCert()
			{
				try {
					ESYS_TR nv = ESYS_TR_NONE;
					check(Esys_TR_FromTPMPublic(esys_, kEkCertNvEccP256, ESYS_TR_NONE, ESYS_TR_NONE, ESYS_TR_NONE, &nv), "NV lookup");
					TPM2B_NV_PUBLIC* nvPub = nullptr;
					TPM2B_NAME* nvName = nullptr;
					check(Esys_NV_ReadPublic(esys_, nv, ESYS_TR_NONE, ESYS_TR_NONE, ESYS_TR_NONE, &nvPub, &nvName), "NV_ReadPublic");
					const UINT16 size = nvPub->nvPublic.dataSize;
					own(nvPub);
					own(nvName);
					std::string cert;
					for (UINT16 off = 0; off < size;) {
						const UINT16 n = std::min<UINT16>(512, static_cast<UINT16>(size - off));
						TPM2B_MAX_NV_BUFFER* data = nullptr;
						check(Esys_NV_Read(esys_, nv, nv, ESYS_TR_PASSWORD, ESYS_TR_NONE, ESYS_TR_NONE, n, off, &data), "NV_Read");
						auto d = own(data);
						cert.append(reinterpret_cast<char*>(d->buffer), d->size);
						off = static_cast<UINT16>(off + n);
					}
					return cert;
				} catch (const std::exception&) {
					return {};
				}
			}

			void flush(ESYS_TR& h)
			{
				if (h != ESYS_TR_NONE && esys_) {
					Esys_FlushContext(esys_, h);
					h = ESYS_TR_NONE;
				}
			}

			void cleanup()
			{
				flush(dev_);
				if (esys_)
					Esys_Finalize(&esys_);
				if (tcti_)
					Tss2_TctiLdr_Finalize(&tcti_);
				esys_ = nullptr;
				tcti_ = nullptr;
			}

			std::filesystem::path file_;
			mutable std::mutex mu_;
			TSS2_TCTI_CONTEXT* tcti_ = nullptr;
			ESYS_CONTEXT* esys_ = nullptr;
			ESYS_TR dev_ = ESYS_TR_NONE;
			Child akChild_, devChild_;
			std::string spki_, binding_;
		};

		std::unique_ptr<IDeviceKey> openTpmDeviceKey(const std::filesystem::path& dir, bool create)
		{
			const auto file = dir / "device_tpm.bin";
			if (!create && !std::filesystem::exists(file))
				throw std::runtime_error("TPM key blob " + file.string() + " is missing");
			if (create && std::filesystem::exists(file))
				throw std::runtime_error(file.string() + " already exists");
			return std::make_unique<TpmDeviceKey>(file, create);
		}
	}
}
#endif
