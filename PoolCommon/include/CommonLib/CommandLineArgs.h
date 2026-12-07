#pragma once

#include "CommonLib/BufferOperations.h"

namespace CommonLib
{
	class CommandLineArgs;
}

namespace Hashing
{
	size_t hash(CommonLib::CommandLineArgs& cmdArgs);
}

namespace CommonLib
{
	class CommandLineArgs
	{
	private:
		static const uint32_t version = 0x1;

	protected:
		std::string _cmdArgsLinux = "";
		std::string _cmdArgsWindows = "";

	public:
		CommandLineArgs(std::string linuxArgs, std::string windowsArgs);

		std::string GetLinuxArgs();

		std::string GetWindowsArgs();

		size_t GetDataSize();
		bool WriteData(Buffer::ArrayBuffer& buffer);
		bool ReadData(Buffer::ArrayBuffer& buffer);

		void Clear();

		size_t hash();
	};
}
