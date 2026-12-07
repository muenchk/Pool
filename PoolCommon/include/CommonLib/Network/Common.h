#pragma once

#include "CommonLib/Logging.h"

#include <openssl/ssl.h>
#include <openssl/x509v3.h>
#include <openssl/err.h>
#include <string>

namespace CommonLib
{
	namespace Network
	{
		// Drains OpenSSL's (thread-local) error queue into one string.
		inline std::string sslErrors()
		{
			std::string out;
			char buf[256];
			while (unsigned long e = ERR_get_error()) {
				ERR_error_string_n(e, buf, sizeof buf);
				if (!out.empty())
					out += "; ";
				out += buf;
			}
			return out;
		}
		template <class... Args>
		struct [[maybe_unused]] __fail
		{
			__fail() = delete;

			explicit __fail(
				std::string func,
				fmt::format_string<Args...> a_fmt,
				Args&&... a_args,
				std::source_location a_loc = std::source_location::current())
			{
				std::string e = sslErrors();
				std::string parmes = fmt::format(a_fmt, std::forward<Args>(a_args)...);
				std::string mes = fmt::format("{:<25} {} {} {:<30}\t{}\t sslError: {}", std::filesystem::path(a_loc.file_name()).filename().string() + "(" + std::to_string(static_cast<int>(a_loc.line())) + "):", "[critical]", Logging::TimePassed(), "[" + func + "]", parmes, e + "\n");
				Logging::LogMessage(Logging::MessageType::Log, mes);

				throw std::runtime_error(parmes + ", sslError: " + e);
			}
		};

		template <class... Args>
		__fail(std::string, fmt::format_string<Args...>, Args&&...) -> __fail<Args...>;

	#define fail(...)                                                \
		static_cast<void>(__fail(__func__ __VA_OPT__(, ) __VA_ARGS__)); 
	}
}
