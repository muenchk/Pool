#include "CommonLib/Network/DeviceKey.h"

#include "CommonLib/Network/CertificateManager.h"
#include "CommonLib/Network/Common.h"
#include "CommonLib/Network/FileUtil.h"
#include "CommonLib/Network/Wire.h"

#include <openssl/bn.h>
#include <openssl/core_names.h>
#include <openssl/ecdsa.h>
#include <openssl/evp.h>
#include <openssl/param_build.h>
#include <openssl/pem.h>

#include <cstring>
#include <stdexcept>

namespace CommonLib
{
	namespace Network
	{
		const char* toString(TrustLevel t)
		{
			switch (t) {
			case TrustLevel::Unattested: return "unattested";
			case TrustLevel::TpmUnverifiedEk: return "tpm (EK not vendor-verified)";
			case TrustLevel::TpmAttested: return "tpm (attested)";
			}
			return "?";
		}

		// ------------------------------------------------------------------ crypto helpers
		namespace devkey
		{
			std::string sha256(const std::string& data)
			{
				unsigned char md[EVP_MAX_MD_SIZE];
				unsigned int len = 0;
				if (EVP_Digest(data.data(), data.size(), md, &len, EVP_sha256(), nullptr) != 1)
					throw std::runtime_error("sha256 failed");
				return std::string(reinterpret_cast<char*>(md), len);
			}

			std::string toHex(const std::string& bytes)
			{
				static const char* hex = "0123456789abcdef";
				std::string out;
				for (unsigned char b : bytes) {
					out += hex[b >> 4];
					out += hex[b & 15];
				}
				return out;
			}

			std::string fromHex(const std::string& h)
			{
				if (h.size() % 2)
					throw std::runtime_error("bad hex");
				auto nib = [](char c) -> int {
					if (c >= '0' && c <= '9') return c - '0';
					if (c >= 'a' && c <= 'f') return c - 'a' + 10;
					throw std::runtime_error("bad hex");
				};
				std::string out;
				for (size_t i = 0; i < h.size(); i += 2)
					out.push_back(static_cast<char>((nib(h[i]) << 4) | nib(h[i + 1])));
				return out;
			}

			std::string enrollmentQualifyingData(const std::string& nonce, const std::string& pqPublicKeyDer)
			{
				if (pqPublicKeyDer.empty())
					return nonce;
				return sha256(nonce + sha256(pqPublicKeyDer));
			}

			std::string ecdsaRawToDer(const std::string& r, const std::string& s)
			{
				ECDSA_SIG* sig = ECDSA_SIG_new();
				BIGNUM* br = BN_bin2bn(reinterpret_cast<const unsigned char*>(r.data()), static_cast<int>(r.size()), nullptr);
				BIGNUM* bs = BN_bin2bn(reinterpret_cast<const unsigned char*>(s.data()), static_cast<int>(s.size()), nullptr);
				if (!sig || !br || !bs || ECDSA_SIG_set0(sig, br, bs) != 1) {  // set0 takes ownership on success
					BN_free(br);
					BN_free(bs);
					ECDSA_SIG_free(sig);
					throw std::runtime_error("cannot build ECDSA signature");
				}
				unsigned char* der = nullptr;
				int n = i2d_ECDSA_SIG(sig, &der);
				ECDSA_SIG_free(sig);
				if (n <= 0)
					throw std::runtime_error("cannot encode ECDSA signature");
				std::string out(reinterpret_cast<char*>(der), static_cast<size_t>(n));
				OPENSSL_free(der);
				return out;
			}

