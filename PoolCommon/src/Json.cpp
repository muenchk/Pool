#include "CommonLib/Json.h"
#include "CommonLib/Utility.h"

namespace CommonLib
{
	std::string Json::GetStdStr(const char* key, const json& obj, std::string def)
	{
		return obj.contains(key) && obj[key].is_string() ? obj[key].get<std::string>() : def;
	}
	std::string Json::GetStdStr(std::string key, const json& obj, std::string def)
	{
		return obj.contains(key) && obj[key].is_string() ? obj[key].get<std::string>() : def;
	}
	int Json::GetInt(const char* key, const json& obj, int def)
	{
		return obj.contains(key) && obj[key].is_number_integer() ? obj[key].get<int>() : def;
	}
	int Json::GetInt(std::string key, const json& obj, int def)
	{
		return obj.contains(key) && obj[key].is_number_integer() ? obj[key].get<int>() : def;
	}
	json::array_t Json::GetArray(const char* key, const json& obj)
	{
		return obj.contains(key) && obj[key].is_array() ? obj[key].get<json::array_t>() : json::array_t{};
	}
	json::array_t Json::GetArray(std::string key, const json& obj)
	{
		return obj.contains(key) && obj[key].is_array() ? obj[key].get<json::array_t>() : json::array_t{};
	}
	bool Json::GetBool(const char* key, const json& obj, bool def)
	{
		return obj.contains(key) && obj[key].is_boolean() ? obj[key].get<bool>() : def;
	}
	bool Json::GetBool(std::string key, const json& obj, bool def)
	{
		return obj.contains(key) && obj[key].is_boolean() ? obj[key].get<bool>() : def;
	}
	float Json::GetFloat(const char* key, const json& obj, float def)
	{
		return obj.contains(key) && obj[key].is_number_float() ? obj[key].get<float>() : def;
	}
	float Json::GetFloat(std::string key, const json& obj, float def)
	{
		return obj.contains(key) && obj[key].is_number_float() ? obj[key].get<float>() : def;
	}

	int Json::GetInt_Rand_MinMax(std::string key, const json& obj, int min, int max)
	{
		min = GetInt(key + "_min", obj, min);
		max = GetInt(key + "_max", obj, max);
		if (min < max)
			return Utility::RandomInt(min, max);
		else
			return min;
	}
	float Json::GetFloat_Rand_MinMax(std::string key, const json& obj, float min, float max)
	{
		min = GetFloat(key + "_min", obj, min);
		max = GetFloat(key + "_max", obj, max);
		if (min <= max)
			return Utility::RandomFloat(min, max);
		else
			return min;
	}
	std::vector<std::string> Json::GetStringArray(std::string key, const json& obj)
	{
		std::vector<std::string> res;
		if (obj.contains(key) && obj[key].is_array()) {
			for (auto entry : obj[key]) {
				if (entry.is_string())
					res.push_back(entry.get<std::string>());
			}
		}
		return res;
	}
	std::vector<int> Json::GetIntArray(std::string key, const json& obj)
	{
		std::vector<int> res;
		if (obj.contains(key) && obj[key].is_array()) {
			for (auto entry : obj[key]) {
				if (entry.is_number())
					res.push_back(entry.get<int>());
			}
		}
		return res;
	}
}
