#include "CommonLib/Network/ServerMessages.h"

#include <bit>

namespace CommonLib
{
	namespace Network
	{
		namespace Functions
		{
			namespace Client
			{
				size_t OverviewRequest::GetDataSize()
				{
					return IMessage::GetDataSize() + 2;
				}
				bool OverviewRequest::ReadData(Buffer::ArrayBuffer& buffer)
				{
					IMessage::ReadData(buffer);
					return buffer.Read<uint16_t>() == 0x1;
				}
				bool OverviewRequest::WriteData(Buffer::ArrayBuffer& buffer)
				{
					SAVE_WRITE_EXPR(IMessage::WriteData(buffer));
					SAVE_WRITE(buffer, uint16_t, version);
					return true;
				}
			}

			namespace Server
			{
				namespace
				{
					// the lists come from the network: never trust a count
					constexpr uint32_t kMaxListEntries = 100000;
				}

				size_t OverviewResponse::GetDataSize()
				{
					size_t size = IMessage::GetDataSize() + 2 + 2 + Buffer::_sizeof(message) + 8 + 4 + 4 + 1 + 4 + 4 + 4 + 8 + 8 + 8;
					for (auto& a : agents)
						size += Buffer::_sizeof(a.name) + Buffer::_sizeof(a.address) + Buffer::_sizeof(a.trust) + 8;
					return size;
				}
				bool OverviewResponse::ReadData(Buffer::ArrayBuffer& buffer)
				{
					IMessage::ReadData(buffer);
					switch (buffer.Read<uint16_t>()) {
					case 0x1:
						{
							result = static_cast<UserResult>(buffer.Read<uint16_t>());
							message = buffer.Read<std::string>();
							uptimeSeconds = buffer.Read<uint64_t>();
							usersTotal = buffer.Read<uint32_t>();
							uiClientsOnline = buffer.Read<uint32_t>();
							hasDeviceInfo = buffer.Read<uint8_t>() != 0;
							computersKnown = buffer.Read<uint32_t>();
							agentsOnline = buffer.Read<uint32_t>();
							usedPhysicalMemory = buffer.Read<uint64_t>();
							availablePhysicalMemory = buffer.Read<uint64_t>();
							cpuLoad = std::bit_cast<double>(buffer.Read<uint64_t>());
							const uint32_t count = buffer.Read<uint32_t>();
							if (count > kMaxListEntries)
								return false;
							agents.clear();
							for (uint32_t i = 0; i < count; i++) {
								AgentInfo a;
								a.name = buffer.Read<std::string>();
								a.address = buffer.Read<std::string>();
								a.trust = buffer.Read<std::string>();
								a.connectedSeconds = buffer.Read<uint64_t>();
								agents.push_back(std::move(a));
							}
							return true;
						}
					default:
						return false;
					}
				}
				bool OverviewResponse::WriteData(Buffer::ArrayBuffer& buffer)
				{
					SAVE_WRITE_EXPR(IMessage::WriteData(buffer));
					SAVE_WRITE(buffer, uint16_t, version);
					SAVE_WRITE(buffer, uint16_t, static_cast<uint16_t>(result));
					SAVE_WRITE(buffer, std::string, message);
					SAVE_WRITE(buffer, uint64_t, uptimeSeconds);
					SAVE_WRITE(buffer, uint32_t, usersTotal);
					SAVE_WRITE(buffer, uint32_t, uiClientsOnline);
					SAVE_WRITE(buffer, uint8_t, static_cast<uint8_t>(hasDeviceInfo ? 1 : 0));
					SAVE_WRITE(buffer, uint32_t, computersKnown);
					SAVE_WRITE(buffer, uint32_t, agentsOnline);
					SAVE_WRITE(buffer, uint64_t, usedPhysicalMemory);
					SAVE_WRITE(buffer, uint64_t, availablePhysicalMemory);
					SAVE_WRITE(buffer, uint64_t, std::bit_cast<uint64_t>(cpuLoad));
					SAVE_WRITE(buffer, uint32_t, static_cast<uint32_t>(agents.size()));
					for (auto& a : agents) {
						SAVE_WRITE(buffer, std::string, a.name);
						SAVE_WRITE(buffer, std::string, a.address);
						SAVE_WRITE(buffer, std::string, a.trust);
						SAVE_WRITE(buffer, uint64_t, a.connectedSeconds);
					}
					return true;
				}
			}
		}
	}
}
