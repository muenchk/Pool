#pragma once

#include "CommonLib/Settings.h"

namespace ClientN
{
	class Settings : public CommonLib::ISettings
	{
	public:
		void LoadSettings(std::filesystem::path jsonpath);
		void SaveSettings(std::filesystem::path jsonpath);
		std::filesystem::path GetCertificatePath();
		uint16_t GetPort();
		std::string GetServerIP();
	};
}
