#include "MessageHandler.h"

#include "server.h"

#include "CommonLib/Network/Communication.h"
#include "Communication.h"

using IPAddress = CommonLib::Network::IPAddress;
using ArrayBuffer = CommonLib::Buffer::ArrayBuffer;

namespace ServerN
{
	void MessageHandler::AsyncHandler(std::stop_token stop)
	{
		auto communication = Communication::GetSingleton();
		while (stop.stop_requested() == false) {
			// main loop for writing logs
			std::unique_lock<std::mutex> guard(_queueMutex);
			_queueWait.wait_for(guard, std::chrono::milliseconds(100), [&] { return _queue.empty() == false; });
			auto top = _queue.get_pop_front();
			if (top.has_value()) {
				Message message = top.value();
				ArrayBuffer buffer(message.data, 0, message.size);

				// IS THERE SOME OTHER INFORMATION IN THIS FRAME?

				auto imessage = CommonLib::Network::FunctionRegistry::CreateMessage(buffer);
				if (imessage) {
					communication->HandleMessage(message.clientFormID, imessage);
				}

				delete message.data;
			}
		}
	}
	void MessageHandler::ReceivedMessage(uint64_t clientID, unsigned char* data, size_t size)
	{
		Message mes;
		{
			Spinlock guardc(_clientRegistryLock);
			if (auto itr = _clientRegistry.left.find(clientID); itr != _clientRegistry.left.end()) {
				mes.clientFormID = itr->second;
			} 
		}
		if (mes.clientFormID == 0) {
			logwarn("Dropped message from unregistered client {}", Utility::GetHex(clientID));
			delete data;
			return;
		}
		mes.data = data;
		mes.size = size;
		_queue.push_back(mes);
		_queueWait.notify_one();
	}
	MessageHandler* MessageHandler::GetSingleton()
	{
		static MessageHandler handler;
		return std::addressof(handler);
	}
	void MessageHandler::SetData(std::shared_ptr<IData> data)
	{
		_data = data;
	}
	void MessageHandler::RegisterClient(std::shared_ptr<Client> client, uint64_t clientID)
	{
		bool registered = false;
		{
			Spinlock guard(_computersLock);
			Spinlock guardc(_clientRegistryLock);

			for (auto& comp : _computers) {
				if (comp->GetIdentity() == clientID || comp->GetOldIdentity() == clientID) {
					_clientRegistry.insert({ clientID, comp->GetFormID() });
					registered = true;
					break;
				}
			}
		}
		if (!registered) {
			loginfo("Client with identity {} can not be matched to a known Computer. Creating new computer with minimal Permissions", clientID);
			auto comp = _data->CreateForm<Computer>();
			comp->SetIdentity(clientID);
			comp->SetName("Unknonwn");
			IPAddress ip;
			auto endpoint = client->GetRemoteEndpoint();
			auto address = endpoint.address();
			auto ipv4 = address.to_v4();
			auto bytes = ipv4.to_bytes();
			ip.addr[0] = bytes[0];
			ip.addr[1] = bytes[1];
			ip.addr[2] = bytes[2];
			ip.addr[3] = bytes[3];
			comp->SetIPAddress(ip);

			Spinlock guard(_clientRegistryLock);
			_clientRegistry.insert({ clientID, comp->GetFormID() });
		}
	}
	void MessageHandler::UnregisterClient(uint64_t clientID)
	{
		Spinlock guard(_clientRegistryLock);
		_clientRegistry.left.erase(clientID);
	}
	void MessageHandler::RegisterComputer(Ref<Computer> computer)
	{
		Spinlock guard(_computersLock);
		_computers.insert(computer);
	}
	void MessageHandler::UnregisterComputer(Ref<Computer> computer)
	{
		Spinlock guard(_computersLock);
		_computers.erase(computer);
	}
	void MessageHandler::UnregisterComputer(FormID computer)
	{
		Spinlock guard(_computersLock);
		for (auto itr = _computers.begin(); itr != _computers.end(); itr++) {
			auto& comp = *itr;
			if (comp->GetFormID() == computer)
				itr = _computers.erase(itr);
		}
	}
}
