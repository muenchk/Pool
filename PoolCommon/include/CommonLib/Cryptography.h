#pragma once

#include "BufferOperations.h"

#include <filesystem>

namespace CommonLib
{
	namespace Cryptography
	{
		enum class HashType
		{
			SHA256 = 1,
			SHA512 = 2,
		};

		class IHash
		{
		protected:
			unsigned char* _hash = nullptr; 
			size_t _length = 0;

		public:
			virtual HashType GetType() = 0;
			virtual size_t GetLength();
			virtual unsigned char* GetHash();
			virtual IHash* Clone() = 0;

			virtual ~IHash();

			friend IHash* ReadHashFromBuffer(Buffer::ArrayBuffer& buffer);

			bool operator==(const IHash& other) const;
		};

		class SHA256 : public IHash
		{
		public:
			virtual HashType GetType()
			{
				return HashType::SHA256;
			}

			static SHA256* Hash(std::string str);
			static SHA256* Hash(unsigned char* buffer, size_t length);
			static SHA256* Hash(char* buffer, size_t length)
			{
				return Hash((unsigned char*)buffer, length);
			}
			static SHA256* HashFile(std::filesystem::path path);

			SHA256();
			virtual ~SHA256() {}

			friend IHash* ReadHashFromBuffer(Buffer::ArrayBuffer& buffer);

			// Inherited via IHash
			IHash* Clone() override;
		};

		class SHA512 : public IHash
		{
		public:
			virtual HashType GetType()
			{
				return HashType::SHA512;
			}

			static SHA512* Hash(std::string str);
			static SHA512* Hash(unsigned char* buffer, size_t length);
			static SHA512* Hash(char* buffer, size_t length)
			{
				return Hash((unsigned char*)buffer, length);
			}

			static SHA512* HashFile(std::filesystem::path path);

			SHA512();
			virtual ~SHA512() {}

			// Inherited via IHash
			IHash* Clone() override;
		};

		IHash* Hash(HashType type, unsigned char* data, size_t length);
		IHash* Hash(HashType type, char* data, size_t length);
		IHash* Hash(HashType type, std::string data);

		IHash* HashFile(HashType type, std::filesystem::path path);

		IHash* ReadHashFromBuffer(Buffer::ArrayBuffer& buffer);
		size_t GetHashDataSize(IHash* hash);
		bool WriteHashData(IHash* hash, Buffer::ArrayBuffer& buffer);
	}
}
