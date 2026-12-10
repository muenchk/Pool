#include "MessageHandler.h"

#include "server.h"

#include "CommonLib/Network/Communication.h"
#include "Communication.h"


#pragma push_macro("SendMessage")
#undef SendMessage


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

				try {
					auto imessage = CommonLib::Network::FunctionRegistry::CreateMessage(buffer);
					if (imessage) {
						communication->HandleMessage(message.clientFormID, imessage);
					}
				}
				catch (std::exception& e) {
					logwarn("Exception while decoding message: {}", e.what());
					logwarn("Message causing error: {}", std::string((char*)buffer.GetBuffer().first, buffer.Size()));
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
	bool MessageHandler::SendMessage(FormID clientFormID, unsigned char* data, size_t size)
	{
		// find client
		std::shared_ptr<Client> client;
		uint64_t clientID;
		// get client id
		{
			Spinlock guard3(_clientRegistryLock);

			if (auto itr = _clientRegistry.right.find(clientID); itr != _clientRegistry.right.end()) {
				clientID = itr->second;
			} else {
				logwarn("Cannot send message: client not registered");
				return false;
			}
		}
		// get client
		{
			Spinlock guard3(_clientMapLock);
			if (auto itr = _clientMap.find(clientID); itr != _clientMap.end()) {
				client = itr->second;
			} else {
				logwarn("Cannot send message: client not found");
				return false;
			}
		}
		// send message
		client->send(data, size);
		return true;
	}
	MessageHandler* MessageHandler::GetSingleton()
	{
		static MessageHandler handler;
		return std::addressof(handler);
	}
	void MessageHandler::StartAsyncHandler()
	{
		if (handler != nullptr)
		{
			// if the thread is there, then destroy and delete it
			// if it is joinable and not running it has already finished, but needs to be joined before
			// it can be destroyed savely
			handler->request_stop();
			handler->detach();
			handler->~jthread();
			delete handler;
			handler = nullptr;
		}
		handler = new std::jthread(std::bind(&MessageHandler::AsyncHandler, this, std::placeholders::_1));
	}
	void MessageHandler::StopAsyncHandler()
	{
		if (handler != nullptr) {
			handler->request_stop();
			handler->detach();
			handler->~jthread();
			delete handler;
			handler = nullptr;
		}
	}
	void MessageHandler::SetData(std::shared_ptr<IData> data)
	{
		_data = data;
	}
	void MessageHandler::RegisterClient(std::shared_ptr<Client> client, uint64_t clientID)
	{
		bool registered = false;
		FormID clientFormID = 0;
		{
			Spinlock guard(_computersLock);
			Spinlock guardc(_clientRegistryLock);

			for (auto& comp : _computers) {
				if (comp->GetIdentity() == clientID || comp->GetOldIdentity() == clientID) {
					_clientRegistry.insert({ clientID, comp->GetFormID() });
					clientFormID = comp->GetFormID();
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

			clientFormID = comp->GetFormID();

			Spinlock guard(_clientRegistryLock);
			_clientRegistry.insert({ clientID, comp->GetFormID() });
		}
		if (clientFormID != 0)
			Communication::GetSingleton()->Registered(clientFormID);

		Spinlock guard3(_clientMapLock);
		_clientMap.insert_or_assign(clientID, client);
	}
	void MessageHandler::UnregisterClient(uint64_t clientID)
	{
		FormID clientFormID = 0;
		{
			Spinlock guard(_clientRegistryLock);
			if (auto itr = _clientRegistry.left.find(clientID); itr != _clientRegistry.left.end()) {
				clientFormID = itr->second;
			} 
			_clientRegistry.left.erase(clientID);
		}
		if (clientFormID != 0)
			Communication::GetSingleton()->Unregistered(clientFormID);

		Spinlock guard3(_clientMapLock);
		_clientMap.erase(clientID);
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

#pragma pop_macro("SendMessage")
