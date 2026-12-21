#include "Objects/User.h"
#include "Definitions.h"

#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/rand.h>

using namespace CommonLib;

namespace ServerN
{
	std::string User::DeriveHash(const std::string& password, const std::string& salt, uint32_t iterations)
	{
		std::string out(kHashLength, '\0');
		if (PKCS5_PBKDF2_HMAC(password.data(), static_cast<int>(password.size()),
				reinterpret_cast<const unsigned char*>(salt.data()), static_cast<int>(salt.size()),
				static_cast<int>(iterations), EVP_sha512(),
				static_cast<int>(out.size()), reinterpret_cast<unsigned char*>(out.data())) != 1)
			return {};
		return out;
	}

	size_t User::GetDataSize()
	{
		return ISerializable::GetDataSize()
		       + 4  // version
		       + Buffer::_sizeof(_name)
		       + Buffer::_sizeof(_fullname)
		       + 8  // permissions
		       + 1  // default administrator
		       + 4  // iterations
		       + Buffer::_sizeof(_salt)
		       + Buffer::_sizeof(_hash);
	}
	bool User::WriteData(Buffer::ArrayBuffer& buffer)
	{
		SAVE_WRITE_EXPR(ISerializable::WriteData(buffer));

		SAVE_WRITE(buffer, uint32_t, version);
		SAVE_WRITE(buffer, std::string, _name);
		SAVE_WRITE(buffer, std::string, _fullname);
		SAVE_WRITE(buffer, uint64_t, _permissions);
		SAVE_WRITE(buffer, bool, _defaultAdministrator);
		SAVE_WRITE(buffer, uint32_t, _iterations);
		SAVE_WRITE(buffer, std::string, _salt);
		SAVE_WRITE(buffer, std::string, _hash);
		return true;
	}
	bool User::ReadData(Buffer::ArrayBuffer& buffer, LoadResolver* resolver)
	{
		ISerializable::ReadData(buffer, resolver);

		uint32_t vers = buffer.Read<uint32_t>();
		switch (vers) {
		case 0x1:
			_name = buffer.Read<std::string>();
			_fullname = buffer.Read<std::string>();
			_permissions = buffer.Read<uint64_t>();
			_defaultAdministrator = buffer.Read<bool>();
			_iterations = buffer.Read<uint32_t>();
			_salt = buffer.Read<std::string>();
			_hash = buffer.Read<std::string>();
			return true;
		default:
			return false;
		}
	}
	void User::InitializeEarly(LoadResolver* resolver)
	{
	}
	void User::InitializeLate(LoadResolver* resolver)
	{
	}
	void User::Delete()
	{
		Clear();
	}
	void User::Clear()
	{
		OPENSSL_cleanse(_hash.data(), _hash.size());
		_hash.clear();
		_salt.clear();
		_iterations = 0;
		_name = "";
		_fullname = "";
		_permissions = 0;
		_defaultAdministrator = false;
	}
	uint32_t User::GetType()
	{
		return kFormType;
	}
	size_t User::Hash()
	{
		size_t h = std::hash<std::string>{}(_name);
		h ^= std::hash<std::string>{}(_fullname) + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2);
		h ^= std::hash<uint64_t>{}(_permissions) + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2);
		h ^= std::hash<std::string>{}(_hash) + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2);
		return h;
	}
	void User::CopyTo(ISerializable* other)
	{
		if (other) {
			ISerializable::CopyTo(other);
			if (auto user = other->As<User>(); user) {
				user->_name = _name;
				user->_fullname = _fullname;
				user->_permissions = _permissions;
				user->_defaultAdministrator = _defaultAdministrator;
				user->_iterations = _iterations;
				user->_salt = _salt;
				user->_hash = _hash;
			}
		}
	}
	std::string User::GetName()
	{
		return _name;
	}
	bool User::Authenticate(const std::string& password)
	{
		if (_hash.empty() || _salt.empty() || _iterations == 0) {
			BurnPasswordCheckTime(password);
			return false;
		}
		const std::string candidate = DeriveHash(password, _salt, _iterations);
		const bool ok = !candidate.empty() && candidate.size() == _hash.size() &&
		                CRYPTO_memcmp(candidate.data(), _hash.data(), _hash.size()) == 0;
		return ok;
	}
	bool User::ChangePassword(const std::string& oldpassword, const std::string& newpassword)
	{
		if (!Authenticate(oldpassword))
			return false;
		return ChangePassword(newpassword);
	}
	bool User::ChangePassword(const std::string& newpassword)
	{
		std::string salt(kSaltLength, '\0');
		if (RAND_bytes(reinterpret_cast<unsigned char*>(salt.data()), static_cast<int>(salt.size())) != 1)
			return false;
		std::string hash = DeriveHash(newpassword, salt, kHashIterations);
		if (hash.empty())
			return false;
		_salt = std::move(salt);
		_hash = std::move(hash);
		_iterations = kHashIterations;
		return true;
	}
	void User::BurnPasswordCheckTime(const std::string& password)
	{
		static const std::string salt(kSaltLength, 'x');
		(void)DeriveHash(password, salt, kHashIterations);
	}
	bool User::HasPermission(uint64_t permission) const
	{
		if (_permissions & UserPermissions::Root)
			return true;
		return (_permissions & permission) == permission;
	}
	void User::SetName(std::string name)
	{
		_name = std::move(name);
	}
	std::string User::GetFullName()
	{
		return _fullname;
	}
	void User::SetFullName(std::string fullname)
	{
		_fullname = std::move(fullname);
	}
	User::~User()
	{
		OPENSSL_cleanse(_hash.data(), _hash.size());
	}
	CommonLib::ISerializable* UserFactory::CreateForm(CommonLib::IData* data)
	{
		return new User;
	}
	UserFactory* UserFactory::GetSingleton()
	{
		static UserFactory factory;
		return std::addressof(factory);
	}
}
