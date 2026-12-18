#include "CommonLib/Network/PqSign.h"

#include "CommonLib/Network/Common.h"
#include "CommonLib/Network/FileUtil.h"

#include <openssl/evp.h>
#include <openssl/pem.h>

#include <stdexcept>

namespace CommonLib
{
	namespace Network
	{
		namespace
		{
			std::string bioStr(BIO* b)
			{
				char* p = nullptr;
				long n = BIO_get_mem_data(b, &p);
				return std::string(p, static_cast<size_t>(n));
			}
		}

		PqKey PqKey::loadOrCreate(const std::filesystem::path& keyFile)
		{
			PKey key;
			if (std::filesystem::exists(keyFile)) {
				Bio b(BIO_new_file(keyFile.string().c_str(), "r"));
				key.reset(b ? PEM_read_bio_PrivateKey(b.get(), nullptr, nullptr, nullptr) : nullptr);
				if (!key || EVP_PKEY_is_a(key.get(), kAlg) != 1)
					throw std::runtime_error("cannot read " + std::string(kAlg) + " key " + keyFile.string() + ": " + sslErrors());
			} else {
				key.reset(EVP_PKEY_Q_keygen(nullptr, nullptr, kAlg));
				if (!key)
					throw std::runtime_error(std::string(kAlg) + " is not available (OpenSSL 3.5 or newer required): " + sslErrors());
				Bio b(BIO_new(BIO_s_mem()));
				if (!PEM_write_bio_PrivateKey(b.get(), key.get(), nullptr, nullptr, 0, nullptr, nullptr))
					throw std::runtime_error("cannot encode private key");
				writeFile(keyFile, bioStr(b.get()), 0600);
			}
			return PqKey(std::move(key), true);
		}

		PqKey PqKey::fromPublicPem(const std::string& pem)
		{
			Bio b(BIO_new_mem_buf(pem.data(), static_cast<int>(pem.size())));
			PKey key(b ? PEM_read_bio_PUBKEY(b.get(), nullptr, nullptr, nullptr) : nullptr);
			if (!key || EVP_PKEY_is_a(key.get(), kAlg) != 1)
				throw std::runtime_error(std::string("not an ") + kAlg + " public key");
			return PqKey(std::move(key), false);
		}

		PqKey PqKey::fromPublicDer(const std::string& der)
		{
			const unsigned char* p = reinterpret_cast<const unsigned char*>(der.data());
			PKey key(d2i_PUBKEY(nullptr, &p, static_cast<long>(der.size())));
			if (!key || EVP_PKEY_is_a(key.get(), kAlg) != 1)
				throw std::runtime_error(std::string("not an ") + kAlg + " public key");
			return PqKey(std::move(key), false);
		}

		std::string PqKey::sign(const std::string& msg) const
		{
			if (!hasPrivate_)
				throw std::runtime_error("verify-only key cannot sign");
			std::unique_ptr<EVP_MD_CTX, D<EVP_MD_CTX_free>> md(EVP_MD_CTX_new());
			size_t len = 0;
			if (!md || EVP_DigestSignInit(md.get(), nullptr, nullptr, nullptr, key_.get()) != 1 ||
				EVP_DigestSign(md.get(), nullptr, &len, reinterpret_cast<const unsigned char*>(msg.data()), msg.size()) != 1)
				throw std::runtime_error("ML-DSA signing failed: " + sslErrors());
			std::string sig(len, '\0');
			if (EVP_DigestSign(md.get(), reinterpret_cast<unsigned char*>(sig.data()), &len,
				    reinterpret_cast<const unsigned char*>(msg.data()), msg.size()) != 1)
				throw std::runtime_error("ML-DSA signing failed: " + sslErrors());
			sig.resize(len);
			return sig;
		}

		bool PqKey::verify(const std::string& msg, const std::string& sig) const
		{
			std::unique_ptr<EVP_MD_CTX, D<EVP_MD_CTX_free>> md(EVP_MD_CTX_new());
			const bool ok = md && EVP_DigestVerifyInit(md.get(), nullptr, nullptr, nullptr, key_.get()) == 1 &&
			                EVP_DigestVerify(md.get(), reinterpret_cast<const unsigned char*>(sig.data()), sig.size(),
				                reinterpret_cast<const unsigned char*>(msg.data()), msg.size()) == 1;
			ERR_clear_error();
			return ok;
		}

		std::string PqKey::publicKeyDer() const
		{
			unsigned char* der = nullptr;
			int n = i2d_PUBKEY(key_.get(), &der);
			if (n <= 0)
				throw std::runtime_error("cannot encode public key");
			std::string out(reinterpret_cast<char*>(der), static_cast<size_t>(n));
			OPENSSL_free(der);
			return out;
		}

		std::string PqKey::publicKeyPem() const
		{
			Bio b(BIO_new(BIO_s_mem()));
			if (!PEM_write_bio_PUBKEY(b.get(), key_.get()))
				throw std::runtime_error("cannot encode public key");
			return bioStr(b.get());
		}

		bool PqKey::isMlDsa65Spki(const std::string& spkiDer)
		{
			try {
				(void)fromPublicDer(spkiDer);
				return true;
			} catch (const std::exception&) {
				ERR_clear_error();
				return false;
			}
		}

		bool PqKey::verifyWithSpki(const std::string& spkiDer, const std::string& msg, const std::string& sig)
		{
			try {
				return fromPublicDer(spkiDer).verify(msg, sig);
			} catch (const std::exception&) {
				ERR_clear_error();
				return false;
			}
		}
	}
}
