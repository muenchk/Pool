#pragma once

#include <nlohmann/json.hpp>

using json = nlohmann::json;

namespace CommonLib
{
	class Json
	{
	public:
		static std::string GetStdStr(const char* key, const json& obj, std::string def = "");
		static std::string GetStdStr(std::string key, const json& obj, std::string def = "");

		static int GetInt(const char* key, const json& obj, int def = 0);
		static int GetInt(std::string key, const json& obj, int def = 0);

		static uint32_t GetUInt(const char* key, const json& obj, uint32_t def = 0);
		static uint32_t GetUInt(std::string key, const json& obj, uint32_t def = 0);

		static int64_t GetLong(const char* key, const json& obj, int64_t def = 0);
		static int64_t GetLong(std::string key, const json& obj, int64_t def = 0);

		static bool GetBool(const char* key, const json& obj, bool def = false);
		static bool GetBool(std::string key, const json& obj, bool def = false);

		static float GetFloat(const char* key, const json& obj, float def = 0.f);
		static float GetFloat(std::string key, const json& obj, float def = 0.f);

		static std::chrono::seconds GetSeconds(const char* key, const json& obj, std::chrono::seconds def = 0s);
		static std::chrono::seconds GetSeconds(std::string key, const json& obj, std::chrono::seconds def = 0s);

		static std::chrono::microseconds GetMicroSeconds(const char* key, const json& obj, std::chrono::microseconds def = 0s);
		static std::chrono::microseconds GetMicroSeconds(std::string key, const json& obj, std::chrono::microseconds def = 0s);

		static std::chrono::nanoseconds GetNanoSeconds(const char* key, const json& obj, std::chrono::nanoseconds def = 0s);
		static std::chrono::nanoseconds GetNanoSeconds(std::string key, const json& obj, std::chrono::nanoseconds def = 0s);

		static json::array_t GetArray(const char* key, const json& obj);
		static json::array_t GetArray(std::string key, const json& obj);

		static int GetInt_Rand_MinMax(std::string key, const json& obj, int min = 1, int max = 10);

		static float GetFloat_Rand_MinMax(std::string key, const json& obj, float min = 1, float max = 10);

		template <typename T>
			requires std::is_scalar_v<T>
		static std::vector<T> GetTypedList(std::string key, const json& obj)
		{
			std::vector<T> list;

			if (obj.contains(key) && obj[key].is_array()) {
				json::array_t array = obj[key].get<json::array_t>();
				// each entry is expected to be FormID|Plugin
				for (auto& entry : array) {
					if (entry.is_primitive())
						list.push_back(entry.get<T>());
				}
			}
			return list;
		}

		static std::vector<std::string> GetStringArray(std::string key, const json& obj);
		static std::vector<int> GetIntArray(std::string key, const json& obj);
	};
}
