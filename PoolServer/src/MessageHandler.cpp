#include "MessageHandler.h"

#include "server.h"

#include "CommonLib/Network/Communication.h"
#include "Communication.h"
#include "UserManager.h"
#include "CommonLib/FunctionTask.h"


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
						// the message is owned by us from here on
						std::unique_ptr<CommonLib::Network::Functions::IMessage> owned(imessage);
						const uint64_t function = imessage->FunctionType();
						const uint64_t connectionID = message.connectionID;
						if (message.fromUserClient && (function == CommonLib::Network::ServerFunctions::Login || function == CommonLib::Network::ServerFunctions::Logout || Communication::IsManagementFunction(function))) {
							// session and server management is handled right here, in order: a login is complete before the next message of the connection is looked at
							communication->HandleUserMessage(connectionID, imessage);
						} else if (message.fromUserClient) {
							Dispatch(connectionID, function, std::move(owned), [communication, connectionID](CommonLib::Network::Functions::IMessage* m) { communication->HandleUserMessage(connectionID, m); });
						} else if (Communication::IsUserFunction(function)) {
							communication->RejectUserRequest(connectionID, imessage);
						} else {
							Dispatch(connectionID, function, std::move(owned), [communication, formID = message.clientFormID](CommonLib::Network::Functions::IMessage* m) { communication->HandleMessage(formID, m); });
						}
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
	void MessageHandler::FinishRequest(uint64_t connectionID)
	{
		std::unique_lock<std::mutex> guard(_inFlightMutex);
		if (auto itr = _inFlight.find(connectionID); itr != _inFlight.end() && itr->second > 0)
			itr->second--;
	}
	void MessageHandler::Dispatch(uint64_t connectionID, uint64_t function, std::unique_ptr<CommonLib::Network::Functions::IMessage> message, std::function<void(CommonLib::Network::Functions::IMessage*)> handler)
	{
		{
			std::unique_lock<std::mutex> guard(_inFlightMutex);
			int& count = _inFlight[connectionID];
			if (count >= kMaxInFlightPerConnection) {
				logwarn("Dropped function {} of connection {}: {} requests of this connection are already being handled", Utility::GetHex(function), Utility::GetHex(connectionID), count);
				return;
			}
			count++;
		}
		// std::function needs a copyable callable
		std::shared_ptr<CommonLib::Network::Functions::IMessage> shared(std::move(message));
		auto work = [this, connectionID, function, shared, handler]() {
			try {
				handler(shared.get());
			} catch (const std::exception& e) {
				logwarn("Handling function {} of connection {} failed: {}", Utility::GetHex(function), Utility::GetHex(connectionID), e.what());
			}
			FinishRequest(connectionID);
		};
		auto controller = _data ? _data->GetTaskController() : Ref<CommonLib::TaskController>();
		if (!controller) {
			logwarn("No task controller, handling function {} of connection {} right here", Utility::GetHex(function), Utility::GetHex(connectionID));
			work();
			return;
		}
		CommonLib::PostTask(*controller.get(), "Handle:" + Utility::GetHex(function), std::move(work));
	}
	void MessageHandler::ReceivedMessage(uint64_t clientID, unsigned char* data, size_t size)
	{
		Message mes;
		mes.connectionID = clientID;
		// Who sent this? Only authenticated, registered connections get here. UI clients are users, not Computers.
		std::shared_ptr<Client> sender;
		{
			Spinlock guard(_clientMapLock);
			if (auto itr = _clientMap.find(clientID); itr != _clientMap.end())
				sender = itr->second;
		}
		if (sender && !sender->isAgent()) {
			mes.fromUserClient = true;
		} else if (sender) {
			Spinlock guardc(_clientRegistryLock);
			if (auto itr = _clientRegistry.left.find(clientID); itr != _clientRegistry.left.end())
				mes.clientFormID = itr->second;
		}
		if (!sender || (!mes.fromUserClient && mes.clientFormID == 0)) {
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
		uint64_t clientID = 0;
		// get client id
		{
			Spinlock guard3(_clientRegistryLock);

			if (auto itr = _clientRegistry.right.find(clientFormID); itr != _clientRegistry.right.end()) {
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
	bool MessageHandler::IsLocalConnection(uint64_t connectionID)
	{
		Spinlock guard(_clientMapLock);
		if (auto itr = _clientMap.find(connectionID); itr != _clientMap.end())
			return itr->second->isLocal();
		return false;
	}
	void MessageHandler::FillOverview(CommonLib::Network::Functions::Server::OverviewResponse& overview, bool includeDevices)
	{
		overview.uiClientsOnline = 0;
		overview.agentsOnline = 0;
		overview.agents.clear();
		{
			Spinlock guard(_clientMapLock);
			for (auto& [id, client] : _clientMap) {
				if (!client->isAgent()) {
					overview.uiClientsOnline++;
					continue;
				}
				overview.agentsOnline++;
				if (includeDevices) {
					CommonLib::Network::Functions::Server::AgentInfo info;
					info.name = client->name();
					info.address = client->address();
					info.trust = CommonLib::Network::toString(client->trust());
					info.connectedSeconds = client->connectedSeconds();
					overview.agents.push_back(std::move(info));
				}
			}
		}
		std::sort(overview.agents.begin(), overview.agents.end(), [](auto& a, auto& b) { return a.name < b.name; });
		if (includeDevices) {
			Spinlock guard(_computersLock);
			overview.computersKnown = (uint32_t)_computers.size();
		} else {
			overview.agentsOnline = 0;  // device figures are only for those who may see devices
			overview.computersKnown = 0;
		}
		overview.hasDeviceInfo = includeDevices;
	}
	std::unordered_set<FormID> MessageHandler::OnlineComputers()
	{
		std::unordered_set<FormID> online;
		Spinlock guard(_clientRegistryLock);
		for (auto& entry : _clientRegistry.left)
			online.insert(entry.second);
		return online;
	}
	bool MessageHandler::SendToConnection(uint64_t connectionID, unsigned char* data, size_t size)
	{
		std::shared_ptr<Client> client;
		{
			Spinlock guard(_clientMapLock);
			if (auto itr = _clientMap.find(connectionID); itr != _clientMap.end())
				client = itr->second;
		}
		if (!client) {
			logwarn("Cannot send message: connection {} not found", Utility::GetHex(connectionID));
			return false;
		}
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
		if (!client->isAgent()) {
			// A UI client: a user at a keyboard, not a machine. No Computer form; it only talks to the user management.
			Spinlock guard3(_clientMapLock);
			_clientMap.insert_or_assign(clientID, client);
			return;
		}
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
		{
			std::unique_lock<std::mutex> guard(_inFlightMutex);
			_inFlight.erase(clientID);
		}
		UserManager::GetSingleton()->EndSession(clientID);
		Communication::GetSingleton()->ReleaseConnection(clientID);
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
