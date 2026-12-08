#pragma once

#include <list>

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

		SubmitJobs = 1 << 10,

		GrantPermissionsUsers = (uint64_t)1 << 62,
		GrantPermissionsDevices = (uint64_t)1 << 63,
	};
};

struct DevicePermissions
{
	enum DevicePermission : uint64_t
	{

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
		for (auto& perm : _permissions)
		{
			if (perm.permission == permission)
			{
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
