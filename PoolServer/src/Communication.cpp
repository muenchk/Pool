#include "Communication.h"
#include "MessageHandler.h"
#include "CommonLib/Network/UserMessages.h"
#include "CommonLib/Network/ServerMessages.h"
#include <openssl/crypto.h>

#pragma push_macro("SendMessage")
#undef SendMessage

using ServerFunctions = CommonLib::Network::ServerFunctions;
using ClientFunctions = CommonLib::Network::ClientFunctions;

using namespace CommonLib::Network;
using namespace CommonLib::Network::Functions;

namespace ServerN
{
	Communication* Communication::GetSingleton()
	{
		static Communication comm;
		return std::addressof(comm);
	}
	void Communication::HandleMessage(FormID client, IMessage* message)
	{
		switch (message->FunctionType()) {
		case ServerFunctions::PostClientInfo:
			Handler_PostClientInfo(client, message);
			break;
		case ServerFunctions::PostClientStats:
			Handler_PostClientStats(client, message);
			break;
		case ServerFunctions::RequestForm:
			Handler_RequestForm(0, false, client, message);
			break;




		case ClientFunctions::RequestClientInfo:
			break;
		case ClientFunctions::RequestClientStats:
			break;
		case ClientFunctions::ExecuteFunction:
			break;
		case ClientFunctions::RunProgram:
			break;
		}
	}
	void Communication::Unregistered(FormID client)
	{
		Spinlock guard(_eraseHandleQueueLock);
		_eraseHandleQueue.push_back(new HandleEraseTimer{ client, _handlePersistTimeOnDisconnect });
	}
	void Communication::Registered(FormID client)
	{
		// restore old handles
		{
			Spinlock guard(_eraseHandleQueueLock);
			for (auto itr = _eraseHandleQueue.begin(); itr != _eraseHandleQueue.end();) {
				if (*itr && (*itr)->clientID == client) {
					delete *itr;
					itr = _eraseHandleQueue.erase(itr);
				} else
					++itr;
			}
		}
		// create clientCommInfo
		{
			Spinlock guard2(_clientCommMapLock);
			if (auto itr = _clientCommMap.find(client); itr != _clientCommMap.end())
			{

			} else
				_clientCommMap.insert_or_assign(client, new ClientCommInfo(client));
		}
	}
	void Communication::Update(std::chrono::nanoseconds timePassed)
	{
		// update handle erasure: clients that have been gone for too long lose their handles
		std::vector<FormID> expired;
		{
			Spinlock guard(_eraseHandleQueueLock);
			for (auto itr = _eraseHandleQueue.begin(); itr != _eraseHandleQueue.end();) {
				if (!*itr) {
					itr = _eraseHandleQueue.erase(itr);
					continue;
				}
				(*itr)->timeLeft -= timePassed;
				if ((*itr)->timeLeft < 0ns) {
					expired.push_back((*itr)->clientID);
					delete *itr;
					itr = _eraseHandleQueue.erase(itr);
				} else
					++itr;
			}
		}
		for (FormID clientID : expired) {
			_registry.EraseAllHandles(clientID);
			// erase communication info -> reset communication and messaging
			Spinlock guard2(_clientCommMapLock);
			if (auto itr2 = _clientCommMap.find(clientID); itr2 != _clientCommMap.end()) {
				delete itr2->second;
				_clientCommMap.erase(itr2);
			}
		}
	}
	bool Communication::RequestClientInfo(FormID client)
	{
		Functions::Client::ClientInfoRequest* message = static_cast<Functions::Client::ClientInfoRequest*>(Functions::Client::ClientInfoRequest::Create());
		bool error = false;
		Correspondence* corr = new Correspondence();
		message->correspondenceID = CreateCorrespondence(client, corr, error);
		if (!error)
		{
			SendMessage(client, message);
			return true;
		} else {
			delete corr;
			return false;
		}
	}
	bool Communication::RequestClientStats(FormID client)
	{
		Functions::Client::ClientStatsRequest* message = static_cast<Functions::Client::ClientStatsRequest*>(Functions::Client::ClientStatsRequest::Create());
		bool error = false;
		Correspondence* corr = new Correspondence();
		message->correspondenceID = CreateCorrespondence(client, corr, error);
		if (!error)
		{
			SendMessage(client, message);
			return true;
		} else {
			delete corr;
			return false;
		}
	}
	Communication::ICorrespondence* Communication::EnsureCorrespondence(FormID clientID, uint64_t correspondenceID)
	{
		ICorrespondence* corr = nullptr;
		{
			Spinlock guard(_clientCommMapLock);
			if (auto itr = _clientCommMap.find(clientID); itr != _clientCommMap.end()) {
				corr = itr->second->GetCorrespondence(correspondenceID);
			}
		}

		if (corr == nullptr) {
			// TODO: flag as potentially malicious
			logcritical("Correspondence for client {} and id {} does not exist", Utility::GetHex(clientID), Utility::GetHex(correspondenceID));
		}
		return corr;
	}
	uint64_t Communication::CreateCorrespondence(FormID clientID, ICorrespondence* corr, bool& error)
	{
		error = false;
		Spinlock guard(_clientCommMapLock);
		if (auto itr = _clientCommMap.find(clientID); itr != _clientCommMap.end()) {
			return itr->second->GetCorrespondenceID(corr);
		}
		error = true;
		return 0;
	}
	void Communication::DeleteCorrespondence(FormID clientID, uint64_t correspondenceID)
	{
		Spinlock guard(_clientCommMapLock);
		if (auto itr = _clientCommMap.find(clientID); itr != _clientCommMap.end()) {
			itr->second->DeleteCorrespondence(correspondenceID);
		}
	}
	void Communication::RunCorrespondence(ICorrespondence* correspondence)
	{
		if (!correspondence)
			return;
		switch (correspondence->GetType())
		{
			case CorrespondenceType::None:
				// Do nothing
				break;
			case CorrespondenceType::Callback:
				{
					CorrespondenceCallback* callback = dynamic_cast<CorrespondenceCallback*>(correspondence);
					if (callback && callback->_func) {
						callback->_func(correspondence);
					}
				}
				break;
		}
	}
	void Communication::SendMessage(FormID clientID, IMessage* message)
	{
		Buffer::ArrayBuffer buffer(message->GetDataSize());
		message->WriteData(buffer);
		auto [buf, size] = buffer.GetBuffer();
		MessageHandler::GetSingleton()->SendMessage(clientID, buf, size);
	}
	void Communication::StoreClientInfo(FormID clientID, Utility::SystemLimits& limits)
	{
		// TODO: save client info
		std::cout << "Received info for " << Utility::GetHex(clientID) << "with:\n"
				  << "os: " << limits.osname << "\n"
				  << "name: " << limits.systemName << "\n"
				  << "Physical Memory (Used/Avail): " << limits.totalPhysicalMemory << "\n"
				  << "Virtual Memory (Used/Avail): " << limits.totalVirtualMemory << "\n"
				  << "CPU Cores: " << limits.logicalCores << "\n"
				  << "Page Size: " << limits.pageSize << "\n"
				  << "GPU Info Avail: " << limits.gpuAvailable << "\n"
				  << "GPU Name: " << (limits.gpuAvailable ? limits.gpuName : "Unknown") << "\n"
				  << "GPU Memory: " << limits.totalGpuMemory << "\n"
				  << "\n";
	}
	void Communication::StoreClientStats(FormID clientID, Utility::SystemUsage& usage)
	{
		// TODO: save client stats
		std::cout << "Received status for " << Utility::GetHex(clientID)
				  << " with Physical Memory: " << usage.usedPhysicalMemory << "/" << usage.availablePhysicalMemory
				  << ", Virtual Memory: " << usage.usedVirtualMemory << "/" << usage.availableVirtualMemory
				  << ", cpuLoad: " << usage.cpuLoad
				  << "%, gpuLoad: " << usage.gpuLoad
				  << "%, gpuMemoryLoad: " << usage.gpuMemoryLoad << "%"
				  << "\n";
	}
	void Communication::Handler_PostClientInfo(FormID clientID, IMessage* message)
	{
		if (auto mes = dynamic_cast<Server::ClientInfoPost*>(message)) {
			StoreClientInfo(clientID, mes->limits);
		} else {
			logwarn("Received PostClientInfo message of wrong underlying message type");
		}
	}
	void Communication::Handler_PostClientStats(FormID clientID, IMessage* message)
	{
		if (auto mes = dynamic_cast<Server::ClientStatsPost*>(message)) {
			if (mes->couldRetrieveValues)
				StoreClientStats(clientID, mes->usage);
			else
				logwarn("Cannot store client stats, as client reports unable to retrieve");
		} else {
			logwarn("Received PostClientStats message of wrong underlying message type");
		}
	}
	void Communication::Handler_RequestClientInfo(FormID clientID, IMessage* message)
	{
		if (auto mes = dynamic_cast<Functions::Client::ClientInfoResponse*>(message)) {
			if (auto corr = EnsureCorrespondence(clientID, message->correspondenceID)) {
				StoreClientInfo(clientID, mes->limits);
				RunCorrespondence(corr);
				DeleteCorrespondence(clientID, message->correspondenceID);
			} else {
				logwarn("Received unsolicited ClientInfoResponse from the client");
			}
		}
		else {
			logwarn("Received RequestClientInfo message of wrong underlying message type");
		}
	}
	void Communication::Handler_RequestClientStats(FormID clientID, IMessage* message)
	{
		if (auto mes = dynamic_cast<Functions::Client::ClientStatsResponse*>(message)) {
			if (auto corr = EnsureCorrespondence(clientID, message->correspondenceID)) {
				if (mes->couldRetrieveValues) {
					StoreClientStats(clientID, mes->usage);
					RunCorrespondence(corr);
					DeleteCorrespondence(clientID, message->correspondenceID);
				} else {
					logwarn("Cannot store client stats, as client reports unable to retrieve");
				}
			} else {
				logwarn("Received unsolicited ClientStatsResponse from the client");
			}
		} else {
			logwarn("Received RequestClientStats message of wrong underlying message type");
		}
	}
}

