#include "CommonLib/Network/DeviceRegistry.h"

#include "CommonLib/Network/CertificateManager.h"
#include "CommonLib/Network/Common.h"
#include "CommonLib/Network/FileUtil.h"
#include "CommonLib/Network/TpmStructs.h"
#include "CommonLib/Network/Wire.h"

#include <openssl/core_names.h>
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/rand.h>
#include <openssl/rsa.h>
#include <openssl/x509_vfy.h>

#include <cstring>
#include <sstream>

namespace CommonLib
{
	namespace Network
	{
		using namespace devkey;

		namespace
		{
			using tpm::Public;

			void requireAttrs(const Public& p, uint32_t must, uint32_t mustNot, const char* what)
			{
				if ((p.attrs & must) != must || (p.attrs & mustNot) != 0)
					throw std::runtime_error(std::string(what) + " has the wrong TPM object attributes");
			}

			// ---------------------------------------------------------------- KDFs (TPM 2.0 Part 1)
			std::string be32(uint32_t v) { return WireWriter().u32(v).take(); }

			std::string hmacSha256(const std::string& key, const std::string& data)
			{
				unsigned char out[EVP_MAX_MD_SIZE];
				unsigned int len = 0;
				if (!HMAC(EVP_sha256(), key.data(), static_cast<int>(key.size()),
					    reinterpret_cast<const unsigned char*>(data.data()), data.size(), out, &len))
					throw std::runtime_error("HMAC failed");
				return std::string(reinterpret_cast<char*>(out), len);
			}

			// KDFa: HMAC(key, counter || label || 0 || contextU || contextV || bits)
			std::string kdfa(const std::string& key, const std::string& label, const std::string& ctxU,
				const std::string& ctxV, uint32_t bits)
			{
				std::string out;
				for (uint32_t ctr = 1; out.size() * 8 < bits; ++ctr)
					out += hmacSha256(key, be32(ctr) + label + std::string(1, '\0') + ctxU + ctxV + be32(bits));
				out.resize(bits / 8);
				return out;
			}

			// KDFe: H(counter || Z || label || 0 || partyU || partyV)
			std::string kdfe(const std::string& z, const std::string& label, const std::string& partyU,
				const std::string& partyV, uint32_t bits)
			{
				std::string out;
				for (uint32_t ctr = 1; out.size() * 8 < bits; ++ctr)
					out += sha256(be32(ctr) + z + label + std::string(1, '\0') + partyU + partyV);
				out.resize(bits / 8);
				return out;
			}

			std::string pad32(const std::string& v)
			{
				if (v.size() > 32) throw std::runtime_error("coordinate too long");
				return std::string(32 - v.size(), '\0') + v;
			}

			// Common part of TPM2_MakeCredential (TPM 2.0 Part 1, "Credential Protection"): given the
			// seed shared with the EK, wrap the credential for the AK `name`.
			std::string wrapCredential(const std::string& seed, const std::string& akName, const std::string& credential)
			{
				const std::string symKey = kdfa(seed, "STORAGE", akName, "", 128);
				const std::string hmacKey = kdfa(seed, "INTEGRITY", "", "", 256);

				// encIdentity = AES-128-CFB(TPM2B_DIGEST(credential)), IV = 0
				const std::string plain = WireWriter().u16(static_cast<uint16_t>(credential.size())).raw(credential).take();
				std::unique_ptr<EVP_CIPHER_CTX, D<EVP_CIPHER_CTX_free>> c(EVP_CIPHER_CTX_new());
				unsigned char iv[16] = { 0 };
				std::string enc(plain.size(), '\0');
				int n1 = 0;
				if (!c || EVP_EncryptInit_ex(c.get(), EVP_aes_128_cfb128(), nullptr,
					          reinterpret_cast<const unsigned char*>(symKey.data()), iv) != 1 ||
					EVP_EncryptUpdate(c.get(), reinterpret_cast<unsigned char*>(enc.data()), &n1,
						reinterpret_cast<const unsigned char*>(plain.data()), static_cast<int>(plain.size())) != 1)
					throw std::runtime_error("AES failed");
				enc.resize(static_cast<size_t>(n1));

				const std::string integrity = hmacSha256(hmacKey, enc + akName);
				return WireWriter().u16(static_cast<uint16_t>(integrity.size())).raw(integrity).raw(enc).take();  // TPM2B_ID_OBJECT body
			}

