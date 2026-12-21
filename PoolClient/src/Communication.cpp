#include "Communication.h"
#include "MessageHandler.h"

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
	Communication* Communication::GetSingleton()
	{
		static Communication comm;
		return std::addressof(comm);
	}
	bool Communication::Send(IMessage& message)
	{
		Buffer::ArrayBuffer buffer(message.GetDataSize());
		if (!message.WriteData(buffer))
			return false;
		return _messageHandler->SendMessage(0, buffer.GetBuffer().first, buffer.Size());
	}
	bool Communication::PostClientStats()
	{
		Utility::SystemUsage usage;
		if (Utility::GetSystemUsage(usage) == false) {
			logwarn("Cannot retrieve system status");
			return false;
		}

		std::unique_ptr<Server::ClientStatsPost> message(static_cast<Server::ClientStatsPost*>(Server::ClientStatsPost::Create()));
		message->usage = usage;
		message->couldRetrieveValues = true;
		return Send(*message);
	}
	bool Communication::PostClientInfo()
	{
		Utility::SystemLimits limits;
		if (Utility::GetSystemLimits(limits) == false) {
			logwarn("Cannot retrieve system limits");
		}

		std::unique_ptr<Server::ClientInfoPost> message(static_cast<Server::ClientInfoPost*>(Server::ClientInfoPost::Create()));
		message->limits = limits;
		return Send(*message);
	}

#ifdef POOL_AGENT
	bool Communication::Handle_RequestClientInfo(IMessage* message)
	{
		Utility::SystemLimits limits;
		if (Utility::GetSystemLimits(limits) == false)
			logwarn("Cannot retrieve system limits");

		std::unique_ptr<Client::ClientInfoResponse> response(static_cast<Client::ClientInfoResponse*>(Client::ClientInfoResponse::Create()));
		response->correspondenceID = message->correspondenceID;
		response->limits = limits;
		return Send(*response);
	}
	bool Communication::Handle_RequestClientStats(IMessage* message)
	{
		std::unique_ptr<Client::ClientStatsResponse> response(static_cast<Client::ClientStatsResponse*>(Client::ClientStatsResponse::Create()));
		response->correspondenceID = message->correspondenceID;
		response->couldRetrieveValues = Utility::GetSystemUsage(response->usage);
		return Send(*response);
	}
	bool Communication::Handle_ExecuteFunction(IMessage* message)
	{
		// TODO: create the IFunction from the message payload and run it on the TaskController
		logwarn("ExecuteFunction is not implemented yet");
		return false;
	}
	bool Communication::Handle_RunProgram(IMessage* message)
	{
		// TODO: resolve the Execution form and run it with the ExecutionHandler
		logwarn("RunProgram is not implemented yet");
		return false;
	}
#endif

	void Communication::HandleMessage(CommonLib::Network::Functions::IMessage* message, bool verified)
	{
#ifdef POOL_AGENT
		switch (message->FunctionType()) {
		case ClientFunctions::RequestClientInfo:
			Handle_RequestClientInfo(message);
			break;
		case ClientFunctions::RequestClientStats:
			Handle_RequestClientStats(message);
			break;
		case ClientFunctions::ExecuteFunction:
		case ClientFunctions::RunProgram:
			// Never execute anything based on an unsigned message: a compromised channel must not be enough.
			if (!verified) {
				logwarn("refusing unsigned execution request (function {})", message->FunctionType());
				break;
			}
			if (message->FunctionType() == ClientFunctions::ExecuteFunction)
				Handle_ExecuteFunction(message);
			else
				Handle_RunProgram(message);
			break;
		default:
			logwarn("unhandled function {}", message->FunctionType());
			break;
		}
#else
		// The UI client only observes: it never executes server tasks. Handlers for server data
		// (computers, status of agents, form updates) are added here as the UI grows.
		loginfo("received function {} (verified: {})", message->FunctionType(), verified);
#endif
	}
}

#pragma pop_macro("SendMessage")