// ======================================================================================
//  UI clients: login and user management
// ======================================================================================
#include "UserManager.h"

namespace ServerN
{
	namespace
	{
		template <class Response>
		void Fill(Response& response, const UserManager::Result& r, uint64_t correspondenceID)
		{
			response.correspondenceID = correspondenceID;
			response.result = r.result;
			response.permissions = r.permissions;
			response.message = r.message.empty() ? std::string(toString(r.result)) : r.message;
		}

		// Passwords must not linger in freed memory.
		void Wipe(std::string& s)
		{
			OPENSSL_cleanse(s.data(), s.size());
			s.clear();
		}
	}

	void Communication::SendToConnection(uint64_t connectionID, IMessage& message)
	{
		Buffer::ArrayBuffer buffer(message.GetDataSize());
		if (!message.WriteData(buffer))
			return;
		auto [buf, size] = buffer.GetBuffer();
		MessageHandler::GetSingleton()->SendToConnection(connectionID, buf, size);
	}

	bool Communication::IsUserFunction(uint64_t function)
	{
		return function == ServerFunctions::Login || function == ServerFunctions::CreateUser || function == ServerFunctions::GrantPermissions ||
		       function == ServerFunctions::DeleteUser || function == ServerFunctions::ListUsers || function == ServerFunctions::ServerOverview ||
		       function == ServerFunctions::Logout || IsUnitFunction(function) || IsManagementFunction(function);
	}

