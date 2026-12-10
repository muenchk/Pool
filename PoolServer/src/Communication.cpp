#include "Communication.h"
#include "ObjectRegistry.h"

namespace ServerN
{
	Communication* Communication::GetSingleton()
	{
		static Communication comm;
		return std::addressof(comm);
	}
}
