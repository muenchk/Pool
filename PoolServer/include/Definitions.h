#pragma once

#include <list>

#include "CommonLib/Permissions.h"

namespace CommonLib
{

	struct FormTypeAdditional
	{
		enum FormTypeAdditionals : uint64_t
		{
			User = 'USER',
			AdministrativeSchedule = 'ASCH'
		};
	};

	// UserPermissions / DevicePermissions live in CommonLib/Permissions.h (shared with the UI client).

	struct ACL
	{
	public:
		struct Permissions
		{
			uint64_t permission = 0;
			uint64_t payload = 0;
		};

		bool HasPermission(uint64_t permission, uint64_t& payload)
		{
			for (auto& perm : _permissions) {
				if (perm.permission == permission) {
					payload = perm.payload;
					return true;
				}
			}
			return false;
		}

		void AddUserPermission(uint64_t permission, uint64_t payload)
		{
			uint64_t tmp;
			if (!HasPermission(permission, tmp)) {
			}
		}

	private:
		std::list<Permissions> _permissions;
	};
}