			// Returns {TPM2B_ID_OBJECT contents, TPM2B_ENCRYPTED_SECRET contents}.
			std::pair<std::string, std::string> makeCredential(const Public& ek, const std::string& akName, const std::string& credential)
			{
				const unsigned char* sp = reinterpret_cast<const unsigned char*>(ek.spki.data());
				PKey ekKey(d2i_PUBKEY(nullptr, &sp, static_cast<long>(ek.spki.size())));
				if (!ekKey)
					throw std::runtime_error("bad EK public key");

				std::string seed, secret;
				if (ek.type == tpm::ALG_ECC) {
					// ephemeral ECDH against the EK; the "secret" is the ephemeral public point
					std::unique_ptr<EVP_PKEY, D<EVP_PKEY_free>> eph(EVP_EC_gen("P-256"));
					if (!eph)
						throw std::runtime_error("keygen failed");
					std::unique_ptr<EVP_PKEY_CTX, D<EVP_PKEY_CTX_free>> dctx(EVP_PKEY_CTX_new(eph.get(), nullptr));
					size_t zlen = 0;
					if (!dctx || EVP_PKEY_derive_init(dctx.get()) != 1 || EVP_PKEY_derive_set_peer(dctx.get(), ekKey.get()) != 1 ||
						EVP_PKEY_derive(dctx.get(), nullptr, &zlen) != 1)
						throw std::runtime_error("ECDH failed");
					std::string z(zlen, '\0');
					if (EVP_PKEY_derive(dctx.get(), reinterpret_cast<unsigned char*>(z.data()), &zlen) != 1)
						throw std::runtime_error("ECDH failed");
					z.resize(zlen);
					z = pad32(z);

					unsigned char pub[65];
					size_t publen = 0;
					if (EVP_PKEY_get_octet_string_param(eph.get(), OSSL_PKEY_PARAM_PUB_KEY, pub, sizeof pub, &publen) != 1 || publen != 65)
						throw std::runtime_error("cannot read ephemeral key");
					const std::string ex(reinterpret_cast<char*>(pub) + 1, 32), ey(reinterpret_cast<char*>(pub) + 33, 32);
					seed = kdfe(z, "IDENTITY", ex, pad32(ek.x), 256);
					secret = WireWriter().u16(32).raw(ex).u16(32).raw(ey).take();  // TPMS_ECC_POINT
				} else {
					// RSA EK: random seed, encrypted with RSA-OAEP(SHA-256), label "IDENTITY\0"
					seed.assign(32, '\0');
					if (RAND_bytes(reinterpret_cast<unsigned char*>(seed.data()), 32) != 1)
						throw std::runtime_error("RAND_bytes failed");
					std::unique_ptr<EVP_PKEY_CTX, D<EVP_PKEY_CTX_free>> ectx(EVP_PKEY_CTX_new(ekKey.get(), nullptr));
					const char label[] = "IDENTITY";  // sizeof includes the terminating NUL, which is part of the label
					unsigned char* lbl = static_cast<unsigned char*>(OPENSSL_malloc(sizeof label));
					std::memcpy(lbl, label, sizeof label);
					size_t outlen = 0;
					if (!ectx || EVP_PKEY_encrypt_init(ectx.get()) != 1 ||
						EVP_PKEY_CTX_set_rsa_padding(ectx.get(), RSA_PKCS1_OAEP_PADDING) <= 0 ||
						EVP_PKEY_CTX_set_rsa_oaep_md(ectx.get(), EVP_sha256()) <= 0 ||
						EVP_PKEY_CTX_set_rsa_mgf1_md(ectx.get(), EVP_sha256()) <= 0 ||
						EVP_PKEY_CTX_set0_rsa_oaep_label(ectx.get(), lbl, sizeof label) <= 0) {  // takes ownership of lbl on success
						OPENSSL_free(lbl);
						throw std::runtime_error("RSA-OAEP setup failed");
					}
					if (EVP_PKEY_encrypt(ectx.get(), nullptr, &outlen, reinterpret_cast<const unsigned char*>(seed.data()), seed.size()) != 1)
						throw std::runtime_error("RSA-OAEP failed");
					secret.assign(outlen, '\0');
					if (EVP_PKEY_encrypt(ectx.get(), reinterpret_cast<unsigned char*>(secret.data()), &outlen,
						    reinterpret_cast<const unsigned char*>(seed.data()), seed.size()) != 1)
						throw std::runtime_error("RSA-OAEP failed");
					secret.resize(outlen);
				}
				return { wrapCredential(seed, akName, credential), secret };
			}

