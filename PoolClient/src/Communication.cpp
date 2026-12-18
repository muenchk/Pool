#include "Communication.h"
#include "MessageHandler.h"

#include <windows.h>
#include <iostream>
#include <string>

#pragma push_macro("SendMessage")
#undef SendMessage

using ServerFunctions = CommonLib::Network::ServerFunctions;
using ClientFunctions = CommonLib::Network::ClientFunctions;

using namespace CommonLib::Network::Functions;

namespace ClientN
{
	Communication::Communication() : _info(0)
	{
		_messageHandler = MessageHandler::GetSingleton();
	}
	void Communication::HandleMessage(CommonLib::Network::Functions::IMessage* message, bool verified)
	{
	}
	Communication* Communication::GetSingleton()
	{
		static Communication comm;
		return std::addressof(comm);
	}
	bool Communication::PostClientStats()
	{
		Utility::SystemUsage usage;
		if (Utility::GetSystemUsage(usage) == false) {
			logwarn("Cannot retrieve system status");
			return false;
		}

		auto* message = static_cast<Server::ClientStatsPost*>(Server::ClientStatsPost::Create());

		message->usage = usage;
		message->couldRetrieveValues = true;

		Buffer::ArrayBuffer buffer(message->GetDataSize());
		message->WriteData(buffer);

		return _messageHandler->SendMessage(0, buffer.GetBuffer().first, buffer.Size());
	}
	bool Communication::PostClientInfo()
	{
		Utility::SystemLimits limits;
		if (Utility::GetSystemLimits(limits) == false) {
			logwarn("Cannot retrieve system limits");
		}

		auto* message = static_cast<Server::ClientInfoPost*>(Server::ClientInfoPost::Create());

		Utility::SystemLimits;


		message->os = Utility::GetOSString();
		message->systemName = Utility::GetHostName();
		message->limits = limits;

		Buffer::ArrayBuffer buffer(message->GetDataSize());
		message->WriteData(buffer);

		return _messageHandler->SendMessage(0, buffer.GetBuffer().first, buffer.Size());
	}
}

#pragma pop_macro("SendMessage")
