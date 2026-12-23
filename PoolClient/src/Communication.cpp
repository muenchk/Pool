#include "Communication.h"
#include "MessageHandler.h"
#include "Data.h"
#include "CommonLib/Network/FormMessages.h"

#ifdef POOL_CLIENT
#	include "CommonLib/Network/UserMessages.h"
#	include "CommonLib/Network/ServerMessages.h"
#	include "CommonLib/Network/UnitMessages.h"
#	include "UserSession.h"
#	include "ServerData.h"
#	include "UnitData.h"
#	include <openssl/crypto.h>
#endif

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
	void Communication::SetFormData(std::shared_ptr<DataClient> data)
	{
		_forms = data;
		if (data)
			data->SetSender([this](IMessage& message) { return Send(message); });
	}
	void Communication::FormsDisconnected()
	{
		if (_forms)
			_forms->OnDisconnect();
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

#ifdef POOL_AGENT
	void Communication::SetTaskController(CommonLib::TaskController* controller)
	{
		_controller = controller;
	}
	void Communication::RunAsTask(const std::string& name, std::function<void()> work)
	{
		auto wrapped = [name, work = std::move(work)]() {
			try {
				work();
			} catch (const std::exception& e) {
				logwarn("The task {} failed: {}", name, e.what());
			}
		};
		if (auto controller = _controller.load()) {
			CommonLib::PostTask(*controller, name, std::move(wrapped));
		} else {
			wrapped();
		}
	}
#endif

	void Communication::HandleMessage(std::unique_ptr<CommonLib::Network::Functions::IMessage> owned, bool verified)
	{
		IMessage* message = owned.get();
#ifdef POOL_AGENT
		// every request is answered by a task: gathering system information must not hold up the message thread
		auto shared = std::shared_ptr<IMessage>(std::move(owned));
		switch (message->FunctionType()) {
		case ServerFunctions::RequestForm:
			// only wakes the task that waits for the form
			if (auto r = dynamic_cast<Server::RequestFormResponse*>(message); r && _forms)
				_forms->OnFormResponse(*r);
			break;
		case ClientFunctions::RequestClientInfo:
			RunAsTask("RequestClientInfo", [this, shared] { Handle_RequestClientInfo(shared.get()); });
			break;
		case ClientFunctions::RequestClientStats:
			RunAsTask("RequestClientStats", [this, shared] { Handle_RequestClientStats(shared.get()); });
			break;
		case ClientFunctions::ExecuteFunction:
		case ClientFunctions::RunProgram:
			// Never execute anything based on an unsigned message: a compromised channel must not be enough.
			if (!verified) {
				logwarn("refusing unsigned execution request (function {})", message->FunctionType());
				break;
			}
			if (message->FunctionType() == ClientFunctions::ExecuteFunction)
				RunAsTask("ExecuteFunction", [this, shared] { Handle_ExecuteFunction(shared.get()); });
			else
				RunAsTask("RunProgram", [this, shared] { Handle_RunProgram(shared.get()); });
			break;
		default:
			logwarn("unhandled function {}", message->FunctionType());
			break;
		}
#else
		// The UI client never executes server tasks; it only receives answers to its own user management requests.
		switch (message->FunctionType()) {
		case ServerFunctions::RequestForm:
			if (auto r = dynamic_cast<Server::RequestFormResponse*>(message); r && _forms)
				_forms->OnFormResponse(*r);
			break;
		case ServerFunctions::Login:
			if (auto r = dynamic_cast<Server::LoginResponse*>(message)) {
				if (auto request = Answered(message))
					UserSession::GetSingleton()->OnLoginResponse(request->username, r->result, r->permissions, r->message);
			}
			break;
		case ServerFunctions::CreateUser:
			if (auto r = dynamic_cast<Server::CreateUserResponse*>(message)) {
				if (Answered(message))
					UserSession::GetSingleton()->OnCreateResponse(r->result, r->permissions, r->message);
			}
			break;
		case ServerFunctions::GrantPermissions:
			if (auto r = dynamic_cast<Server::GrantPermissionsResponse*>(message)) {
				if (Answered(message))
					UserSession::GetSingleton()->OnGrantResponse(r->result, r->permissions, r->message);
			}
			break;
		case ServerFunctions::DeleteUser:
			if (auto r = dynamic_cast<Server::DeleteUserResponse*>(message)) {
				if (Answered(message)) {
					UserSession::GetSingleton()->OnDeleteResponse(r->result, r->message);
					if (r->result == CommonLib::Network::UserResult::Ok)
						RequestUsers();
				}
			}
			break;
		case ServerFunctions::Logout:
			if (dynamic_cast<Server::LogoutResponse*>(message))
				Answered(message);  // nothing to do: the local state was cleared when the request was sent
			break;
		case ServerFunctions::ListUsers:
			if (auto r = dynamic_cast<Server::ListUsersResponse*>(message)) {
				if (Answered(message))
					ServerData::GetSingleton()->OnUsers(*r);
			}
			break;
		case ServerFunctions::ServerOverview:
			if (auto r = dynamic_cast<Server::OverviewResponse*>(message)) {
				if (Answered(message))
					ServerData::GetSingleton()->OnOverview(*r);
			}
			break;
		case ServerFunctions::ListUnits:
			if (auto r = dynamic_cast<Server::ListUnitsResponse*>(message)) {
				if (Answered(message))
					UnitData::GetSingleton()->OnUnits(*r);
			}
			break;
		case ServerFunctions::CreatePool:
			OnUnitAction<Server::CreatePoolResponse>(message);
			break;
		case ServerFunctions::RenamePool:
			OnUnitAction<Server::RenamePoolResponse>(message);
			break;
		case ServerFunctions::DeletePool:
			OnUnitAction<Server::DeletePoolResponse>(message);
			break;
		case ServerFunctions::MoveUnit:
			OnUnitAction<Server::MoveUnitResponse>(message);
			break;
		default:
			loginfo("received function {} (verified: {})", message->FunctionType(), verified);
			break;
		}
#endif
	}
}