			// ---------------------------------------------------------------- EK certificate
			int ekVerifyCb(int ok, X509_STORE_CTX* ctx)
			{
				// EK certificates routinely carry critical extensions OpenSSL does not know.
				if (!ok && X509_STORE_CTX_get_error(ctx) == X509_V_ERR_UNHANDLED_CRITICAL_EXTENSION)
					return 1;
				return ok;
			}

			bool ekCertChains(const std::string& certDer, const std::string& ekSpki, const std::filesystem::path& rootsDir)
			{
				if (certDer.empty() || !std::filesystem::is_directory(rootsDir))
					return false;
				const unsigned char* p = reinterpret_cast<const unsigned char*>(certDer.data());
				Cert cert(d2i_X509(nullptr, &p, static_cast<long>(certDer.size())));
				if (!cert)
					return false;
				const unsigned char* sp = reinterpret_cast<const unsigned char*>(ekSpki.data());
				PKey ekKey(d2i_PUBKEY(nullptr, &sp, static_cast<long>(ekSpki.size())));
				EVP_PKEY* certKey = X509_get0_pubkey(cert.get());
				if (!ekKey || !certKey || EVP_PKEY_eq(certKey, ekKey.get()) != 1)
					return false;  // certificate is for a different key

				std::unique_ptr<X509_STORE, D<X509_STORE_free>> store(X509_STORE_new());
				size_t loaded = 0;
				for (const auto& e : std::filesystem::directory_iterator(rootsDir)) {
					Bio b(BIO_new_file(e.path().string().c_str(), "r"));
					if (!b) continue;
					while (X509* c = PEM_read_bio_X509(b.get(), nullptr, nullptr, nullptr)) {
						X509_STORE_add_cert(store.get(), c);
						X509_free(c);
						++loaded;
					}
				}
				ERR_clear_error();
				if (!loaded)
					return false;
				// Intermediates in the directory count as anchors; EK certs have long/odd validity.
				X509_STORE_set_flags(store.get(), X509_V_FLAG_PARTIAL_CHAIN | X509_V_FLAG_NO_CHECK_TIME);
				X509_STORE_set_verify_cb(store.get(), ekVerifyCb);
				std::unique_ptr<X509_STORE_CTX, D<X509_STORE_CTX_free>> ctx(X509_STORE_CTX_new());
				const bool ok = X509_STORE_CTX_init(ctx.get(), store.get(), cert.get(), nullptr) == 1 &&
				                X509_verify_cert(ctx.get()) == 1;
				ERR_clear_error();
				return ok;
			}
		}  // namespace

		// ------------------------------------------------------------------ registry
		DeviceRegistry::DeviceRegistry(std::filesystem::path dir) : dir_(std::move(dir))
		{
			load();
		}

