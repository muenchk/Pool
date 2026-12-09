#include "Objects/User.h"
#include "Definitions.h"


#include <openssl/sha.h>

using namespace CommonLib;

namespace ServerN
{
	bool User::ReadData(Buffer::ArrayBuffer& buffer, LoadResolver* resolver)
	{
		return false;
	}
	void User::InitializeEarly(LoadResolver* resolver)
	{
	}
	void User::InitializeLate(LoadResolver* resolver)
	{
	}
	void User::Delete()
	{
	}
	void User::Clear()
	{
		if (_passwordHash) {
			delete _passwordHash;
			_passwordHash = nullptr;
		}
		_name = "";
		_fullname = "";
	}
	uint32_t User::GetType()
	{
		return kFormType;
	}
	size_t User::Hash()
	{
		// TODO
		return 0;
	}
	void User::CopyTo(ISerializable* other)
	{
		if (other) {
			ISerializable::CopyTo(other);
			if (auto user = other->As<User>(); user) {
				user->_name = _name;
				user->_fullname = _fullname;
				if (user->_passwordHash)
					delete user->_passwordHash;
				if (_passwordHash)
					user->_passwordHash = _passwordHash->Clone();
				else
					user->_passwordHash = nullptr;
			}
		}
	}
	bool User::Authenticate(std::string password)
	{
		if (_passwordHash == nullptr)
			return false;
		Cryptography::IHash* hash = Cryptography::Hash(_passwordHash->GetType(), password);
		bool result = *hash == *_passwordHash;
		delete hash;
		return result;
	}
	bool User::ChangePassword(std::string oldpassword, std::string newpassword)
	{
		if (_passwordHash == nullptr)
			return false;

		Cryptography::IHash* hash = Cryptography::Hash(_passwordHash->GetType(), oldpassword);
		if (*hash == *_passwordHash) {
			auto hn = Cryptography::Hash(_passwordHash->GetType(), newpassword);
			if (hn != nullptr) {
				// change password
				delete hash;
				delete _passwordHash;
				_passwordHash = hn;
				return true;
			} else {
				delete hash;
				delete hn;
				return false;
			}
		} else {
			delete hash;
			return false;
		}
	}
	bool User::ChangePassword(std::string newpassword)
	{
		auto hash = Cryptography::Hash(_passwordHash->GetType(), newpassword);
		if (!hash) {
			delete hash;
			return false;
		}
		else
		{
			delete _passwordHash;
			_passwordHash = hash;
			return true;
		}
	}
	std::string User::GetName()
	{
		return _name;
	}
	void User::SetName(std::string name)
	{
		_name = name;
	}

	std::string User::GetFullName()
	{
		return _fullname;
	}
	void User::SetFullName(std::string fullname)
	{
		_fullname = fullname;
	}
	User::~User()
	{
		if (_passwordHash)
			delete _passwordHash;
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
