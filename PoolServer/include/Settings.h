#pragma once

#include "CommonLib/Settings.h"
#include "CommonLib/Network/DeviceKey.h"

using TrustLevel = CommonLib::Network::TrustLevel;

namespace ServerN
{
	class Settings : public CommonLib::ISettings
	{
		uint16_t _port = 30000;
		TrustLevel _trustLevel = TrustLevel::Unattested;
		std::filesystem::path _certificatePath = "data";

		void LoadServerSection(const json& j);
		void SaveServerSection(json& j) const;

	public:
		void LoadSettings(std::filesystem::path jsonpath);
		void SaveSettings(std::filesystem::path jsonpath);
		// all settings (common ones and the server's own) as json, for comparing
		json ToJson();
		std::filesystem::path GetCertificatePath();
		uint16_t GetPort();
		TrustLevel GetMinClientTrustLevel(); 
	};
}
