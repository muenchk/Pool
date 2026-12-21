// Requests of the UI clients about pools and computers (the organizational units). The rules are in UnitManager.

#include "Communication.h"
#include "MessageHandler.h"
#include "UnitManager.h"
#include "CommonLib/Network/UnitMessages.h"

#pragma push_macro("SendMessage")
#undef SendMessage

using ServerFunctions = CommonLib::Network::ServerFunctions;

using namespace CommonLib::Network;
using namespace CommonLib::Network::Functions;

namespace ServerN
{
	namespace
	{
		template <class Response>
		void FillUnit(Response& response, const UnitManager::Result& r, uint64_t correspondenceID)
		{
			response.correspondenceID = correspondenceID;
			response.result = r.result;
			response.message = r.message.empty() && r.result != UserResult::Ok ? std::string(toString(r.result)) : r.message;
			response.unit = r.unit;
		}
	}

	bool Communication::IsUnitFunction(uint64_t function)
	{
		return function == ServerFunctions::ListUnits || function == ServerFunctions::CreatePool || function == ServerFunctions::RenamePool ||
		       function == ServerFunctions::DeletePool || function == ServerFunctions::MoveUnit;
	}

	void Communication::Handler_ListUnits(uint64_t connectionID, IMessage* message)
	{
		Functions::Server::ListUnitsResponse response;
		response.correspondenceID = message->correspondenceID;
		auto r = UnitManager::GetSingleton()->List(connectionID, response.units);
		response.result = r.result;
		response.message = r.message.empty() && r.result != UserResult::Ok ? std::string(toString(r.result)) : r.message;
		SendToConnection(connectionID, response);
	}

	void Communication::Handler_CreatePool(uint64_t connectionID, IMessage* message)
	{
		auto mes = dynamic_cast<Functions::Client::CreatePoolRequest*>(message);
		if (!mes)
			return;
		Functions::Server::CreatePoolResponse response;
		FillUnit(response, UnitManager::GetSingleton()->CreatePool(connectionID, mes->parent, mes->name), mes->correspondenceID);
		SendToConnection(connectionID, response);
	}

	void Communication::Handler_RenamePool(uint64_t connectionID, IMessage* message)
	{
		auto mes = dynamic_cast<Functions::Client::RenamePoolRequest*>(message);
		if (!mes)
			return;
		Functions::Server::RenamePoolResponse response;
		FillUnit(response, UnitManager::GetSingleton()->RenamePool(connectionID, mes->pool, mes->name), mes->correspondenceID);
		SendToConnection(connectionID, response);
	}

	void Communication::Handler_DeletePool(uint64_t connectionID, IMessage* message)
	{
		auto mes = dynamic_cast<Functions::Client::DeletePoolRequest*>(message);
		if (!mes)
			return;
		Functions::Server::DeletePoolResponse response;
		FillUnit(response, UnitManager::GetSingleton()->DeletePool(connectionID, mes->pool), mes->correspondenceID);
		SendToConnection(connectionID, response);
	}

	void Communication::Handler_MoveUnit(uint64_t connectionID, IMessage* message)
	{
		auto mes = dynamic_cast<Functions::Client::MoveUnitRequest*>(message);
		if (!mes)
			return;
		Functions::Server::MoveUnitResponse response;
		FillUnit(response, UnitManager::GetSingleton()->MoveUnit(connectionID, mes->unit, mes->newParent), mes->correspondenceID);
		SendToConnection(connectionID, response);
	}

	void Communication::RejectUnitRequest(uint64_t connectionID, IMessage* message, const std::string& text)
	{
		UnitManager::Result r;
		r.result = UserResult::NotAllowed;
		r.message = text;
		switch (message->FunctionType()) {
		case ServerFunctions::ListUnits:
			{
				Functions::Server::ListUnitsResponse response;
				response.correspondenceID = message->correspondenceID;
				response.result = r.result;
				response.message = r.message;
				SendToConnection(connectionID, response);
			}
			break;
		case ServerFunctions::CreatePool:
			{
				Functions::Server::CreatePoolResponse response;
				FillUnit(response, r, message->correspondenceID);
				SendToConnection(connectionID, response);
			}
			break;
		case ServerFunctions::RenamePool:
			{
				Functions::Server::RenamePoolResponse response;
				FillUnit(response, r, message->correspondenceID);
				SendToConnection(connectionID, response);
			}
			break;
		case ServerFunctions::DeletePool:
			{
				Functions::Server::DeletePoolResponse response;
				FillUnit(response, r, message->correspondenceID);
				SendToConnection(connectionID, response);
			}
			break;
		case ServerFunctions::MoveUnit:
			{
				Functions::Server::MoveUnitResponse response;
				FillUnit(response, r, message->correspondenceID);
				SendToConnection(connectionID, response);
			}
			break;
		}
	}
}

#pragma pop_macro("SendMessage")
