#pragma once

#include "CommonLib/Network/Communication.h"

using IMessage = CommonLib::Network::Functions::IMessage;

namespace ClientN
{
	class MessageHandler;

	class Communication : public Network::ICommunication
	{
	private:
		ClientCommInfo _info;

		MessageHandler* _messageHandler = nullptr;
	public:
		Communication();

		void HandleMessage(CommonLib::Network::Functions::IMessage* message, bool verified);

		static Communication* GetSingleton();

		bool PostClientStats();
		bool PostClientInfo();
	};
}