			std::string p256PointToSpki(const std::string& x, const std::string& y)
			{
				if (x.size() > 32 || y.size() > 32)
					throw std::runtime_error("bad P-256 coordinate");
				std::string pt(65, '\0');
				pt[0] = 0x04;
				std::memcpy(&pt[1 + (32 - x.size())], x.data(), x.size());
				std::memcpy(&pt[33 + (32 - y.size())], y.data(), y.size());

				OSSL_PARAM params[3];
				params[0] = OSSL_PARAM_construct_utf8_string(OSSL_PKEY_PARAM_GROUP_NAME, const_cast<char*>("P-256"), 0);
				params[1] = OSSL_PARAM_construct_octet_string(OSSL_PKEY_PARAM_PUB_KEY, pt.data(), pt.size());
				params[2] = OSSL_PARAM_construct_end();

				std::unique_ptr<EVP_PKEY_CTX, D<EVP_PKEY_CTX_free>> ctx(EVP_PKEY_CTX_new_from_name(nullptr, "EC", nullptr));
				EVP_PKEY* raw = nullptr;
				if (!ctx || EVP_PKEY_fromdata_init(ctx.get()) != 1 ||
					EVP_PKEY_fromdata(ctx.get(), &raw, EVP_PKEY_PUBLIC_KEY, params) != 1)
					throw std::runtime_error("point is not a valid P-256 public key");
				PKey key(raw);
				unsigned char* der = nullptr;
				int n = i2d_PUBKEY(key.get(), &der);
				if (n <= 0)
					throw std::runtime_error("cannot encode public key");
				std::string out(reinterpret_cast<char*>(der), static_cast<size_t>(n));
				OPENSSL_free(der);
				return out;
			}

			std::string rsaToSpki(const std::string& modulus, const std::string& exponent)
			{
				std::unique_ptr<OSSL_PARAM_BLD, D<OSSL_PARAM_BLD_free>> bld(OSSL_PARAM_BLD_new());
				std::unique_ptr<BIGNUM, D<BN_free>> n(BN_bin2bn(reinterpret_cast<const unsigned char*>(modulus.data()), static_cast<int>(modulus.size()), nullptr));
				std::unique_ptr<BIGNUM, D<BN_free>> e(BN_bin2bn(reinterpret_cast<const unsigned char*>(exponent.data()), static_cast<int>(exponent.size()), nullptr));
				if (!bld || !n || !e || !OSSL_PARAM_BLD_push_BN(bld.get(), OSSL_PKEY_PARAM_RSA_N, n.get()) ||
					!OSSL_PARAM_BLD_push_BN(bld.get(), OSSL_PKEY_PARAM_RSA_E, e.get()))
					throw std::runtime_error("cannot build RSA key");
				std::unique_ptr<OSSL_PARAM, D<OSSL_PARAM_free>> params(OSSL_PARAM_BLD_to_param(bld.get()));
				std::unique_ptr<EVP_PKEY_CTX, D<EVP_PKEY_CTX_free>> ctx(EVP_PKEY_CTX_new_from_name(nullptr, "RSA", nullptr));
				EVP_PKEY* raw = nullptr;
				if (!params || !ctx || EVP_PKEY_fromdata_init(ctx.get()) != 1 ||
					EVP_PKEY_fromdata(ctx.get(), &raw, EVP_PKEY_PUBLIC_KEY, params.get()) != 1)
					throw std::runtime_error("invalid RSA public key");
				PKey key(raw);
				unsigned char* der = nullptr;
				int len = i2d_PUBKEY(key.get(), &der);
				if (len <= 0)
					throw std::runtime_error("cannot encode public key");
				std::string out(reinterpret_cast<char*>(der), static_cast<size_t>(len));
				OPENSSL_free(der);
				return out;
			}

			static PKey parseSpki(const std::string& der)
			{
				const unsigned char* p = reinterpret_cast<const unsigned char*>(der.data());
				EVP_PKEY* k = d2i_PUBKEY(nullptr, &p, static_cast<long>(der.size()));
				if (!k)
					throw std::runtime_error("cannot parse public key");
				return PKey(k);
			}

			bool isP256Spki(const std::string& spkiDer)
			{
				try {
					PKey k = parseSpki(spkiDer);
					char name[64] = { 0 };
					size_t len = 0;
					const bool ok = EVP_PKEY_is_a(k.get(), "EC") == 1 &&
					                EVP_PKEY_get_utf8_string_param(k.get(), OSSL_PKEY_PARAM_GROUP_NAME, name, sizeof name, &len) == 1 &&
					                std::string(name) == "prime256v1";
					ERR_clear_error();
					return ok;
				} catch (const std::exception&) {
					ERR_clear_error();
					return false;
				}
			}

