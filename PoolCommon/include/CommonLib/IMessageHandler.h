#pragma once

namespace CommonLib
{
	class IMessageHandler
	{
	public:
		virtual void ReceivedMessage(uint64_t clientID, unsigned char* data, size_t size) = 0;
	};
}
