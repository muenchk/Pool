#include "CommonLib/CommandLineArgs.h"

size_t Hashing::hash(CommonLib::CommandLineArgs& cmdArgs)
{
	return cmdArgs.hash();
}

namespace CommonLib
{

	CommandLineArgs::CommandLineArgs(std::string linuxArgs, std::string windowsArgs)
	{
		_cmdArgsLinux = linuxArgs;
		_cmdArgsWindows = windowsArgs;
	}

	std::string CommandLineArgs::GetLinuxArgs()
	{
		return _cmdArgsLinux;
	}

	std::string CommandLineArgs::GetWindowsArgs()
	{
		return _cmdArgsWindows;
	}

	size_t CommandLineArgs::GetDataSize()
	{
		size_t sz = 4  // version
			;
		sz += Buffer::_sizeof(_cmdArgsLinux);
		sz += Buffer::_sizeof(_cmdArgsWindows);

		return sz;
	}
	bool CommandLineArgs::WriteData(Buffer::ArrayBuffer& buffer)
	{
		SAVE_WRITE(buffer, uint32_t, version);
		SAVE_WRITE(buffer, std::string, _cmdArgsLinux);
		SAVE_WRITE(buffer, std::string, _cmdArgsWindows);

		return true;
	}
	bool CommandLineArgs::ReadData(Buffer::ArrayBuffer& buffer)
	{
		uint32_t vers = buffer.Read<uint32_t>();

		switch (vers) {
		case 0x1:
			{
				_cmdArgsLinux = buffer.Read<std::string>();
				_cmdArgsWindows = buffer.Read<std::string>();
			}
			return true;
		default:
			return false;
		}
	}

	void CommandLineArgs::Clear()
	{
		_cmdArgsLinux.clear();
		_cmdArgsWindows.clear();
	}

	size_t CommandLineArgs::hash()
	{
		size_t hs = std::hash<std::string>{}(_cmdArgsLinux);
		hs = hs ^ (std::hash<std::string>{}(_cmdArgsWindows) << 1);

		return hs;
	}
}