	void Communication::RejectUserRequest(uint64_t connectionID, IMessage* message)
	{
		if (message->messageType != MessageType::Request)
			return;
		const std::string text = "this device is enrolled as an agent, not as a UI client; enroll it with: PoolServer --new-token <name> client";
		logwarn("connection {} (enrolled as agent) sent a user management request: {}", Utility::GetHex(connectionID), text);
		UserManager::Result r;
		r.result = CommonLib::Network::UserResult::NotAllowed;
		r.message = text;
		if (IsUnitFunction(message->FunctionType())) {
			RejectUnitRequest(connectionID, message, text);
			return;
		}
		if (IsManagementFunction(message->FunctionType())) {
			ReplyManagement(connectionID, message, r.result, text);
			return;
		}
		switch (message->FunctionType()) {
		case ServerFunctions::Login:
			{
				if (auto mes = dynamic_cast<Functions::Client::LoginRequest*>(message)) {
					Wipe(mes->password);
					Functions::Server::LoginResponse response;
					Fill(response, r, mes->correspondenceID);
					SendToConnection(connectionID, response);
				}
			}
			break;
		case ServerFunctions::CreateUser:
			{
				if (auto mes = dynamic_cast<Functions::Client::CreateUserRequest*>(message)) {
					Wipe(mes->password);
					Functions::Server::CreateUserResponse response;
					Fill(response, r, mes->correspondenceID);
					SendToConnection(connectionID, response);
				}
			}
			break;
		case ServerFunctions::GrantPermissions:
			{
				if (auto mes = dynamic_cast<Functions::Client::GrantPermissionsRequest*>(message)) {
					Functions::Server::GrantPermissionsResponse response;
					Fill(response, r, mes->correspondenceID);
					SendToConnection(connectionID, response);
				}
			}
			break;
		case ServerFunctions::DeleteUser:
			{
				if (auto mes = dynamic_cast<Functions::Client::DeleteUserRequest*>(message)) {
					Functions::Server::DeleteUserResponse response;
					Fill(response, r, mes->correspondenceID);
					SendToConnection(connectionID, response);
				}
			}
			break;
		case ServerFunctions::Logout:
			{
				Functions::Server::LogoutResponse response;
				Fill(response, r, message->correspondenceID);
				SendToConnection(connectionID, response);
			}
			break;
		case ServerFunctions::ListUsers:
			{
				Functions::Server::ListUsersResponse response;
				response.correspondenceID = message->correspondenceID;
				response.result = r.result;
				response.message = r.message;
				SendToConnection(connectionID, response);
			}
			break;
		case ServerFunctions::ServerOverview:
			{
				Functions::Server::OverviewResponse response;
				response.correspondenceID = message->correspondenceID;
				response.result = r.result;
				response.message = r.message;
				SendToConnection(connectionID, response);
			}
			break;
		}
	}

