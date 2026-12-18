#pragma once
#include <filesystem>
#include <string>

namespace CommonLib
{
	namespace Network
	{
		// Reads a whole file. Throws if it cannot be opened.
		std::string readFile(const std::filesystem::path& p);

		// Atomically replaces `p` (temp file + fsync + rename; never leaves a half-written file).
		// `mode` is the POSIX permission mask (0600 ...); on Windows it is translated to an ACL.
		void writeFile(const std::filesystem::path& p, const std::string& data, unsigned int mode);
	}
}
