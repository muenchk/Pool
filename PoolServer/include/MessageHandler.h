#pragma once

#include "CommonLib/IMessageHandler.h"
#include "CommonLib/Network/Computer.h"

using Computer = CommonLib::Network::Computer;

class Client;

namespace ServerN
{

	class MessageHandler : public CommonLib::IMessageHandler
	{
		struct Message
		{
			uint64_t clientFormID = 0;
			unsigned char* data = nullptr;
			size_t size = 0;
		};

		std::jthread* handler = nullptr;

		ts_deque<Message> _queue;

		std::condition_variable _queueWait;
		std::mutex _queueMutex;

		std::shared_ptr<IData> _data;

		std::set<Ref<Computer>> _computers;
		std::atomic_flag _computersLock = ATOMIC_FLAG_INIT;

		boost::bimap<uint64_t, FormID> _clientRegistry;
		std::atomic_flag _clientRegistryLock = ATOMIC_FLAG_INIT;

		void AsyncHandler(std::stop_token stop);

	public:
		// Inherited via IMessageHandler
		virtual void ReceivedMessage(uint64_t clientID, unsigned char* data, size_t size);

		static MessageHandler* GetSingleton();

		void SetData(std::shared_ptr<IData> data);

		void RegisterClient(std::shared_ptr<Client> client, uint64_t clientID);

		void UnregisterClient(uint64_t clientID);

		void RegisterComputer(Ref<Computer> computer);
		void UnregisterComputer(Ref<Computer> computer);
		void UnregisterComputer(FormID computer);
	};
}