	void Communication::HandleUserMessage(uint64_t connectionID, IMessage* message)
	{
		if (message->messageType != MessageType::Request) {
			logwarn("UI client sent a non-request message (function {})", message->FunctionType());
			return;
		}
		switch (message->FunctionType()) {
		case ServerFunctions::Login:
			Handler_Login(connectionID, message);
			break;
		case ServerFunctions::CreateUser:
			Handler_CreateUser(connectionID, message);
			break;
		case ServerFunctions::GrantPermissions:
			Handler_GrantPermissions(connectionID, message);
			break;
		case ServerFunctions::DeleteUser:
			Handler_DeleteUser(connectionID, message);
			break;
		case ServerFunctions::ListUsers:
			Handler_ListUsers(connectionID, message);
			break;
		case ServerFunctions::ServerOverview:
			Handler_Overview(connectionID, message);
			break;
		case ServerFunctions::Logout:
			Handler_Logout(connectionID, message);
			break;
		case ServerFunctions::ListUnits:
			Handler_ListUnits(connectionID, message);
			break;
		case ServerFunctions::CreatePool:
			Handler_CreatePool(connectionID, message);
			break;
		case ServerFunctions::RenamePool:
			Handler_RenamePool(connectionID, message);
			break;
		case ServerFunctions::DeletePool:
			Handler_DeletePool(connectionID, message);
			break;
		case ServerFunctions::MoveUnit:
			Handler_MoveUnit(connectionID, message);
			break;
		case ServerFunctions::RequestForm:
			Handler_RequestForm(connectionID, true, 0, message);
			break;
		case ServerFunctions::ShutdownServer:
		case ServerFunctions::RestartServer:
		case ServerFunctions::UpdateServer:
		case ServerFunctions::SaveServer:
		case ServerFunctions::BackupServer:
			Handler_ServerManagement(connectionID, message);
			break;
		default:
			// UI clients are not machines: they may not post agent data or request anything else.
			logwarn("UI client sent unsupported function {}", message->FunctionType());
			break;
		}
	}

