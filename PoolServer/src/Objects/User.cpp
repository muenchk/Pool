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
		_passwordHash = Cryptography::Hash(_passwordHash->GetType(), newpassword);
		if (!_passwordHash)
			return false;
		return true;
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