#ifdef POOL_CLIENT
namespace ClientN
{
	namespace
	{
		void Wipe(std::string& s)
		{
			OPENSSL_cleanse(s.data(), s.size());
			s.clear();
		}
	}

	uint64_t Communication::Expect(uint64_t function, const std::string& username)
	{
		auto* request = new UserCorrespondence;
		request->function = function;
		request->username = username;
		return _info.GetCorrespondenceID(request);
	}

	std::unique_ptr<Communication::UserCorrespondence> Communication::Answered(IMessage* response)
	{
		const uint64_t function = response->FunctionType();
		ICorrespondence* taken = nullptr;
		if (response->messageType == CommonLib::Network::Functions::MessageType::Response && response->correspondenceID != 0) {
			taken = _info.TakeCorrespondence(response->correspondenceID, [function](ICorrespondence* c) {
				auto* pending = dynamic_cast<UserCorrespondence*>(c);
				return pending && pending->function == function;
			});
		}
		if (!taken) {
			logwarn("ignoring response to function {} (correspondence {}): no matching pending request (unsolicited or replayed)", function, Utility::GetHex(response->correspondenceID));
			return nullptr;
		}
		return std::unique_ptr<UserCorrespondence>(static_cast<UserCorrespondence*>(taken));
	}

	bool Communication::Login(const std::string& username, std::string& password)
	{
		UserSession::GetSingleton()->BeginRequest();
		Client::LoginRequest request;
		request.correspondenceID = Expect(ServerFunctions::Login, username);
		request.username = username;
		request.password = password;
		Wipe(password);
		const bool sent = Send(request);
		Wipe(request.password);
		if (!sent)
		{
			_info.DeleteCorrespondence(request.correspondenceID);
			UserSession::GetSingleton()->OnLoginResponse(username, CommonLib::Network::UserResult::ServerError, 0, "not connected to the server");
		}
		return sent;
	}

	bool Communication::CreateUser(const std::string& username, const std::string& fullname, std::string& password, uint64_t permissions)
	{
		UserSession::GetSingleton()->BeginRequest();
		Client::CreateUserRequest request;
		request.correspondenceID = Expect(ServerFunctions::CreateUser);
		request.username = username;
		request.fullname = fullname;
		request.password = password;
		request.permissions = permissions;
		Wipe(password);
		const bool sent = Send(request);
		Wipe(request.password);
		if (!sent)
		{
			_info.DeleteCorrespondence(request.correspondenceID);
			UserSession::GetSingleton()->OnCreateResponse(CommonLib::Network::UserResult::ServerError, 0, "not connected to the server");
		}
		return sent;
	}

