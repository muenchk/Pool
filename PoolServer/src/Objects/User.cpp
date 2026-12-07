#include "Objects/User.h"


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
		return 0;
	}
	size_t User::Hash()
	{
		return size_t();
	}
}
