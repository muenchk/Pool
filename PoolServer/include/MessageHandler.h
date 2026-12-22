#pragma once

#include "CommonLib/IMessageHandler.h"
#include "CommonLib/Network/Computer.h"
#include "CommonLib/Network/UserMessages.h"
#include "CommonLib/Network/ServerMessages.h"
#include <unordered_set>
#include <unordered_map>
#include <functional>
#include <memory>
#include <mutex>

using Computer = CommonLib::Network::Computer;

class Client;

#pragma push_macro("SendMessage")
#undef SendMessage


namespace ServerN
{

	class MessageHandler : public CommonLib::IMessageHandler
	{
		struct Message
		{
			uint64_t clientFormID = 0;
			// the connection the message arrived on, and whether that is a UI client (user) rather than an agent (Computer)
			uint64_t connectionID = 0;
			bool fromUserClient = false;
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

		boost::unordered_flat_map<uint64_t, std::shared_ptr<Client>> _clientMap;
		std::atomic_flag _clientMapLock = ATOMIC_FLAG_INIT;

		void AsyncHandler(std::stop_token stop);

		// Requests handled by tasks right now, per connection. A connection that has too many in flight gets further requests dropped.
		static constexpr int kMaxInFlightPerConnection = 64;
		std::unordered_map<uint64_t, int> _inFlight;
		std::mutex _inFlightMutex;
		void FinishRequest(uint64_t connectionID);
		/// <summary>
		/// Hands a request to the TaskController: [handler] runs as a task (the message is owned by it)
		/// </summary>
		void Dispatch(uint64_t connectionID, uint64_t function, std::unique_ptr<CommonLib::Network::Functions::IMessage> message, std::function<void(CommonLib::Network::Functions::IMessage*)> handler);

	public:
		// Inherited via IMessageHandler
		virtual void ReceivedMessage(uint64_t clientID, unsigned char* data, size_t size);

		virtual bool SendMessage(FormID clientFormID, unsigned char* data, size_t size);

		// Sends to a connection id (UI clients have no Computer form, so they are addressed by connection)
		bool SendToConnection(uint64_t connectionID, unsigned char* data, size_t size);
		// the Computer forms whose agent is connected right now
		std::unordered_set<FormID> OnlineComputers();
		// whether the connection comes from the machine the server runs on (false if the connection is gone)
		bool IsLocalConnection(uint64_t connectionID);
		// Fills the connection / device part of the server overview. Device details only if [includeDevices].
		void FillOverview(CommonLib::Network::Functions::Server::OverviewResponse& overview, bool includeDevices);

		static MessageHandler* GetSingleton();

		void StartAsyncHandler();
		void StopAsyncHandler();

		void SetData(std::shared_ptr<IData> data);

		void RegisterClient(std::shared_ptr<Client> client, uint64_t clientID);

		void UnregisterClient(uint64_t clientID);

		void RegisterComputer(Ref<Computer> computer);
		void UnregisterComputer(Ref<Computer> computer);
		void UnregisterComputer(FormID computer);
	};
}

#pragma pop_macro("SendMessage")