			bool verifyEcdsaSha256(const std::string& spkiDer, const std::string& msg, const std::string& sigDer)
			{
				try {
					PKey k = parseSpki(spkiDer);
					std::unique_ptr<EVP_MD_CTX, D<EVP_MD_CTX_free>> md(EVP_MD_CTX_new());
					const bool ok = md && EVP_DigestVerifyInit(md.get(), nullptr, EVP_sha256(), nullptr, k.get()) == 1 &&
					                EVP_DigestVerify(md.get(), reinterpret_cast<const unsigned char*>(sigDer.data()), sigDer.size(),
					                                 reinterpret_cast<const unsigned char*>(msg.data()), msg.size()) == 1;
					ERR_clear_error();
					return ok;
				} catch (const std::exception&) {
					ERR_clear_error();
					return false;
				}
			}
		}  // namespace devkey

		// ------------------------------------------------------------------ connection proof
		std::string connectionProofInput(SSL* ssl, const std::string& nonce, const std::string& certFingerprint, const char* label)
		{
			static constexpr char exporterLabel[] = "EXPORTER-fleet-device-proof";
			unsigned char ekm[32];
			if (SSL_export_keying_material(ssl, ekm, sizeof ekm, exporterLabel, sizeof exporterLabel - 1, nullptr, 0, 0) != 1)
				throw std::runtime_error("TLS exporter failed: " + sslErrors());
			WireWriter w;
			w.blob(label)
				.blob(std::string(reinterpret_cast<char*>(ekm), sizeof ekm))
				.blob(nonce)
				.blob(certFingerprint);
			return w.take();
		}

		// ------------------------------------------------------------------ software key
		namespace
		{
			class SoftwareDeviceKey : public IDeviceKey
			{
			public:
				SoftwareDeviceKey(const std::filesystem::path& file, bool create)
				{
					if (create) {
						key_.reset(EVP_EC_gen("P-256"));
						if (!key_)
							throw std::runtime_error("EC key generation failed: " + sslErrors());
						Bio b(BIO_new(BIO_s_mem()));
						if (!PEM_write_bio_PrivateKey(b.get(), key_.get(), nullptr, nullptr, 0, nullptr, nullptr))
							throw std::runtime_error("cannot encode device key");
						char* p = nullptr;
						long n = BIO_get_mem_data(b.get(), &p);
						writeFile(file, std::string(p, static_cast<size_t>(n)), 0600);
					} else {
						Bio b(BIO_new_file(file.string().c_str(), "r"));
						if (!b)
							throw std::runtime_error("cannot open " + file.string());
						key_.reset(PEM_read_bio_PrivateKey(b.get(), nullptr, nullptr, nullptr));
						if (!key_)
							throw std::runtime_error("cannot parse " + file.string());
					}
					unsigned char* der = nullptr;
					int n = i2d_PUBKEY(key_.get(), &der);
					if (n <= 0)
						throw std::runtime_error("cannot encode public key");
					spki_.assign(reinterpret_cast<char*>(der), static_cast<size_t>(n));
					OPENSSL_free(der);
				}

				DeviceKeyKind kind() const override { return DeviceKeyKind::Software; }
				std::string publicKeyDer() const override { return spki_; }
				std::string sign(const std::string& msg) const override
				{
					std::unique_ptr<EVP_MD_CTX, D<EVP_MD_CTX_free>> md(EVP_MD_CTX_new());
					size_t len = 0;
					if (!md || EVP_DigestSignInit(md.get(), nullptr, EVP_sha256(), nullptr, key_.get()) != 1 ||
						EVP_DigestSign(md.get(), nullptr, &len, reinterpret_cast<const unsigned char*>(msg.data()), msg.size()) != 1)
						throw std::runtime_error("sign failed: " + sslErrors());
					std::string sig(len, '\0');
					if (EVP_DigestSign(md.get(), reinterpret_cast<unsigned char*>(sig.data()), &len,
						    reinterpret_cast<const unsigned char*>(msg.data()), msg.size()) != 1)
						throw std::runtime_error("sign failed: " + sslErrors());
					sig.resize(len);
					return sig;
				}

