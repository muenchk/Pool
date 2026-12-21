#include "CommonLib/Network/UnitMessages.h"

namespace CommonLib
{
	namespace Network
	{
		namespace Functions
		{
			namespace Client
			{
				size_t ListUnitsRequest::GetDataSize()
				{
					return IMessage::GetDataSize() + 2;
				}
				bool ListUnitsRequest::ReadData(Buffer::ArrayBuffer& buffer)
				{
					IMessage::ReadData(buffer);
					return buffer.Read<uint16_t>() == 0x1;
				}
				bool ListUnitsRequest::WriteData(Buffer::ArrayBuffer& buffer)
				{
					SAVE_WRITE_EXPR(IMessage::WriteData(buffer));
					SAVE_WRITE(buffer, uint16_t, version);
					return true;
				}

				size_t CreatePoolRequest::GetDataSize()
				{
					return IMessage::GetDataSize() + 2 + 8 + Buffer::_sizeof(name);
				}
				bool CreatePoolRequest::ReadData(Buffer::ArrayBuffer& buffer)
				{
					IMessage::ReadData(buffer);
					switch (buffer.Read<uint16_t>()) {
					case 0x1:
						parent = buffer.Read<FormID>();
						name = buffer.Read<std::string>();
						return true;
					default:
						return false;
					}
				}
				bool CreatePoolRequest::WriteData(Buffer::ArrayBuffer& buffer)
				{
					SAVE_WRITE_EXPR(IMessage::WriteData(buffer));
					SAVE_WRITE(buffer, uint16_t, version);
					SAVE_WRITE(buffer, FormID, parent);
					SAVE_WRITE(buffer, std::string, name);
					return true;
				}

				size_t RenamePoolRequest::GetDataSize()
				{
					return IMessage::GetDataSize() + 2 + 8 + Buffer::_sizeof(name);
				}
				bool RenamePoolRequest::ReadData(Buffer::ArrayBuffer& buffer)
				{
					IMessage::ReadData(buffer);
					switch (buffer.Read<uint16_t>()) {
					case 0x1:
						pool = buffer.Read<FormID>();
						name = buffer.Read<std::string>();
						return true;
					default:
						return false;
					}
				}
				bool RenamePoolRequest::WriteData(Buffer::ArrayBuffer& buffer)
				{
					SAVE_WRITE_EXPR(IMessage::WriteData(buffer));
					SAVE_WRITE(buffer, uint16_t, version);
					SAVE_WRITE(buffer, FormID, pool);
					SAVE_WRITE(buffer, std::string, name);
					return true;
				}

				size_t DeletePoolRequest::GetDataSize()
				{
					return IMessage::GetDataSize() + 2 + 8;
				}
				bool DeletePoolRequest::ReadData(Buffer::ArrayBuffer& buffer)
				{
					IMessage::ReadData(buffer);
					switch (buffer.Read<uint16_t>()) {
					case 0x1:
						pool = buffer.Read<FormID>();
						return true;
					default:
						return false;
					}
				}
				bool DeletePoolRequest::WriteData(Buffer::ArrayBuffer& buffer)
				{
					SAVE_WRITE_EXPR(IMessage::WriteData(buffer));
					SAVE_WRITE(buffer, uint16_t, version);
					SAVE_WRITE(buffer, FormID, pool);
					return true;
				}

				size_t MoveUnitRequest::GetDataSize()
				{
					return IMessage::GetDataSize() + 2 + 8 + 8;
				}
				bool MoveUnitRequest::ReadData(Buffer::ArrayBuffer& buffer)
				{
					IMessage::ReadData(buffer);
					switch (buffer.Read<uint16_t>()) {
					case 0x1:
						unit = buffer.Read<FormID>();
						newParent = buffer.Read<FormID>();
						return true;
					default:
						return false;
					}
				}
				bool MoveUnitRequest::WriteData(Buffer::ArrayBuffer& buffer)
				{
					SAVE_WRITE_EXPR(IMessage::WriteData(buffer));
					SAVE_WRITE(buffer, uint16_t, version);
					SAVE_WRITE(buffer, FormID, unit);
					SAVE_WRITE(buffer, FormID, newParent);
					return true;
				}
			}

			namespace Server
			{
				namespace
				{
					// the list comes from the network: never trust a count
					constexpr uint32_t kMaxUnits = 200000;
				}

				size_t ListUnitsResponse::GetDataSize()
				{
					size_t size = IMessage::GetDataSize() + 2 + 2 + Buffer::_sizeof(message) + 4;
					for (auto& u : units)
						size += 8 + 1 + Buffer::_sizeof(u.name) + 8 + Buffer::_sizeof(u.os) + Buffer::_sizeof(u.address) + 1;
					return size;
				}
				bool ListUnitsResponse::ReadData(Buffer::ArrayBuffer& buffer)
				{
					IMessage::ReadData(buffer);
					switch (buffer.Read<uint16_t>()) {
					case 0x1:
						{
							result = static_cast<UserResult>(buffer.Read<uint16_t>());
							message = buffer.Read<std::string>();
							const uint32_t count = buffer.Read<uint32_t>();
							if (count > kMaxUnits)
								return false;
							units.clear();
							for (uint32_t i = 0; i < count; i++) {
								UnitInfo u;
								u.id = buffer.Read<FormID>();
								u.isPool = buffer.Read<uint8_t>() != 0;
								u.name = buffer.Read<std::string>();
								u.parent = buffer.Read<FormID>();
								u.os = buffer.Read<std::string>();
								u.address = buffer.Read<std::string>();
								u.online = buffer.Read<uint8_t>() != 0;
								units.push_back(std::move(u));
							}
							return true;
						}
					default:
						return false;
					}
				}
				bool ListUnitsResponse::WriteData(Buffer::ArrayBuffer& buffer)
				{
					SAVE_WRITE_EXPR(IMessage::WriteData(buffer));
					SAVE_WRITE(buffer, uint16_t, version);
					SAVE_WRITE(buffer, uint16_t, static_cast<uint16_t>(result));
					SAVE_WRITE(buffer, std::string, message);
					SAVE_WRITE(buffer, uint32_t, static_cast<uint32_t>(units.size()));
					for (auto& u : units) {
						SAVE_WRITE(buffer, FormID, u.id);
						SAVE_WRITE(buffer, uint8_t, static_cast<uint8_t>(u.isPool ? 1 : 0));
						SAVE_WRITE(buffer, std::string, u.name);
						SAVE_WRITE(buffer, FormID, u.parent);
						SAVE_WRITE(buffer, std::string, u.os);
						SAVE_WRITE(buffer, std::string, u.address);
						SAVE_WRITE(buffer, uint8_t, static_cast<uint8_t>(u.online ? 1 : 0));
					}
					return true;
				}
			}
		}
	}
}
