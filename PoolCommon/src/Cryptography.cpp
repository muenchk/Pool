#include "CommonLib/Cryptography.h"

#include <openssl/sha.h>
#include <openssl/evp.h>

#include <fstream>

namespace CommonLib
{
	namespace Cryptography
	{
		size_t IHash::GetLength()
		{
			return _length;
		}
		unsigned char* IHash::GetHash()
		{
			return _hash;
		}
		IHash::~IHash()
		{
			delete _hash;
		}
		bool IHash::operator==(const IHash& other) const
		{
			if (_length != other._length)
				return false;
			
			for (int64_t i = 0; i < _length; i++) {
				if (_hash[i] != other._hash[i])
					return false;
			}
			return true;
		}
		SHA256* SHA256::Hash(std::string str)
		{
			SHA256* sha = new SHA256();

			::SHA256(
				reinterpret_cast<const unsigned char*>(str.data()),
				str.size(),
				sha->_hash);

			return sha;
		}
		SHA256* SHA256::Hash(unsigned char* buffer, size_t length)
		{
			SHA256* sha = new SHA256();

			::SHA256(
				reinterpret_cast<const unsigned char*>(buffer),
				length,
				sha->_hash);

			return sha;
		}
		SHA256* SHA256::HashFile(std::filesystem::path path)
		{
			std::ifstream file(path, std::ios::binary);

			if (!file)
				return {};

			EVP_MD_CTX* ctx = EVP_MD_CTX_new();

			if (!ctx)
				return {};

			EVP_DigestInit_ex(ctx, EVP_sha256(), nullptr);

			std::array<char, 8192> buffer;

			while (file) {
				file.read(buffer.data(), buffer.size());
				auto bytes = file.gcount();

				if (bytes > 0 &&
					EVP_DigestUpdate(ctx, buffer.data(), bytes) != 1) {
					EVP_MD_CTX_free(ctx);
					return {};
				}
			}

			if (file.bad()) {
				EVP_MD_CTX_free(ctx);
				return {};
			}

			SHA256* sha = new SHA256();

			unsigned int l = 0;
			bool success = EVP_DigestFinal_ex(
							   ctx, sha->_hash, &l) == 1;

			EVP_MD_CTX_free(ctx);

			if (!success) {
				delete sha;
				return nullptr;
			}

			return sha;
		}
		SHA256::SHA256()
		{
			_hash = new unsigned char[SHA256_DIGEST_LENGTH];
			_length = SHA256_DIGEST_LENGTH;
		}
		IHash* SHA256::Clone()
		{
			SHA256* sha = new SHA256;
			memcpy(sha->_hash, _hash, _length);
			return sha;
		}
		SHA512* SHA512::Hash(std::string str)
		{
			SHA512* sha = new SHA512();

			::SHA512(
				reinterpret_cast<const unsigned char*>(str.data()),
				str.size(),
				sha->_hash);

			return sha;
		}
		SHA512* SHA512::Hash(unsigned char* buffer, size_t length)
		{
			SHA512* sha = new SHA512();

			::SHA512(
				reinterpret_cast<const unsigned char*>(buffer),
				length,
				sha->_hash);

			return sha;
		}
		SHA512* SHA512::HashFile(std::filesystem::path path)
		{
			std::ifstream file(path, std::ios::binary);

			if (!file)
				return {};

			EVP_MD_CTX* ctx = EVP_MD_CTX_new();

			if (!ctx)
				return {};

			EVP_DigestInit_ex(ctx, EVP_sha512(), nullptr);

			std::array<char, 8192> buffer;

			while (file) {
				file.read(buffer.data(), buffer.size());
				auto bytes = file.gcount();

				if (bytes > 0 &&
					EVP_DigestUpdate(ctx, buffer.data(), bytes) != 1) {
					EVP_MD_CTX_free(ctx);
					return {};
				}
			}

			if (file.bad()) {
				EVP_MD_CTX_free(ctx);
				return {};
			}

			SHA512* sha = new SHA512();

			unsigned int l = 0;
			bool success = EVP_DigestFinal_ex(
							   ctx, sha->_hash, &l) == 1;

			EVP_MD_CTX_free(ctx);

			if (!success) {
				delete sha;
				return nullptr;
			}

			return sha;
		}
		SHA512::SHA512()
		{
			_hash = new unsigned char[SHA512_DIGEST_LENGTH];
			_length = SHA512_DIGEST_LENGTH;
		}
		IHash* SHA512::Clone()
		{
			SHA512* sha = new SHA512;
			memcpy(sha->_hash, _hash, _length);
			return sha;
		}
		IHash* Hash(HashType type, char* data, size_t length)
		{
			return Hash(type, (unsigned char*)data, length);
		}
		IHash* Hash(HashType type, unsigned char* data, size_t length)
		{
			switch (type) {
			case HashType::SHA256:
				return SHA256::Hash(data, length);
			case HashType::SHA512:
				return SHA512::Hash(data, length);
			default:
				return nullptr;
			}
		}
		IHash* Hash(HashType type, std::string data)
		{
			switch (type) {
			case HashType::SHA256:
				return SHA256::Hash(data);
			case HashType::SHA512:
				return SHA512::Hash(data);
			default:
				return nullptr;
			}
		}
		IHash* HashFile(HashType type, std::filesystem::path path)
		{
			switch (type) {
			case HashType::SHA256:
				return SHA256::HashFile(path);
			case HashType::SHA512:
				return SHA512::HashFile(path);
			default:
				return nullptr;
			}
		}

		static const uint32_t hashversion = 0x1;

		IHash* ReadHashFromBuffer(Buffer::ArrayBuffer& buffer)
		{
			uint32_t vers = buffer.Read<uint32_t>();
			switch (vers) {
			case 0x1:
				{
					HashType type = (HashType)buffer.Read<uint32_t>();
					switch (type) {
					case HashType::SHA256:
						{
							SHA256* sha = new SHA256;
							sha->_length = buffer.Read(sha->_hash, sha->_length);
							return sha;
						}
						break;
					case HashType::SHA512:
						{
							SHA512* sha = new SHA512;
							sha->_length = buffer.Read(sha->_hash, sha->_length);
							return sha;
						}
						break;
					default:
						logwarn("Trying to read hash with unrecognized type");
						return nullptr;
					}
				}
				break;
			default:
				logwarn("trying to read hash with unrecognized version");
				return nullptr;
			}
		}
		size_t GetHashDataSize(IHash* hash)
		{
			return 4    // version
			       + 4  // hash type
			       + hash->GetLength();
			// no distinction between hashes right now
		}
		bool WriteHashData(IHash* hash, Buffer::ArrayBuffer& buffer)
		{
			SAVE_WRITE(buffer, uint32_t, hashversion);
			SAVE_WRITE(buffer, uint32_t, (uint32_t)hash->GetType());
			SAVE_WRITE_BUFFER(buffer, hash->GetHash(), hash->GetLength());

			return true;
		}
	}
}
