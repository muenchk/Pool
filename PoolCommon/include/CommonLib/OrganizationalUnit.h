#pragma once

#include <string>

#include "CommonLib/Serializable.h"

namespace CommonLib
{
	namespace Network
	{
		class OrganizationalUnit : public ISerializable
		{
		public:
			virtual std::string GetName() = 0;

			virtual std::vector<Ref<OrganizationalUnit>> GetUnits() = 0;
		};
	}
}
