#pragma once

#include "CommonLib/Settings.h"

namespace ServerN
{
	class Settings : public CommonLib::Settings
	{
	public:
		void LoadSettings(std::filesystem::path jsonpath);
		void SaveSettings(std::filesystem::path jsonpath);
		std::filesystem::path GetCertificatePath();
		uint16_t GetPort();
	};
}
