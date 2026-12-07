#include "CommonLib/Privileges.h"

namespace CommonLib
{

	bool Privileges::IsRunningElevated()
	{
#ifdef _WIN32

		BOOL elevated = FALSE;
		HANDLE token = nullptr;

		if (!OpenProcessToken(
				GetCurrentProcess(),
				TOKEN_QUERY,
				&token)) {
			return false;
		}

		TOKEN_ELEVATION elevation{};
		DWORD size = 0;

		BOOL success = GetTokenInformation(
			token,
			TokenElevation,
			&elevation,
			sizeof(elevation),
			&size);

		CloseHandle(token);

		return success && elevation.TokenIsElevated != 0;

#else

		return geteuid() == 0;

#endif
	}
}
