#include "CommonLib/Network/Communication.h"
#include "CommonLib/Data.h"
#include "CommonLib/Utility.h"

namespace CommonLib
{
	namespace Network
	{
		void RegisterCommonCommunicationFunctions(std::shared_ptr<IData> data)
		{
			//data->RegisterFunctionFactory(...);
		}


		namespace Functions
		{
			size_t IMessage::GetDataSize()
			{
				return 4    // version
				       + 8  // function type
				       + 1  // message type (request vs. post)
					;
			}
			bool IMessage::ReadData(Buffer::ArrayBuffer& buffer)
			{
				uint16_t vers = buffer.Read<uint16_t>();
				switch (vers)
				{
				case 0x1:
					return true;
				default:
					return false;
				}
			}
			bool IMessage::WriteData(Buffer::ArrayBuffer& buffer)
			{
				SAVE_WRITE(buffer, uint64_t, FunctionType());
				SAVE_WRITE(buffer, uint16_t, (uint16_t)messageType);
				SAVE_WRITE(buffer, uint16_t, version);

				return true;
			}
		}
		Functions::IMessage* FunctionRegistry::CreateMessage(Buffer::ArrayBuffer& buffer)
		{
			uint64_t functiontype = buffer.Read<uint64_t>();
			Functions::MessageType messagetype = (Functions::MessageType)buffer.Read<uint16_t>();

			switch (messagetype) {
			case Functions::MessageType::Post:
				if (auto itr = _posts.find(functiontype); itr != _posts.end())
				{
					auto func = itr->second();
					func->ReadData(buffer);
					return func;
				} else {
					logwarn("Trying to create IMessage for POST message and unknown function type: {}", Utility::GetHex(functiontype));
					return nullptr;
				}
				break;
			case Functions::MessageType::Request:
				if (auto itr = _requests.find(functiontype); itr != _requests.end()) {
					auto func = itr->second();
					func->ReadData(buffer);
					return func;
				} else {
					logwarn("Trying to create IMessage for REQUEST message and unknown function type: {}", Utility::GetHex(functiontype));
					return nullptr;
				}
				break;
			case Functions::MessageType::Response:
				if (auto itr = _responses.find(functiontype); itr != _responses.end()) {
					auto func = itr->second();
					func->ReadData(buffer);
					return func;
				} else {
					logwarn("Trying to create IMessage for RESPONSE message and unknown function type: {}", Utility::GetHex(functiontype));
					return nullptr;
				}
				break;
			}
		}
	}
}
