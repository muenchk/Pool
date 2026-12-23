#pragma once

#include "CommonLib/Network/Communication.h"
#ifdef POOL_AGENT
#	include "CommonLib/FunctionTask.h"
#endif

using IMessage = CommonLib::Network::Functions::IMessage;

namespace ClientN
{
	class MessageHandler;
	class DataClient;

	class Communication : public Network::ICommunication
	{
	private:
		ClientCommInfo _info;

		MessageHandler* _messageHandler = nullptr;

		bool Send(IMessage& message);
		std::shared_ptr<DataClient> _forms = nullptr;
#ifdef POOL_AGENT
		std::atomic<CommonLib::TaskController*> _controller{ nullptr };
#endif

#ifdef POOL_CLIENT
		// A user management request that is waiting for its answer (see ICommunication::ClientCommInfo).
		struct UserCorrespondence : public ICorrespondence
		{
			CorrespondenceType GetType() override { return CorrespondenceType::None; }
			uint64_t function = 0;
			std::string username;  // login only: who we asked to log in as
		};
		// Registers a pending request; the returned id goes into the request's correspondenceID.
		uint64_t Expect(uint64_t function, const std::string& username = "");
		// Finds (and consumes) the pending request a response answers. Null, and logged, if there is none or it was
		// made for a different function: the response is unsolicited or a replay and must be ignored.
		std::unique_ptr<UserCorrespondence> Answered(IMessage* response);
		// pools: send a change (the answer arrives in UnitData) / take the answer to a change
		template <class Request>
		bool SendUnitRequest(Request& request, uint64_t function);
		template <class Response>
		void OnUnitAction(IMessage* message);
#endif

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
		void HandleMessage(std::unique_ptr<CommonLib::Network::Functions::IMessage> message, bool verified);

#ifdef POOL_AGENT
		/// <summary>
		/// The controller the agent's work runs on (null: the work runs on the calling thread). Set it before the connection
		/// starts and clear it before the controller stops.
		/// </summary>
		void SetTaskController(CommonLib::TaskController* controller);
		/// <summary>
		/// Runs [work] as a task (or right here if there is no controller)
		/// </summary>
		void RunAsTask(const std::string& name, std::function<void()> work);
#endif

		static Communication* GetSingleton();

		/// <summary>
		/// The form store: it sends its requests through this communication and gets the server's answers from it
		/// </summary>
		void SetFormData(std::shared_ptr<DataClient> data);
		/// <summary>
		/// The connection went away: forms that are being requested are given up
		/// </summary>
		void FormsDisconnected();

		bool PostClientStats();
		bool PostClientInfo();

#ifdef POOL_CLIENT
		// ----- UI client: log in and manage user accounts on the server -----
		// The server decides what the logged in user may do; the answers arrive in UserSession.
		// [password] is wiped after sending.
		bool Login(const std::string& username, std::string& password);
		bool CreateUser(const std::string& username, const std::string& fullname, std::string& password, uint64_t permissions);
		bool GrantPermissions(const std::string& username, uint64_t permissions);
		// Deleting needs the DeleteUser permission; on success the user list is refreshed.
		bool DeleteUser(const std::string& username);
		// Ends the login: the local state is cleared at once (the UI returns to the sign-in screen) and the server is told to forget the login.
		void Logout();
		// Answers arrive in ServerData.
		bool RequestOverview();
		// pools and computers
		bool RequestUnits();
		bool CreatePool(CommonLib::FormID parent, const std::string& name);
		bool RenamePool(CommonLib::FormID pool, const std::string& name);
		bool DeletePool(CommonLib::FormID pool);
		bool MoveUnit(CommonLib::FormID unit, CommonLib::FormID newParent);
		bool RequestUsers();
		// Forgets all pending requests (call when the connection changes): no answer can belong to them any more.
		void ResetCorrespondences() { _info.Clear(); }
#endif
	};
}
