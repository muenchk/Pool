#pragma once

#include <list>

namespace CommonLib
{

	struct FormTypeAdditional
	{
		enum FormTypeAdditionals
		{
			User = 'USER',
		};
	};

	struct UserPermissions
	{
		enum UserPermission : uint64_t
		{
			None = 0,
			Login = 1 << 0,
			ViewDevices = 1 << 1,
			ViewDeviceStatus = 1 << 2,
			EnrollDevice = 1 << 3,
			CreateNewUser = 1 << 4,
			ChangeUserCredentials = 1 << 5,

			SubmitUserJobs = 1 << 10,
			SubmitRootJobs = 1 << 11,

			GrantUserPermissions = (uint64_t)1 << 52,
			GrantDevicePermissions = (uint64_t)1 << 53,

			Root = (uint64_t)1 << 63,
		};
	};

	struct DevicePermissions
	{
		enum DevicePermission : uint64_t
		{
			None = 0,
			SubmitStatus = 1 << 0,
			RunTasks = 1 << 1,
			RunPrograms = 1 << 2,
		};
	};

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
