#include "Settings.h"

#include <cstdlib>

namespace ServerN
{
	void Settings::LoadSettings(std::filesystem::path jsonpath)
	{
	}
	void Settings::SaveSettings(std::filesystem::path jsonpath)
	{
	}
	std::filesystem::path Settings::GetCertificatePath()
	{
		return "data";
	}
	uint16_t Settings::GetPort()
	{
		// Optional override (testing / running several instances side by side).
		if (const char* p = std::getenv("FLEET_SERVER_PORT")) {
			const int v = std::atoi(p);
			if (v > 0 && v < 65536)
				return static_cast<uint16_t>(v);
		}
		return 30000;
	}
	TrustLevel Settings::GetMinClientTrustLevel()
	{
		return TrustLevel::Unattested;
	}
}
