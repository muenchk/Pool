#include "Communication.h"

using ServerFunctions = CommonLib::Network::ServerFunctions;
using ClientFunctions = CommonLib::Network::ClientFunctions;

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
			for (auto itr = _eraseHandleQueue.begin(); itr != _eraseHandleQueue.end(); itr++) {
				if (*itr) {
					if ((*itr)->clientID == client) {
						itr = _eraseHandleQueue.erase(itr);
						if (itr == _eraseHandleQueue.end())
							break;
					}
				}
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
		// update handle erasure
		{
			Spinlock guard(_eraseHandleQueueLock);
			for (auto itr = _eraseHandleQueue.begin(); itr != _eraseHandleQueue.end(); itr++) {
				if (*itr) {
					(*itr)->timeLeft -= timePassed;
					if ((*itr)->timeLeft < 0ns) {
						_registry.EraseAllHandles((*itr)->clientID);
						// erase communication info -> reset communication and messaging
						Spinlock guard2(_clientCommMapLock);
						if (auto itr2 = _clientCommMap.find((*itr)->clientID); itr2 != _clientCommMap.end()) {
							delete itr2->second;
							_clientCommMap.erase((*itr)->clientID);
						}

						itr = _eraseHandleQueue.erase(itr);
						if (itr == _eraseHandleQueue.end())
							break;
					}
				}
			}
		}
	}
	bool Communication::RequestClientInfo(FormID client)
	{
		IMessage* message = Client::ClientInfoRequest::Create();
		bool error = false;
		Correspondence* corr = new Correspondence();
		message->correspondenceID = CreateCorrespondence(client, corr, error);
		if (!error)
		{
			// make message ready to send

			// send message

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
	void Communication::Handler_PostClientInfo(FormID clientID, IMessage* message)
	{
		if (auto mes = dynamic_cast<Server::ClientInfoPost*>(message)) {
			// TODO: save client info
			std::cout << "Received info for " << Utility::GetHex(clientID) << "with:\n"
					  << "os: " << mes->limits.osname << "\n"
					  << "name: " << mes->limits.systemName << "\n"
					  << "Physical Memory (Used/Avail): " << mes->limits.totalPhysicalMemory << "\n"
					  << "Virtual Memory (Used/Avail): " << mes->limits.totalVirtualMemory << "\n"
					  << "CPU Cores: " << mes->limits.logicalCores << "\n"
					  << "Page Size: " << mes->limits.pageSize << "\n"
					  << "GPU Info Avail: " << mes->limits.gpuAvailable << "\n"
					  << "GPU Name: " << (mes->limits.gpuAvailable ? mes->limits.gpuName : "Unknown") << "\n"
					  << "GPU Memory: " << mes->limits.totalGpuMemory << "\n"
					  << "\n";
		} else {
			logwarn("Received PostClientInfo message of wrong underlying message type");
		}
	}
	void Communication::Handler_PostClientStats(FormID clientID, IMessage* message)
	{
		if (auto mes = dynamic_cast<Server::ClientStatsPost*>(message)) {
			// TODO: save client stats
			std::cout << "Received status for " << Utility::GetHex(clientID)
					  << " with Physical Memory: " << mes->usage.usedPhysicalMemory << "/" << mes->usage.availablePhysicalMemory
					  << ", Virtual Memory: " << mes->usage.usedVirtualMemory << "/" << mes->usage.availableVirtualMemory
					  << ", cpuLoad: " << mes->usage.cpuLoad
					  << "%, gpuLoad: " << mes->usage.gpuLoad
					  << "%, gpuMemoryLoad: " << mes->usage.gpuMemoryLoad << "%"
					  << "\n";
		} else {
			logwarn("Received PostClientStatus message of wrong underlying message type");
		}
	}
	void Communication::Handler_RequestClientInfo(FormID clientID, IMessage* message)
	{
		if (auto mes = dynamic_cast<Client::ClientInfoResponse*>(message)) {
			// TODO save client info
		}
		else {
			logwarn("Received PostClientStatus message of wrong underlying message type");
		}
	}
	void Communication::Handler_RequestClientStats(FormID clientID, IMessage* message)
	{
		if (auto mes = dynamic_cast<Client::ClientStatsResponse*>(message)) {
			// TODO save client info
		} else {
			logwarn("Received PostClientStatus message of wrong underlying message type");
		}
	}
}
