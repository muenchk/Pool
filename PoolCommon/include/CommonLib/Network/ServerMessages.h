/*
* Messages that report on the server itself (uptime, load, connected machines) to a UI client.
* Not account related: they only need a logged in session (see UserMessages.h for who is logged in).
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
				/// Ask for the server overview. Any logged in user may ask; device details are only filled in with ViewDevices.
				/// </summary>
				class OverviewRequest : public IMessage
				{
					static const uint16_t version = 0x1;
				public:
					OverviewRequest() { messageType = MessageType::Request; }
					uint64_t FunctionType() override { return ServerFunctions::ServerOverview; }
					size_t GetDataSize() override;
					bool ReadData(Buffer::ArrayBuffer& buffer) override;
					bool WriteData(Buffer::ArrayBuffer& buffer) override;
					static IMessage* Create() { return new OverviewRequest; }
				};
			}

			namespace Server
			{
				struct AgentInfo
				{
					std::string name;
					std::string address;
					std::string trust;
					uint64_t connectedSeconds = 0;
				};

				class OverviewResponse : public IMessage
				{
					static const uint16_t version = 0x1;
				public:
					UserResult result = UserResult::ServerError;
					std::string message;

					uint64_t uptimeSeconds = 0;
					uint32_t usersTotal = 0;
					uint32_t uiClientsOnline = 0;
					/// <summary>
					/// the requester may see device details (ViewDevices); if false the device figures below are zero
					/// </summary>
					bool hasDeviceInfo = false;
					uint32_t computersKnown = 0;
					uint32_t agentsOnline = 0;
					std::vector<AgentInfo> agents;

					/// <summary>
					/// load of the machine the server runs on (cpuLoad < 0: unknown)
					/// </summary>
					uint64_t usedPhysicalMemory = 0;
					uint64_t availablePhysicalMemory = 0;
					double cpuLoad = -1.0;

					OverviewResponse() { messageType = MessageType::Response; }
					uint64_t FunctionType() override { return ServerFunctions::ServerOverview; }
					size_t GetDataSize() override;
					bool ReadData(Buffer::ArrayBuffer& buffer) override;
					bool WriteData(Buffer::ArrayBuffer& buffer) override;
					static IMessage* Create() { return new OverviewResponse; }
				};
			}
		}
	}
}