		DeviceRegistry::Pending DeviceRegistry::begin(DeviceKeyKind kind, const std::string& spkiDer, const std::string& pqSpkiDer,
			const std::string& evidence, std::string& challengeOut) const
		{
			challengeOut.clear();
			Pending p;
			p.kind = kind;
			if (!PqKey::isMlDsa65Spki(pqSpkiDer))
				throw std::runtime_error("post-quantum device key must be an ML-DSA-65 public key");
			p.pqSpkiDer = pqSpkiDer;

			if (kind != DeviceKeyKind::Software && kind != DeviceKeyKind::TpmLinux && kind != DeviceKeyKind::TpmWindows)
				throw std::runtime_error("unknown device key kind");

			// No evidence: the key is self-asserted. Only valid for software keys and for Windows
			// clients that could not attest; a Linux TPM client without evidence is an error.
			if (evidence.empty() && kind != DeviceKeyKind::TpmLinux) {
				if (!isP256Spki(spkiDer))
					throw std::runtime_error("device key must be an EC P-256 public key");
				p.spkiDer = spkiDer;
				p.trust = TrustLevel::Unattested;
				return p;
			}
			if (kind == DeviceKeyKind::Software)
				throw std::runtime_error("software keys cannot carry TPM evidence");

			WireReader r(evidence);
			const std::string ekPubBlob = r.blob(1024), ekCert = r.blob(8192), akPubBlob = r.blob(1024), devPubBlob = r.blob(1024);
			r.expectEnd();

			const Public ek = tpm::parse2bPublic(ekPubBlob), ak = tpm::parse2bPublic(akPubBlob), dev = tpm::parse2bPublic(devPubBlob);
			requireAttrs(ek, tpm::A_FIXEDTPM | tpm::A_FIXEDPARENT | tpm::A_SENSITIVEDATAORIGIN | tpm::A_RESTRICTED | tpm::A_DECRYPT, tpm::A_SIGN, "EK");
			requireAttrs(ak, tpm::A_FIXEDTPM | tpm::A_FIXEDPARENT | tpm::A_SENSITIVEDATAORIGIN | tpm::A_RESTRICTED | tpm::A_SIGN, tpm::A_DECRYPT, "AK");
			requireAttrs(dev, tpm::A_FIXEDTPM | tpm::A_FIXEDPARENT | tpm::A_SENSITIVEDATAORIGIN | tpm::A_SIGN, 0, "device key");
			if (dev.type != tpm::ALG_ECC)
				throw std::runtime_error("device key must be an ECC P-256 key");

			p.spkiDer = dev.spki;
			if (!spkiDer.empty() && spkiDer != p.spkiDer)
				throw std::runtime_error("device public key does not match the TPM key");
			p.akSpki = ak.spki;
			p.akSchemeHash = ak.schemeHash;
			p.devicePublic = dev.raw;
			p.ekId = toHex(sha256(ek.raw));
			p.trust = ekCertChains(ekCert, ek.spki, dir_ / "ek_roots") ? TrustLevel::TpmAttested : TrustLevel::TpmUnverifiedEk;

			p.credential.assign(32, '\0');
			p.nonce.assign(32, '\0');
			if (RAND_bytes(reinterpret_cast<unsigned char*>(p.credential.data()), 32) != 1 ||
				RAND_bytes(reinterpret_cast<unsigned char*>(p.nonce.data()), 32) != 1)
				throw std::runtime_error("RAND_bytes failed");

			auto [idObject, secret] = makeCredential(ek, ak.name, p.credential);
			challengeOut = WireWriter().blob(idObject).blob(secret).blob(p.nonce).take();
			return p;
		}

		void DeviceRegistry::finish(const Pending& p, const std::string& response) const
		{
			if (p.credential.empty()) {  // no challenge was issued
				if (!response.empty())
					throw std::runtime_error("unexpected challenge response");
				return;
			}
			WireReader r(response);
			const std::string credential = r.blob(256), attest = r.blob(2048), sigBlob = r.blob(1024);
			r.expectEnd();

			// 1. AK and EK are in the same TPM.
			if (credential.size() != p.credential.size() ||
				CRYPTO_memcmp(credential.data(), p.credential.data(), credential.size()) != 0)
				throw std::runtime_error("credential activation failed");

			// 2. The AK (a restricted, TPM-resident key) signed this TPMS_ATTEST.
			const tpm::Signature sig = tpm::parseSignature(sigBlob);
			// A restricted AK can only sign with its own scheme, so the hash must be exactly that one
			// (no downgrade from the SHA-256 default unless the TPM key itself is bound to SHA-1).
			if (sig.hash != (p.akSchemeHash ? p.akSchemeHash : tpm::ALG_SHA256))
				throw std::runtime_error("certify signature uses a hash other than the AK scheme");
			if (!tpm::verifySignature(p.akSpki, sig, attest))
				throw std::runtime_error("certify signature invalid");

			// 3. ...and it certifies exactly the device key we were given, over our fresh nonce AND
			//    the post-quantum device key (so that key is part of the attested session).
			//    (Some implementations sign SHA-256 of the qualifying data; accept that too.)
			const tpm::Attest a = tpm::parseAttest(attest);
			const std::string want = enrollmentQualifyingData(p.nonce, p.pqSpkiDer);
			const std::string wantHashed = sha256(want);
			const bool fresh = (a.extraData.size() == want.size() && CRYPTO_memcmp(a.extraData.data(), want.data(), want.size()) == 0) ||
			                   (a.extraData.size() == wantHashed.size() && CRYPTO_memcmp(a.extraData.data(), wantHashed.data(), wantHashed.size()) == 0);
			if (!fresh)
				throw std::runtime_error("stale certify (nonce / PQ key binding mismatch)");
			const std::string expectedName = WireWriter().u16(tpm::ALG_SHA256).raw(sha256(p.devicePublic)).take();
			if (a.certifiedName != expectedName)
				throw std::runtime_error("certify is for a different key");
		}