	void Communication::Handler_Login(uint64_t connectionID, IMessage* message)
	{
		auto mes = dynamic_cast<Functions::Client::LoginRequest*>(message);
		if (!mes)
			return;
		const bool isLocal = MessageHandler::GetSingleton()->IsLocalConnection(connectionID);
		auto result = UserManager::GetSingleton()->Login(connectionID, isLocal, mes->username, mes->password);
		Wipe(mes->password);

		Functions::Server::LoginResponse response;
		Fill(response, result, mes->correspondenceID);
		SendToConnection(connectionID, response);
	}

	void Communication::Handler_CreateUser(uint64_t connectionID, IMessage* message)
	{
		auto mes = dynamic_cast<Functions::Client::CreateUserRequest*>(message);
		if (!mes)
			return;
		auto result = UserManager::GetSingleton()->CreateUser(connectionID, mes->username, mes->fullname, mes->password, mes->permissions);
		Wipe(mes->password);

		Functions::Server::CreateUserResponse response;
		Fill(response, result, mes->correspondenceID);
		SendToConnection(connectionID, response);
	}

	void Communication::Handler_GrantPermissions(uint64_t connectionID, IMessage* message)
	{
		auto mes = dynamic_cast<Functions::Client::GrantPermissionsRequest*>(message);
		if (!mes)
			return;
		auto result = UserManager::GetSingleton()->GrantPermissions(connectionID, mes->username, mes->permissions);

		Functions::Server::GrantPermissionsResponse response;
		Fill(response, result, mes->correspondenceID);
		SendToConnection(connectionID, response);
	}

	void Communication::Handler_DeleteUser(uint64_t connectionID, IMessage* message)
	{
		auto mes = dynamic_cast<Functions::Client::DeleteUserRequest*>(message);
		if (!mes)
			return;
		auto result = UserManager::GetSingleton()->DeleteUser(connectionID, mes->username);

		Functions::Server::DeleteUserResponse response;
		Fill(response, result, mes->correspondenceID);
		SendToConnection(connectionID, response);
	}

	void Communication::Handler_Logout(uint64_t connectionID, IMessage* message)
	{
		auto result = UserManager::GetSingleton()->Logout(connectionID);
		Functions::Server::LogoutResponse response;
		Fill(response, result, message->correspondenceID);
		SendToConnection(connectionID, response);
	}

	void Communication::Handler_ListUsers(uint64_t connectionID, IMessage* message)
	{
		Functions::Server::ListUsersResponse response;
		response.correspondenceID = message->correspondenceID;
		auto result = UserManager::GetSingleton()->ListUsers(connectionID, response.users);
		response.result = result.result;
		response.message = result.message.empty() ? std::string(toString(result.result)) : result.message;
		if (result.result != UserResult::Ok)
			response.users.clear();
		SendToConnection(connectionID, response);
	}

	namespace
	{
		// set when the process starts: the server's uptime
		const auto g_started = std::chrono::steady_clock::now();
	}

	void Communication::Handler_Overview(uint64_t connectionID, IMessage* message)
	{
		Functions::Server::OverviewResponse response;
		response.correspondenceID = message->correspondenceID;
		auto who = UserManager::GetSingleton()->Authorize(connectionID);
		response.result = who.result;
		response.message = who.result == UserResult::Ok ? std::string() : std::string(toString(who.result));
		if (who.result == UserResult::Ok) {
			const bool devices = (who.permissions & (CommonLib::UserPermissions::Root | CommonLib::UserPermissions::ViewDevices)) != 0;
			response.uptimeSeconds = (uint64_t)std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - g_started).count();
			response.usersTotal = UserManager::GetSingleton()->UserCount();
			MessageHandler::GetSingleton()->FillOverview(response, devices);
			Utility::SystemUsage usage;
			if (Utility::GetSystemUsage(usage)) {
				response.usedPhysicalMemory = usage.usedPhysicalMemory;
				response.availablePhysicalMemory = usage.availablePhysicalMemory;
				response.cpuLoad = usage.cpuLoad;
			}
		}
		SendToConnection(connectionID, response);
	}
}

#pragma pop_macro("SendMessage")
