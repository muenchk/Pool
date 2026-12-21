#pragma once

#include "CommonLib/Settings.h"

namespace ClientN
{
	class Settings : public CommonLib::ISettings
	{
	public:
		void LoadSettings(std::filesystem::path jsonpath);
		void SaveSettings(std::filesystem::path jsonpath);
		/// <summary>
		/// Directory holding this application's keys, certificates and pinned server keys.
		/// Differs per role, so agent and client can be enrolled side by side on one machine.
		/// </summary>
		std::filesystem::path GetCertificatePath();
		uint16_t GetPort();
		std::string GetServerIP();
		/// <summary>
		/// "PoolAgent" or "PoolClient"
		/// </summary>
		static const char* GetApplicationName();
	};
}
