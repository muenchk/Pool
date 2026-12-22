/*
* Messages used by the UI client to manage the server application itself: shut it down, restart it, update it from an
* archive, save now, create a backup now. Each needs its own permission (see UserPermissions) and is answered with a UserResponse
* (result + text). They are handled on the session thread of the server, not on the TaskController.
*/

#pragma once

#include "CommonLib/Network/Communication.h"
#include "CommonLib/Network/UserMessages.h"  // UserResult and UserResponse

#include <string>

namespace CommonLib
{
	namespace Network
	{
		namespace Functions
		{
			namespace Client
			{
				/// <summary>
				/// A command for the server application. [argument] is only used by UpdateServer: the path of the update archive on
				/// the machine the server runs on.
				/// </summary>
				template <uint64_t Function>
				class ServerCommandRequest : public IMessage
				{
					static const uint16_t version = 0x1;
				public:
					std::string argument;

					ServerCommandRequest() { messageType = MessageType::Request; }
					uint64_t FunctionType() override { return Function; }
					size_t GetDataSize() override { return IMessage::GetDataSize() + 2 + Buffer::_sizeof(argument); }
					bool ReadData(Buffer::ArrayBuffer& buffer) override
					{
						IMessage::ReadData(buffer);
						switch (buffer.Read<uint16_t>()) {
						case 0x1:
							argument = buffer.Read<std::string>();
							return true;
						default:
							return false;
						}
					}
					bool WriteData(Buffer::ArrayBuffer& buffer) override
					{
						SAVE_WRITE_EXPR(IMessage::WriteData(buffer));
						SAVE_WRITE(buffer, uint16_t, version);
						SAVE_WRITE(buffer, std::string, argument);
						return true;
					}
					static IMessage* Create() { return new ServerCommandRequest; }
				};

				using ShutdownServerRequest = ServerCommandRequest<ServerFunctions::ShutdownServer>;
				using RestartServerRequest = ServerCommandRequest<ServerFunctions::RestartServer>;
				using UpdateServerRequest = ServerCommandRequest<ServerFunctions::UpdateServer>;
				using SaveServerRequest = ServerCommandRequest<ServerFunctions::SaveServer>;
				using BackupServerRequest = ServerCommandRequest<ServerFunctions::BackupServer>;
			}

			namespace Server
			{
				using ShutdownServerResponse = UserResponse<ServerFunctions::ShutdownServer>;
				using RestartServerResponse = UserResponse<ServerFunctions::RestartServer>;
				using UpdateServerResponse = UserResponse<ServerFunctions::UpdateServer>;
				using SaveServerResponse = UserResponse<ServerFunctions::SaveServer>;
				using BackupServerResponse = UserResponse<ServerFunctions::BackupServer>;
			}
		}
	}
}
