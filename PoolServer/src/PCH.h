#pragma once

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define IMGUI_DEFINE_MATH_OPERATORS

#if defined(_WIN32) || defined(_WIN64) || defined(__CYGWIN__)
#	include "Windows.h"
#endif

#include <array>
#include <map>
#include <numbers>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <exception>
#include <deque>

#pragma warning(push)

#include <codecvt>

#include <boost/container/set.hpp>
#include <boost/container/string.hpp>
#include <boost/container/vector.hpp>
#include <boost/smart_ptr.hpp>
#include <boost/smart_ptr/make_shared.hpp>
#include <boost/unordered_map.hpp>
#include <boost/unordered/unordered_flat_map.hpp>
#include <boost/bimap.hpp>

#include <fmt/format.h>

#include <nlohmann/json.hpp>

using namespace std::literals;
using namespace std::string_literals;
using namespace std::string_view_literals;

#include "CommonLib/CommonLib.h"

using namespace CommonLib;

#include "CommonLib/Logging.h"

#ifdef NDEBUG
#	include <spdlog/sinks/basic_file_sink.h>
#else
#	include <spdlog/sinks/msvc_sink.h>
#endif
#pragma warning(pop)

#define DLLEXPORT __declspec(dllexport)

namespace stl
{
	template <class CharT>
	using basic_zstring = std::basic_string_view<CharT>;

	using zstring = basic_zstring<char>;
	using zwstring = basic_zstring<wchar_t>;
}
