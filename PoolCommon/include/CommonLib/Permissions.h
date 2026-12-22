#pragma once

#include <cstdint>

namespace CommonLib
{
	/// <summary>
	/// Permissions of a user account. Stored as a bit mask on the server's User object.
	/// </summary>
	struct UserPermissions
	{
		enum UserPermission : uint64_t
		{
			None = 0,
			Login = (uint64_t)1 << 0,
			ViewDevices = (uint64_t)1 << 1,
			ViewDeviceStatus = (uint64_t)1 << 2,
			EnrollDevice = (uint64_t)1 << 3,
			CreateNewUser = (uint64_t)1 << 4,
			ChangeUserCredentials = (uint64_t)1 << 5,
			/// <summary>
			/// May delete user accounts (never the default Administrator, never oneself).
			/// </summary>
			DeleteUser = (uint64_t)1 << 6,
			/// <summary>
			/// May organize the computers: create, rename and delete pools and move computers and pools between them.
			/// Viewing them needs ViewDevices.
			/// </summary>
			ManageUnits = (uint64_t)1 << 7,

			/// <summary>
			/// Server management: stop the server application / restart it / update it from an archive (local connections only) /
			/// save now / create a backup now. Each is a permission of its own.
			/// </summary>
			ShutdownServer = (uint64_t)1 << 20,
			RestartServer = (uint64_t)1 << 21,
			UpdateServer = (uint64_t)1 << 22,
			SaveServer = (uint64_t)1 << 23,
			BackupServer = (uint64_t)1 << 24,

			SubmitUserJobs = (uint64_t)1 << 10,
			SubmitRootJobs = (uint64_t)1 << 11,

			/// <summary>
			/// May grant permissions to other users (only permissions the granting user has themselves).
			/// Only the default "Administrator" account can hand this permission out: it is what makes a user an admin.
			/// </summary>
			GrantUserPermissions = (uint64_t)1 << 52,
			GrantDevicePermissions = (uint64_t)1 << 53,

			/// <summary>
			/// Implies every other permission. Only the default "Administrator" account has it; it can never be granted.
			/// </summary>
			Root = (uint64_t)1 << 63,
		};

		/// <summary>
		/// All permission bits that exist. Requests containing other bits are rejected.
		/// </summary>
		static constexpr uint64_t kAll = Login | ViewDevices | ViewDeviceStatus | EnrollDevice | CreateNewUser | ChangeUserCredentials | DeleteUser | ManageUnits |
		                                 ShutdownServer | RestartServer | UpdateServer | SaveServer | BackupServer |
		                                 SubmitUserJobs | SubmitRootJobs | GrantUserPermissions | GrantDevicePermissions | Root;
		/// <summary>
		/// Every new account gets this without anybody having to grant it.
		/// </summary>
		static constexpr uint64_t kDefault = Login;
		/// <summary>
		/// Permissions that can never be handed out by anybody: they belong to the default Administrator only.
		/// </summary>
		static constexpr uint64_t kNeverGrantable = Root;
	};

	struct DevicePermissions
	{
		enum DevicePermission : uint64_t
		{
			None = 0,
			SubmitStatus = (uint64_t)1 << 0,
			RunTasks = (uint64_t)1 << 1,
			RunPrograms = (uint64_t)1 << 2,
		};
	};

	/// <summary>
	/// Name of the account that exists on every server. It can only log in from the machine the server runs on.
	/// </summary>
	inline constexpr const char* kAdministratorName = "Administrator";
}
