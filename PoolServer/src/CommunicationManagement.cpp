// Server management requests of the UI clients: shutdown, restart, update, save now, backup now.
// They are handled on the session thread (like Login), not on the TaskController: they decide the fate of the process.
// The work itself is carried out by the Supervisor loop in main; the handlers only check the rights and record the request in ServerControl.

#include "Communication.h"
#include "MessageHandler.h"
#include "ServerControl.h"
#include "UserManager.h"
#include "CommonLib/Permissions.h"
#include "CommonLib/Network/ServerManagementMessages.h"

#pragma push_macro("SendMessage")
#undef SendMessage

using ServerFunctions = CommonLib::Network::ServerFunctions;
using Perm = CommonLib::UserPermissions;

using namespace CommonLib::Network;
using namespace CommonLib::Network::Functions;

namespace ServerN
{
	namespace
	{
		template <uint64_t Function>
		Server::UserResponse<Function> Answer(uint64_t correspondenceID, UserResult result, const std::string& text)
		{
			Server::UserResponse<Function> response;
			response.correspondenceID = correspondenceID;
			response.result = result;
			response.message = text;
			return response;
		}
	}

	bool Communication::IsManagementFunction(uint64_t function)
	{
		return function == ServerFunctions::ShutdownServer || function == ServerFunctions::RestartServer || function == ServerFunctions::UpdateServer ||
		       function == ServerFunctions::SaveServer || function == ServerFunctions::BackupServer;
	}

	void Communication::ReplyManagement(uint64_t connectionID, IMessage* message, UserResult result, const std::string& text)
	{
		const uint64_t id = message->correspondenceID;
		switch (message->FunctionType()) {
		case ServerFunctions::ShutdownServer:
			{
				auto r = Answer<ServerFunctions::ShutdownServer>(id, result, text);
				SendToConnection(connectionID, r);
			}
			break;
		case ServerFunctions::RestartServer:
			{
				auto r = Answer<ServerFunctions::RestartServer>(id, result, text);
				SendToConnection(connectionID, r);
			}
			break;
		case ServerFunctions::UpdateServer:
			{
				auto r = Answer<ServerFunctions::UpdateServer>(id, result, text);
				SendToConnection(connectionID, r);
			}
			break;
		case ServerFunctions::SaveServer:
			{
				auto r = Answer<ServerFunctions::SaveServer>(id, result, text);
				SendToConnection(connectionID, r);
			}
			break;
		case ServerFunctions::BackupServer:
			{
				auto r = Answer<ServerFunctions::BackupServer>(id, result, text);
				SendToConnection(connectionID, r);
			}
			break;
		default:
			break;
		}
	}

	void Communication::Handler_ServerManagement(uint64_t connectionID, IMessage* message)
	{
		const uint64_t function = message->FunctionType();
		uint64_t needed = 0;
		const char* what = "";
		switch (function) {
		case ServerFunctions::ShutdownServer:
			needed = Perm::ShutdownServer;
			what = "shut the server down";
			break;
		case ServerFunctions::RestartServer:
			needed = Perm::RestartServer;
			what = "restart the server";
			break;
		case ServerFunctions::UpdateServer:
			needed = Perm::UpdateServer;
			what = "update the server";
			break;
		case ServerFunctions::SaveServer:
			needed = Perm::SaveServer;
			what = "save the server's data";
			break;
		case ServerFunctions::BackupServer:
			needed = Perm::BackupServer;
			what = "create a backup";
			break;
		default:
			return;
		}

		auto who = UserManager::GetSingleton()->Authorize(connectionID);
		if (who.result != UserResult::Ok) {
			ReplyManagement(connectionID, message, who.result, "");
			return;
		}
		if (!(who.permissions & (needed | Perm::Root))) {
			logwarn("A user without the permission tried to {} (connection {})", what, Utility::GetHex(connectionID));
			ReplyManagement(connectionID, message, UserResult::NotAllowed, std::string("you may not ") + what);
			return;
		}

		auto* control = ServerControl::GetSingleton();
		switch (function) {
		case ServerFunctions::ShutdownServer:
			loginfo("Shutdown requested by connection {}", Utility::GetHex(connectionID));
			ReplyManagement(connectionID, message, UserResult::Ok, "the server is shutting down");
			control->RequestExit(ServerControl::Exit::Shutdown);
			break;
		case ServerFunctions::RestartServer:
			loginfo("Restart requested by connection {}", Utility::GetHex(connectionID));
			ReplyManagement(connectionID, message, UserResult::Ok, "the server is restarting");
			control->RequestExit(ServerControl::Exit::Restart);
			break;
		case ServerFunctions::UpdateServer:
			{
				// the archive is a file on the server's disk and the update replaces program files: only from the machine itself
				if (!MessageHandler::GetSingleton()->IsLocalConnection(connectionID)) {
					logwarn("An update was requested over a remote connection {}, refused", Utility::GetHex(connectionID));
					ReplyManagement(connectionID, message, UserResult::NotAllowed, "the server can only be updated from a connection on the machine it runs on");
					return;
				}
				auto* mes = dynamic_cast<Functions::Client::UpdateServerRequest*>(message);
				if (!mes)
					return;
				std::string error;
				loginfo("Update from {} requested by connection {}", mes->argument, Utility::GetHex(connectionID));
				if (!control->StageUpdate(mes->argument, error)) {
					logwarn("The update from {} was refused: {}", mes->argument, error);
					ReplyManagement(connectionID, message, UserResult::InvalidArgument, error);
					return;
				}
				ReplyManagement(connectionID, message, UserResult::Ok, "the update is ready, the server restarts to install it");
				control->RequestExit(ServerControl::Exit::Update);
			}
			break;
		case ServerFunctions::SaveServer:
			ReplyManagement(connectionID, message, UserResult::Ok, "saving now");
			control->RequestSave();
			break;
		case ServerFunctions::BackupServer:
			ReplyManagement(connectionID, message, UserResult::Ok, "creating a backup now");
			control->RequestBackup();
			break;
		}
	}
}

#pragma pop_macro("SendMessage")
