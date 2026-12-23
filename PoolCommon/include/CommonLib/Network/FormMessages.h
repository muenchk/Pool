/*
* Messages for getting forms from the server. Clients and agents never hold forms on their own: they ask the server for a
* form by its id (the client side is DataClient). The server decides who may read which form (ObjectRegistry) and sends the
* form in its normal serialized form (what WriteData writes, type first).
*/

#pragma once

#include "CommonLib/Network/Communication.h"
#include "CommonLib/Serializable.h"

#include <string>

namespace CommonLib
{
	namespace Network
	{
		enum class FormResult : uint16_t
		{
			Ok = 0,
			/// <summary>
			/// The form does not exist or this client may not read it (deliberately not distinguished: a client must not be able
			/// to find out which forms exist by trying ids).
			/// </summary>
			NotAvailable = 1,
			/// <summary>
			/// The client tried forms it may not read too often. It is blocked and flagged for review by an administrator.
			/// </summary>
			Blocked = 2,
			NotLoggedIn = 3,
			ServerError = 4,
			/// <summary>
			/// The form existed and was deleted (recently). Only sent to a client that would have been allowed to read it, so it
			/// reveals nothing it could not know. The client drops its copy and does not ask again.
			/// </summary>
			Deleted = 5,
		};

		namespace Functions
		{
			namespace Client
			{
				/// <summary>
				/// Ask for the form with the given id
				/// </summary>
				class RequestFormRequest : public IMessage
				{
					static const uint16_t version = 0x1;
				public:
					FormID formid = 0;

					RequestFormRequest() { messageType = MessageType::Request; }
					uint64_t FunctionType() override { return ServerFunctions::RequestForm; }
					size_t GetDataSize() override { return IMessage::GetDataSize() + 2 + 8; }
					bool ReadData(Buffer::ArrayBuffer& buffer) override
					{
						IMessage::ReadData(buffer);
						switch (buffer.Read<uint16_t>()) {
						case 0x1:
							formid = buffer.Read<FormID>();
							return true;
						default:
							return false;
						}
					}
					bool WriteData(Buffer::ArrayBuffer& buffer) override
					{
						SAVE_WRITE_EXPR(IMessage::WriteData(buffer));
						SAVE_WRITE(buffer, uint16_t, version);
						SAVE_WRITE(buffer, FormID, formid);
						return true;
					}
					static IMessage* Create() { return new RequestFormRequest; }
				};
			}

			namespace Server
			{
				/// <summary>
				/// The answer: the serialized form in [data] if [result] is Ok
				/// </summary>
				class RequestFormResponse : public IMessage
				{
					static const uint16_t version = 0x1;
				public:
					FormResult result = FormResult::ServerError;
					FormID formid = 0;
					std::string data;  // raw bytes

					RequestFormResponse() { messageType = MessageType::Response; }
					uint64_t FunctionType() override { return ServerFunctions::RequestForm; }
					size_t GetDataSize() override { return IMessage::GetDataSize() + 2 + 2 + 8 + Buffer::_sizeof(data); }
					bool ReadData(Buffer::ArrayBuffer& buffer) override
					{
						IMessage::ReadData(buffer);
						switch (buffer.Read<uint16_t>()) {
						case 0x1:
							result = static_cast<FormResult>(buffer.Read<uint16_t>());
							formid = buffer.Read<FormID>();
							data = buffer.Read<std::string>();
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
						SAVE_WRITE(buffer, FormID, formid);
						SAVE_WRITE(buffer, std::string, data);
						return true;
					}
					static IMessage* Create() { return new RequestFormResponse; }
				};
			}
		}
	}
}
