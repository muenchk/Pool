/*
* Copyright		@Kai Münch		2026
* This is a preexisting file.
*/

#include "Function.h"
#include "BufferOperations.h"
#include "Logging.h"
#include "Utility.h"

namespace CommonLib
{
	size_t IFunction::GetLength()
	{
		return 8;  // type
	}

	bool IFunction::WriteData(Buffer::ArrayBuffer& buffer)
	{
		SAVE_WRITE(buffer, uint64_t, GetType());
		return true;
	}
	unsigned char* IFunction::GetData(size_t& size)
	{
		unsigned char* buffer = new unsigned char[GetLength()];
		size_t off = 0;
		Buffer::Write(GetType(), buffer, off);
		size = off;
		return buffer;
	}
}
