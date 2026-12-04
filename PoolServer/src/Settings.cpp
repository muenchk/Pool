#include "Settings.h"

namespace PoolServer
{
	void Settings::LoadSettings(std::filesystem::path jsonpath)
	{
	}
	void Settings::SaveSettings(std::filesystem::path jsonpath)
	{
	}
	std::filesystem::path Settings::GetCertificatePath()
	{
		return "D:\\kmuench\\Documents\\Pool\\PoolServer\\build\\win-debug\\src\\data";
	}
	uint16_t Settings::GetPort()
	{
		return 30000;
	}
}
