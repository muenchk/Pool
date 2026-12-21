#include "Settings.h"

#include <cstdlib>

#include "CommonLib/Privileges.h"

namespace ClientN
{
	void Settings::LoadSettings(std::filesystem::path jsonpath)
	{
	}
	void Settings::SaveSettings(std::filesystem::path jsonpath)
	{
	}
	const char* Settings::GetApplicationName()
	{
#ifdef POOL_AGENT
		return "PoolAgent";
#else
		return "PoolClient";
#endif
	}
	std::filesystem::path Settings::GetCertificatePath()
	{
#ifdef POOL_AGENT
		// A service has an arbitrary working directory (System32 on Windows): use a fixed location when privileged.
		if (CommonLib::Privileges::IsRunningElevated()) {
#	if defined(_WIN32) || defined(_WIN64) || defined(__CYGWIN__)
			return "C:\\ProgramData\\Pool\\PoolAgent\\data";
#	else
			return "/var/lib/pool/poolagent";
#	endif
		}
		return std::filesystem::path("data") / "agent";
#else
		return std::filesystem::path("data") / "client";
#endif
	}
	uint16_t Settings::GetPort()
	{
		return 30000;
	}
	std::string ClientN::Settings::GetServerIP()
	{
		return "127.0.0.1";
	}
}
