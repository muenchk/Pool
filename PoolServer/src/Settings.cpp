#include "Settings.h"
#include "CommonLib/Logging.h"
#include "CommonLib/Json.h"

#include <cstdlib>
#include <fstream>
#include <system_error>

namespace ServerN
{
	static const char* const kServerSection = "Server";

	void Settings::LoadServerSection(const json& j)
	{
		const json empty = json::object();
		const json& s = j.contains(kServerSection) && j[kServerSection].is_object() ? j[kServerSection] : empty;
		_certificatePath = CommonLib::Json::GetStdStr("certificatePath", s, _certificatePath.string());
		const int port = CommonLib::Json::GetInt("port", s, _port);
		if (port > 0 && port < 65536)
			_port = static_cast<uint16_t>(port);
		else
			logwarn("invalid server port {} in settings, keeping {}", port, _port);
		const std::string trust = CommonLib::Json::GetStdStr("minClientTrust", s, CommonLib::Network::toString(_trustLevel));
		bool found = false;
		for (auto t : { TrustLevel::Unattested, TrustLevel::TpmUnverifiedEk, TrustLevel::TpmAttested }) {
			if (trust == CommonLib::Network::toString(t)) {
				_trustLevel = t;
				found = true;
			}
		}
		if (!found)
			logwarn("unknown minClientTrust \"{}\" in settings, keeping {}", trust, CommonLib::Network::toString(_trustLevel));
	}
	void Settings::SaveServerSection(json& j) const
	{
		j[kServerSection]["certificatePath"] = _certificatePath.string();
		j[kServerSection]["port"] = _port;
		j[kServerSection]["minClientTrust"] = CommonLib::Network::toString(_trustLevel);
	}
	void Settings::LoadSettings(std::filesystem::path jsonpath)
	{
		json j = json::object();
		if (!jsonpath.empty() && std::filesystem::exists(jsonpath)) {
			try {
				std::ifstream in(jsonpath);
				j = json::parse(in, nullptr, true, true);  // allow comments
				if (!j.is_object())
					j = json::object();
			} catch (const std::exception& e) {
				logcritical("failed to parse settings file {}: {}; using defaults", jsonpath.string(), e.what());
				j = json::object();
			}
		}
		ISettings::LoadSettings(j);
		LoadServerSection(j);
	}
	json Settings::ToJson()
	{
		json j = json::object();
		ISettings::SaveSettings(j);
		SaveServerSection(j);
		return j;
	}
	void Settings::SaveSettings(std::filesystem::path jsonpath)
	{
		if (jsonpath.empty())
			return;
		json j = json::object();
		// keep keys we do not know about
		if (std::filesystem::exists(jsonpath)) {
			try {
				std::ifstream in(jsonpath);
				j = json::parse(in, nullptr, true, true);
				if (!j.is_object())
					j = json::object();
			} catch (...) {
				j = json::object();
			}
		}
		ISettings::SaveSettings(j);
		SaveServerSection(j);

		std::error_code ec;
		if (jsonpath.has_parent_path())
			std::filesystem::create_directories(jsonpath.parent_path(), ec);
		auto tmp = jsonpath;
		tmp += ".tmp";
		{
			std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
			if (!out) {
				logcritical("failed to write settings file {}", tmp.string());
				return;
			}
			out << j.dump(4) << '\n';
			if (!out.flush()) {
				logcritical("failed to write settings file {}", tmp.string());
				return;
			}
		}
		std::filesystem::rename(tmp, jsonpath, ec);
		if (ec)
			logcritical("failed to replace settings file {}: {}", jsonpath.string(), ec.message());
	}
	std::filesystem::path Settings::GetCertificatePath()
	{
		return _certificatePath;
	}
	uint16_t Settings::GetPort()
	{
		// Optional override (testing / running several instances side by side).
		if (const char* p = std::getenv("FLEET_SERVER_PORT")) {
			const int v = std::atoi(p);
			if (v > 0 && v < 65536)
				return static_cast<uint16_t>(v);
		}
		return _port;
	}
	TrustLevel Settings::GetMinClientTrustLevel()
	{
		return _trustLevel;
	}
}
