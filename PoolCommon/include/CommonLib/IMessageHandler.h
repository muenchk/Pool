#pragma once

#include "Serializable.h"

#pragma push_macro("SendMessage")
#undef SendMessage

namespace CommonLib
{
	class IMessageHandler
	{
	public:
		virtual void ReceivedMessage(uint64_t clientID, unsigned char* data, size_t size) = 0;

		virtual bool SendMessage(FormID clientFormID, unsigned char* data, size_t size) = 0;
	};
}

#pragma pop_macro("SendMessage")