			private:
				PKey key_;
				std::string spki_;
			};

			const char* kKindFile = "device_key.kind";
		}  // namespace

		// ------------------------------------------------------------------ manager
		DeviceKeyManager::DeviceKeyManager(std::filesystem::path dir, DeviceKeyPolicy policy) : dir_(std::move(dir)), policy_(policy) {}

		IDeviceKey& DeviceKeyManager::key()
		{
			if (!key_)
				throw std::runtime_error("device key not initialised (call ensure())");
			return *key_;
		}

		PqKey& DeviceKeyManager::pqKey()
		{
			if (!pq_)
				throw std::runtime_error("device key not initialised (call ensure())");
			return *pq_;
		}

		void DeviceKeyManager::ensure()
		{
			ensureClassical();
			if (!pq_) {
				std::filesystem::create_directories(dir_);
				pq_ = std::make_unique<PqKey>(PqKey::loadOrCreate(dir_ / "device_pq.key"));
			}
		}

		void DeviceKeyManager::ensureClassical()
		{
			if (key_)
				return;
			std::filesystem::create_directories(dir_);
			const auto kindFile = dir_ / kKindFile;
			const auto softFile = dir_ / "device.key";

			if (std::filesystem::exists(kindFile)) {
				std::string kind = readFile(kindFile);
				while (!kind.empty() && (kind.back() == '\n' || kind.back() == '\r'))
					kind.pop_back();
				if (kind == "tpm") {
					if (policy_ == DeviceKeyPolicy::SoftwareOnly)
						throw std::runtime_error("this device is enrolled with a TPM key but policy forbids the TPM");
					// No downgrade: if the TPM key cannot be loaded this throws.
					key_ = openTpmDeviceKey(dir_, false);
				} else if (kind == "software") {
					if (policy_ == DeviceKeyPolicy::RequireTpm)
						throw std::runtime_error("policy requires a TPM key but this device has a software key");
					key_ = std::make_unique<SoftwareDeviceKey>(softFile, false);
				} else {
					throw std::runtime_error("unknown device key kind in " + kindFile.string());
				}
				return;
			}

			if (policy_ != DeviceKeyPolicy::SoftwareOnly) {
				try {
					key_ = openTpmDeviceKey(dir_, true);
					writeFile(kindFile, "tpm\n", 0600);
					loginfo("[devkey] created TPM-bound device key");
					return;
				} catch (const std::exception& e) {
					key_.reset();
					if (policy_ == DeviceKeyPolicy::RequireTpm)
						throw std::runtime_error(std::string("TPM device key required but unavailable: ") + e.what());
					logwarn("[devkey] no usable TPM ({}), falling back to a software key", std::string(e.what()));
				}
			}
			key_ = std::make_unique<SoftwareDeviceKey>(softFile, true);
			writeFile(kindFile, "software\n", 0600);
			loginfo("[devkey] created software device key (unattested)");
		}

		std::string DeviceKeyManager::signConnectionProof(SSL* ssl, const std::string& nonce, const std::string& certFingerprint)
		{
			const std::string input = connectionProofInput(ssl, nonce, certFingerprint, kClientProofLabel);
			return WireWriter().blob(key().sign(input)).blob(pqKey().sign(input)).take();
		}

#if !(defined(FLEET_WITH_TPM2_TSS) && !defined(_WIN32)) && !defined(_WIN32)
		std::unique_ptr<IDeviceKey> openTpmDeviceKey(const std::filesystem::path&, bool)
		{
			throw std::runtime_error("TPM support not compiled in (define FLEET_WITH_TPM2_TSS)");
		}
#endif
	}
}