	bool Communication::DeleteUser(const std::string& username)
	{
		UserSession::GetSingleton()->BeginRequest();
		Client::DeleteUserRequest request;
		request.correspondenceID = Expect(ServerFunctions::DeleteUser);
		request.username = username;
		const bool sent = Send(request);
		if (!sent) {
			_info.DeleteCorrespondence(request.correspondenceID);
			UserSession::GetSingleton()->OnDeleteResponse(CommonLib::Network::UserResult::ServerError, "not connected to the server");
		}
		return sent;
	}

	void Communication::Logout()
	{
		// Whatever the server says, this client no longer acts as that user: drop everything still pending, so late
		// answers to earlier requests cannot fill the UI again, and only then register the logout itself.
		_info.Clear();
		ServerData::GetSingleton()->Reset();
		UnitData::GetSingleton()->Reset();
		UserSession::GetSingleton()->Reset("signed out");

		Client::LogoutRequest request;
		request.correspondenceID = Expect(ServerFunctions::Logout);
		if (!Send(request))
			_info.DeleteCorrespondence(request.correspondenceID);
	}

	bool Communication::RequestOverview()
	{
		Client::OverviewRequest request;
		request.correspondenceID = Expect(ServerFunctions::ServerOverview);
		ServerData::GetSingleton()->OverviewRequested();
		const bool sent = Send(request);
		if (!sent)
			_info.DeleteCorrespondence(request.correspondenceID);
		return sent;
	}

	bool Communication::RequestUnits()
	{
		Client::ListUnitsRequest request;
		request.correspondenceID = Expect(ServerFunctions::ListUnits);
		UnitData::GetSingleton()->UnitsRequested();
		const bool sent = Send(request);
		if (!sent)
			_info.DeleteCorrespondence(request.correspondenceID);
		return sent;
	}

	// sends a change of the pools; the answer is reported through UnitData
	template <class Request>
	bool Communication::SendUnitRequest(Request& request, uint64_t function)
	{
		UnitData::GetSingleton()->ActionStarted();
		request.correspondenceID = Expect(function);
		const bool sent = Send(request);
		if (!sent) {
			_info.DeleteCorrespondence(request.correspondenceID);
			UnitData::GetSingleton()->OnAction(CommonLib::Network::UserResult::ServerError, "not connected to the server");
		}
		return sent;
	}

	template <class Response>
	void Communication::OnUnitAction(IMessage* message)
	{
		auto r = dynamic_cast<Response*>(message);
		if (!r || !Answered(message))
			return;
		UnitData::GetSingleton()->OnAction(r->result, r->message);
		if (r->result == CommonLib::Network::UserResult::Ok)
			RequestUnits();  // the list changed
	}

	bool Communication::CreatePool(CommonLib::FormID parent, const std::string& name)
	{
		Client::CreatePoolRequest request;
		request.parent = parent;
		request.name = name;
		return SendUnitRequest(request, ServerFunctions::CreatePool);
	}

	bool Communication::RenamePool(CommonLib::FormID pool, const std::string& name)
	{
		Client::RenamePoolRequest request;
		request.pool = pool;
		request.name = name;
		return SendUnitRequest(request, ServerFunctions::RenamePool);
	}

	bool Communication::DeletePool(CommonLib::FormID pool)
	{
		Client::DeletePoolRequest request;
		request.pool = pool;
		return SendUnitRequest(request, ServerFunctions::DeletePool);
	}

	bool Communication::MoveUnit(CommonLib::FormID unit, CommonLib::FormID newParent)
	{
		Client::MoveUnitRequest request;
		request.unit = unit;
		request.newParent = newParent;
		return SendUnitRequest(request, ServerFunctions::MoveUnit);
	}

	bool Communication::RequestUsers()
	{
		Client::ListUsersRequest request;
		request.correspondenceID = Expect(ServerFunctions::ListUsers);
		ServerData::GetSingleton()->UsersRequested();
		const bool sent = Send(request);
		if (!sent)
			_info.DeleteCorrespondence(request.correspondenceID);
		return sent;
	}

	bool Communication::GrantPermissions(const std::string& username, uint64_t permissions)
	{
		UserSession::GetSingleton()->BeginRequest();
		Client::GrantPermissionsRequest request;
		request.correspondenceID = Expect(ServerFunctions::GrantPermissions);
		request.username = username;
		request.permissions = permissions;
		const bool sent = Send(request);
		if (!sent)
		{
			_info.DeleteCorrespondence(request.correspondenceID);
			UserSession::GetSingleton()->OnGrantResponse(CommonLib::Network::UserResult::ServerError, 0, "not connected to the server");
		}
		return sent;
	}
}
#endif

#pragma pop_macro("SendMessage")
