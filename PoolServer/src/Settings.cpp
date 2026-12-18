#include "Settings.h"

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
		return 30000;
	}
	TrustLevel Settings::GetMinClientTrustLevel()
	{
		return TrustLevel::Unattested;
	}
}