		void DeviceRegistry::store(const std::string& name, const Pending& p)
		{
			std::lock_guard<std::mutex> lock(mu_);
			if (!p.ekId.empty())
				for (const auto& [n, rec] : records_)
					if (n != name && rec.ekId == p.ekId)
						logwarn("[devices] TPM of '{}' is already enrolled as '{}'", name, n);
			records_[name] = DeviceRecord{ name, p.kind, p.trust, p.spkiDer, p.pqSpkiDer, p.ekId, p.role };
			save();
		}

		std::optional<DeviceRecord> DeviceRegistry::find(const std::string& name) const
		{
			std::lock_guard<std::mutex> lock(mu_);
			auto it = records_.find(name);
			if (it == records_.end())
				return std::nullopt;
			return it->second;
		}

		bool DeviceRegistry::verifyProof(const DeviceRecord& rec, const std::string& proofInput, const std::string& sigBlob)
		{
			try {
				WireReader r(sigBlob);
				const std::string ecdsa = r.blob(512), mldsa = r.blob(8192);
				r.expectEnd();
				if (rec.pqSpkiDer.empty())
					return false;  // legacy record without a post-quantum key: must re-enroll
				const bool a = verifyEcdsaSha256(rec.spkiDer, proofInput, ecdsa);
				const bool b = PqKey::verifyWithSpki(rec.pqSpkiDer, proofInput, mldsa);
				return a && b;
			} catch (const std::exception&) {
				return false;
			}
		}

		// File format, one device per line: name kind trust spkiHex ekId pqSpkiHex role   (ekId / pqSpkiHex may be "-")
		void DeviceRegistry::load()
		{
			const auto f = dir_ / "devices.txt";
			if (!std::filesystem::exists(f))
				return;
			std::istringstream in(readFile(f));
			std::string line;
			while (std::getline(in, line)) {
				std::istringstream ls(line);
				std::string name, spki, ek, pq = "-", role = kRoleAgent;
				int kind = 0, trust = 0;
				if (!(ls >> name >> kind >> trust >> spki >> ek))
					continue;
				ls >> pq;    // absent in records written before the post-quantum key existed
				ls >> role;  // absent in records written before roles existed: treated as agent (strictest)
				if (role != kRoleAgent && role != kRoleClient)
					role = kRoleAgent;
				DeviceRecord r;
				r.name = name;
				r.kind = static_cast<DeviceKeyKind>(kind);
				r.trust = static_cast<TrustLevel>(trust);
				r.spkiDer = fromHex(spki);
				r.ekId = ek == "-" ? "" : ek;
				r.pqSpkiDer = pq == "-" ? "" : fromHex(pq);
				r.role = role;
				records_[name] = std::move(r);
			}
		}

		void DeviceRegistry::save() const
		{
			std::string out;
			for (const auto& [n, r] : records_)
				out += n + " " + std::to_string(static_cast<int>(r.kind)) + " " + std::to_string(static_cast<int>(r.trust)) + " " +
				       toHex(r.spkiDer) + " " + (r.ekId.empty() ? "-" : r.ekId) + " " + (r.pqSpkiDer.empty() ? "-" : toHex(r.pqSpkiDer)) + " " + r.role + "\n";
			writeFile(dir_ / "devices.txt", out, 0600);
		}
	}
}
