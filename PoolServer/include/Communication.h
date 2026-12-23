#pragma once

#pragma push_macro("SendMessage")
#undef SendMessage

#include "CommonLib/Network/Communication.h"
#include "CommonLib/Network/UserMessages.h"

#include "ObjectRegistry.h"

using IMessage = CommonLib::Network::Functions::IMessage;

namespace ServerN
{
	class ObjectRegistry;
	 
	class Communication : public Network::ICommunication
	{
		struct HandleEraseTimer
		{
			FormID clientID = 0;
			std::chrono::nanoseconds timeLeft = 0ns;
		};

	private:
		ObjectRegistry _registry;

		std::chrono::nanoseconds _handlePersistTimeOnDisconnect = 60s;

		std::deque<HandleEraseTimer*> _eraseHandleQueue;
		std::atomic_flag _eraseHandleQueueLock = ATOMIC_FLAG_INIT;

		boost::unordered_flat_map<FormID /*clientID*/, ClientCommInfo*> _clientCommMap;
		std::atomic_flag _clientCommMapLock = ATOMIC_FLAG_INIT;

		ICorrespondence* EnsureCorrespondence(FormID clientID, uint64_t correspondenceID);
		uint64_t CreateCorrespondence(FormID clientID, ICorrespondence* corr, bool& error);
		void DeleteCorrespondence(FormID clientID, uint64_t correspondenceID);
		void RunCorrespondence(ICorrespondence* correspondence);

		void SendMessage(FormID clientID, IMessage* message);

	private:
		// ------------ private Handlers ------------
		void StoreClientInfo(FormID clientID, Utility::SystemLimits& limits);
		void StoreClientStats(FormID clientID, Utility::SystemUsage& usage);

	private:
		// ----------------------------- Message Handlers -----------------------------
		// ------------ Server side only ------------
		void Handler_PostClientInfo(FormID clientID, IMessage* message);
		void Handler_PostClientStats(FormID clientID, IMessage* message);

		// ------------ Client communication ------------
		void Handler_RequestClientInfo(FormID clientID, IMessage* message);
		void Handler_RequestClientStats(FormID clientID, IMessage* message);
		void Handler_ExecuteFunction(FormID clientID, IMessage* message);
		void Handler_RunProgram(FormID clientID, IMessage* message);

	private:
		// ------------ UI client (user) requests ------------
		void SendToConnection(uint64_t connectionID, IMessage& message);
		void Handler_Login(uint64_t connectionID, IMessage* message);
		void Handler_CreateUser(uint64_t connectionID, IMessage* message);
		void Handler_GrantPermissions(uint64_t connectionID, IMessage* message);
		void Handler_DeleteUser(uint64_t connectionID, IMessage* message);
		void Handler_ListUsers(uint64_t connectionID, IMessage* message);
		void Handler_Overview(uint64_t connectionID, IMessage* message);
		void Handler_Logout(uint64_t connectionID, IMessage* message);
		// pools and computers (CommunicationUnits.cpp)
		void Handler_ListUnits(uint64_t connectionID, IMessage* message);
		void Handler_CreatePool(uint64_t connectionID, IMessage* message);
		void Handler_RenamePool(uint64_t connectionID, IMessage* message);
		void Handler_DeletePool(uint64_t connectionID, IMessage* message);
		void Handler_MoveUnit(uint64_t connectionID, IMessage* message);
		static bool IsUnitFunction(uint64_t function);
		// server management (CommunicationManagement.cpp)
		void Handler_ServerManagement(uint64_t connectionID, IMessage* message);
		// forms (CommunicationForms.cpp): [isUser] a UI client on [connectionID], otherwise the agent of Computer [computerID]
		void Handler_RequestForm(uint64_t connectionID, bool isUser, FormID computerID, IMessage* message);
		void ReplyManagement(uint64_t connectionID, IMessage* message, CommonLib::Network::UserResult result, const std::string& text);
		void RejectUnitRequest(uint64_t connectionID, IMessage* message, const std::string& text);

	public:
		static Communication* GetSingleton();

		/// <summary>
		/// The data store the object registry works on
		/// </summary>
		void SetData(std::shared_ptr<IData> data) { _registry.SetData(std::move(data)); }

		/// <summary>
		/// Handles a message from a UI client. Only user management requests are accepted from them.
		/// </summary>
		void HandleUserMessage(uint64_t connectionID, CommonLib::Network::Functions::IMessage* message);
		// true if [function] is one of the user management requests (those belong to UI clients only)
		static bool IsUserFunction(uint64_t function);
		// true if [function] is a server management command (shutdown, restart, update, save, backup)
		static bool IsManagementFunction(uint64_t function);
		// Answer a user management request that arrived from a connection enrolled as an agent, so the sender is not left waiting.
		void RejectUserRequest(uint64_t connectionID, CommonLib::Network::Functions::IMessage* message);

		void HandleMessage(FormID client, CommonLib::Network::Functions::IMessage* message);

		/// <summary>
		/// removes all handles held by the given client
		/// </summary>
		/// <param name="client"></param>
		void Unregistered(FormID client);
		void Registered(FormID client);
		/// <summary>
		/// A UI client went away: its form handles are released at once
		/// </summary>
		void ReleaseConnection(uint64_t connectionID);

		void Update(std::chrono::nanoseconds timePassed);

		bool RequestClientInfo(FormID client);

		bool RequestClientStats(FormID client);
	};
}

#pragma pop_macro("SendMessage")
