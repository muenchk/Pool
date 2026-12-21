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

		bool Send(IMessage& message);

#ifdef POOL_AGENT
		// ----- requests answered by the agent -----
		// Information only: safe to answer whether or not the message was signed.
		bool Handle_RequestClientInfo(IMessage* message);
		bool Handle_RequestClientStats(IMessage* message);
		// Anything that executes something: only ever called for messages that arrived as verified signed tasks.
		bool Handle_ExecuteFunction(IMessage* message);
		bool Handle_RunProgram(IMessage* message);
#endif
	public:
		Communication();

		/// <summary>
		/// Handles a decoded message from the server. [verified] is true only if it arrived as a
		/// signed task that passed verification.
		/// </summary>
		void HandleMessage(CommonLib::Network::Functions::IMessage* message, bool verified);

		static Communication* GetSingleton();

		bool PostClientStats();
		bool PostClientInfo();
	};
}
