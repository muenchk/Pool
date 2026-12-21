/*
* Messages used by the UI client to look at and rearrange the organizational units: pools (groups) and the computers in them.
* Viewing needs the ViewDevices permission, changing needs ManageUnits. The server decides; see UnitManager there.
*/

#pragma once

#include "CommonLib/Network/Communication.h"
#include "CommonLib/Network/UserMessages.h"  // UserResult: the answer codes are shared with the session handling

#include <string>
#include <vector>

namespace CommonLib
{
	namespace Network
	{
		namespace Functions
		{
			namespace Client
			{
				/// <summary>
				/// Ask for every pool and every computer, with the pool each one is in.
				/// </summary>
				class ListUnitsRequest : public IMessage
				{
					static const uint16_t version = 0x1;
				public:
					ListUnitsRequest() { messageType = MessageType::Request; }
					uint64_t FunctionType() override { return ServerFunctions::ListUnits; }
					size_t GetDataSize() override;
					bool ReadData(Buffer::ArrayBuffer& buffer) override;
					bool WriteData(Buffer::ArrayBuffer& buffer) override;
					static IMessage* Create() { return new ListUnitsRequest; }
				};

				/// <summary>
				/// Create an empty pool inside [parent] (0: on the top level).
				/// </summary>
				class CreatePoolRequest : public IMessage
				{
					static const uint16_t version = 0x1;
				public:
					FormID parent = 0;
					std::string name;

					CreatePoolRequest() { messageType = MessageType::Request; }
					uint64_t FunctionType() override { return ServerFunctions::CreatePool; }
					size_t GetDataSize() override;
					bool ReadData(Buffer::ArrayBuffer& buffer) override;
					bool WriteData(Buffer::ArrayBuffer& buffer) override;
					static IMessage* Create() { return new CreatePoolRequest; }
				};

				class RenamePoolRequest : public IMessage
				{
					static const uint16_t version = 0x1;
				public:
					FormID pool = 0;
					std::string name;

					RenamePoolRequest() { messageType = MessageType::Request; }
					uint64_t FunctionType() override { return ServerFunctions::RenamePool; }
					size_t GetDataSize() override;
					bool ReadData(Buffer::ArrayBuffer& buffer) override;
					bool WriteData(Buffer::ArrayBuffer& buffer) override;
					static IMessage* Create() { return new RenamePoolRequest; }
				};

				/// <summary>
				/// Delete a pool. Only an empty pool can be deleted.
				/// </summary>
				class DeletePoolRequest : public IMessage
				{
					static const uint16_t version = 0x1;
				public:
					FormID pool = 0;

					DeletePoolRequest() { messageType = MessageType::Request; }
					uint64_t FunctionType() override { return ServerFunctions::DeletePool; }
					size_t GetDataSize() override;
					bool ReadData(Buffer::ArrayBuffer& buffer) override;
					bool WriteData(Buffer::ArrayBuffer& buffer) override;
					static IMessage* Create() { return new DeletePoolRequest; }
				};

				/// <summary>
				/// Move a computer or a pool into the pool [newParent], or out of its pool (newParent 0: not in any pool /
				/// top level pool). A unit is in at most one pool; a pool cannot be moved into itself or into one of its own pools.
				/// </summary>
				class MoveUnitRequest : public IMessage
				{
					static const uint16_t version = 0x1;
				public:
					FormID unit = 0;
					FormID newParent = 0;

					MoveUnitRequest() { messageType = MessageType::Request; }
					uint64_t FunctionType() override { return ServerFunctions::MoveUnit; }
					size_t GetDataSize() override;
					bool ReadData(Buffer::ArrayBuffer& buffer) override;
					bool WriteData(Buffer::ArrayBuffer& buffer) override;
					static IMessage* Create() { return new MoveUnitRequest; }
				};
			}

			namespace Server
			{
				/// <summary>
				/// Answer to the requests that change something: the result, a text for the user, and the unit it is about
				/// (the new pool for CreatePool).
				/// </summary>
				template <uint64_t Function>
				class UnitResponse : public IMessage
				{
					static const uint16_t version = 0x1;
				public:
					UserResult result = UserResult::ServerError;
					std::string message;
					FormID unit = 0;

					UnitResponse() { messageType = MessageType::Response; }
					uint64_t FunctionType() override { return Function; }
					size_t GetDataSize() override
					{
						return IMessage::GetDataSize() + 2 + 2 + Buffer::_sizeof(message) + 8;
					}
					bool ReadData(Buffer::ArrayBuffer& buffer) override
					{
						IMessage::ReadData(buffer);
						switch (buffer.Read<uint16_t>()) {
						case 0x1:
							result = static_cast<UserResult>(buffer.Read<uint16_t>());
							message = buffer.Read<std::string>();
							unit = buffer.Read<FormID>();
							return true;
						default:
							return false;
						}
					}
					bool WriteData(Buffer::ArrayBuffer& buffer) override
					{
						SAVE_WRITE_EXPR(IMessage::WriteData(buffer));
						SAVE_WRITE(buffer, uint16_t, version);
						SAVE_WRITE(buffer, uint16_t, static_cast<uint16_t>(result));
						SAVE_WRITE(buffer, std::string, message);
						SAVE_WRITE(buffer, FormID, unit);
						return true;
					}
					static IMessage* Create() { return new UnitResponse; }
				};

				using CreatePoolResponse = UnitResponse<ServerFunctions::CreatePool>;
				using RenamePoolResponse = UnitResponse<ServerFunctions::RenamePool>;
				using DeletePoolResponse = UnitResponse<ServerFunctions::DeletePool>;
				using MoveUnitResponse = UnitResponse<ServerFunctions::MoveUnit>;

				struct UnitInfo
				{
					FormID id = 0;
					/// <summary>
					/// a pool (group), otherwise a computer
					/// </summary>
					bool isPool = false;
					std::string name;
					/// <summary>
					/// the pool this unit is in, 0 if none
					/// </summary>
					FormID parent = 0;
					/// <summary>
					/// computers only
					/// </summary>
					std::string os;
					std::string address;
					bool online = false;
				};

				class ListUnitsResponse : public IMessage
				{
					static const uint16_t version = 0x1;
				public:
					UserResult result = UserResult::ServerError;
					std::string message;
					std::vector<UnitInfo> units;

					ListUnitsResponse() { messageType = MessageType::Response; }
					uint64_t FunctionType() override { return ServerFunctions::ListUnits; }
					size_t GetDataSize() override;
					bool ReadData(Buffer::ArrayBuffer& buffer) override;
					bool WriteData(Buffer::ArrayBuffer& buffer) override;
					static IMessage* Create() { return new ListUnitsResponse; }
				};
			}
		}
	}
}
