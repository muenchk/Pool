#pragma once

#include "CommonLib/Settings.h"
#include "CommonLib/Network/DeviceKey.h"

using TrustLevel = CommonLib::Network::TrustLevel;

namespace ServerN
{
	class Settings : public CommonLib::ISettings
	{
	public:
		void LoadSettings(std::filesystem::path jsonpath);
		void SaveSettings(std::filesystem::path jsonpath);
		std::filesystem::path GetCertificatePath();
		uint16_t GetPort();
		TrustLevel GetMinClientTrustLevel(); 
	};
}
