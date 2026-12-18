#pragma once

#include "CommonLib/IMessageHandler.h"

#pragma push_macro("SendMessage")
#undef SendMessage

class ClientConnection;

namespace ClientN
{
	class MessageHandler : public IMessageHandler
	{
		std::atomic<std::shared_ptr<ClientConnection>> connection;

		struct Message
		{
			unsigned char* data = nullptr;
			size_t size = 0;
			bool verified = false;
			size_t offset = 0;
		};

		std::jthread* handler = nullptr;

		ts_deque<Message> _queue;

		std::condition_variable _queueWait;
		std::mutex _queueMutex;

		void AsyncHandler(std::stop_token stop);
	public:

		static MessageHandler* GetSingleton();

		void StartAsyncHandler();
		void StopAsyncHandler();

		// Inherited via IMessageHandler
		virtual void ReceivedMessage(uint64_t clientID, unsigned char* data, size_t size);
		virtual void ReceivedVerifiedMessage(uint64_t clientID, unsigned char* data, size_t size, size_t offset);

		virtual bool SendMessage(FormID clientFormID, unsigned char* data, size_t size);

		void SetClientConnection(std::shared_ptr<ClientConnection> conn);
	};
}

#pragma pop_macro("SendMessage")
