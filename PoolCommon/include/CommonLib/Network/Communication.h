/*
* Common declarations of remote functions for server / client
*/

#pragma once

#include "CommonLib/Serializable.h"
#include "CommonLib/Function.h"
#include "CommonLib/Utility.h"

namespace CommonLib
{
	class IData;

	namespace Network
	{
		struct ServerFunctions
		{
			enum ServerFunction : uint64_t
			{
				/// <summary>
				/// client posts system information
				/// </summary>
				PostClientInfo = 0,
				/// <summary>
				/// client posts system statistics
				/// </summary>
				PostClientStats,

				/// <summary>
				/// called when client requests a specific form
				/// </summary>
				RequestForm,
				/// <summary>
				/// called when client requests the creation of a new form of any type
				/// </summary>
				CreateForm,
				/// <summary>
				/// called when client requests for a specific form to be deleted
				/// </summary>
				DeleteForm,
				/// <summary>
				/// called when client wants to update the content of a specific form
				/// </summary>
				UpdateForm,

				/// <summary>
				/// UI client logs in as a user
				/// </summary>
				Login,
				/// <summary>
				/// UI client asks for a new user account to be created
				/// </summary>
				CreateUser,
				/// <summary>
				/// UI client asks for permissions to be granted to a user
				/// </summary>
				GrantPermissions,
				/// <summary>
				/// UI client asks for a user account to be deleted
				/// </summary>
				DeleteUser,
				/// <summary>
				/// UI client asks for the list of user accounts
				/// </summary>
				ListUsers,
				/// <summary>
				/// UI client asks for the server overview (statistics)
				/// </summary>
				ServerOverview,
				/// <summary>
				/// UI client logs out (the connection stays)
				/// </summary>
				Logout,
				/// <summary>
				/// UI client asks for the pools and computers (the organizational units)
				/// </summary>
				ListUnits,
				CreatePool,
				RenamePool,
				DeletePool,
				/// <summary>
				/// move a computer or a pool into a pool, or out of its pool
				/// </summary>
				MoveUnit,
				/// <summary>
				/// server management (each needs its own permission): shut the server application down / restart it /
				/// update it from an archive on the server and restart it / save now / create a backup now
				/// </summary>
				ShutdownServer,
				RestartServer,
				UpdateServer,
				SaveServer,
				BackupServer,
			};
		};

		/// <summary>
		/// Functions that can be called on agents
		/// </summary>
		struct ClientFunctions
		{
			enum ClientFunction : uint64_t
			{
				/// <summary>
				/// server requests system info from the client
				/// </summary>
				RequestClientInfo = (uint64_t)1 << 32,
				/// <summary>
				/// server requests system statistics from the client
				/// </summary>
				RequestClientStats,
				/// <summary>
				/// Execute the IFunction with the given id and data
				/// </summary>
				ExecuteFunction,
				/// <summary>
				/// Runs the execution with formid X
				/// </summary>
				RunProgram,
			};
		};

		namespace Functions
		{
			static const uint16_t version = 0x1;

			enum class MessageType : uint16_t
			{
				/// <summary>
				/// sends a message requesting for an answer
				/// </summary>
				Request = 1,
				/// <summary>
				/// sends a message "posting" data (unsolicited sending of data)
				/// </summary>
				Post = 2,
				/// <summary>
				/// responds to an earlier already received message
				/// </summary>
				Response = 3,
			};

			struct IMessage
			{
				MessageType messageType = MessageType::Request;
				uint64_t correspondenceID = 0;

				virtual ~IMessage() = default;

				virtual uint64_t FunctionType() = 0;
				virtual size_t GetDataSize();
				virtual bool ReadData(Buffer::ArrayBuffer& buffer);
				virtual bool WriteData(Buffer::ArrayBuffer& buffer);
			};

			/*The interfaces here implement the data that is transmitted/requested and unified
			* read/write functions for serialization / deserialization. This guarantees that both
			* server and client know the same data and store them identically.
			* Server and client only implement their specific handlers. On post the server stores the data.
			* The client uses the handler to retrieve the data on request and send the data on post
			*/

			namespace Client
			{
				/// <summary>
				/// Request info from a client
				/// </summary>
				class ClientInfoRequest : public IMessage
				{
				public:
					ClientInfoRequest() {
						messageType = MessageType::Request;
					}
					// Inherited via IRequestParameter
					virtual uint64_t FunctionType() override { return ClientFunctions::RequestClientInfo; }

					static IMessage* Create() {
						return new ClientInfoRequest;
					}
				};

				/// <summary>
				/// reponse to client info request
				/// </summary>
				class ClientInfoResponse : public IMessage
				{
					static const uint16_t version = 0x1;
				public:
					Utility::SystemLimits limits;

					ClientInfoResponse()
					{
						messageType = MessageType::Response;
					}
					// Inherited via IResponseContent
					virtual uint64_t FunctionType() override { return ClientFunctions::RequestClientInfo; }

					virtual size_t GetDataSize() override;
					virtual bool ReadData(Buffer::ArrayBuffer& buffer) override;
					virtual bool WriteData(Buffer::ArrayBuffer& buffer) override;

					static IMessage* Create()
					{
						return new ClientInfoResponse;
					}
				};

				/// <summary>
				/// request client stats
				/// </summary>
				class ClientStatsRequest : public IMessage
				{
				public:
					ClientStatsRequest()
					{
						messageType = MessageType::Request;
					}
					// Inherited via IResponseContent
					virtual uint64_t FunctionType() override { return ClientFunctions::RequestClientStats; }

					static IMessage* Create()
					{
						return new ClientStatsRequest;
					}
				};

				/// <summary>
				/// reponse to client stats request
				/// </summary>
				class ClientStatsResponse : public IMessage
				{
					static const uint16_t version = 0x1;
				public:
					Utility::SystemUsage usage;

					bool couldRetrieveValues = false;

					ClientStatsResponse()
					{
						messageType = MessageType::Response;
					}
					// Inherited via IResponseContent
					virtual uint64_t FunctionType() override { return ClientFunctions::RequestClientStats; }

					virtual size_t GetDataSize() override;
					virtual bool ReadData(Buffer::ArrayBuffer& buffer) override;
					virtual bool WriteData(Buffer::ArrayBuffer& buffer) override;

					static IMessage* Create()
					{
						return new ClientStatsResponse;
					}
				};

				class ClientExecuteFunctionRequest : public IMessage
				{
				public:
					ClientExecuteFunctionRequest()
					{
						messageType = MessageType::Request;
					}
					// Inherited via IResponseContent
					virtual uint64_t FunctionType() override { return ClientFunctions::ExecuteFunction; }

					static IMessage* Create()
					{
						return new ClientExecuteFunctionRequest;
					}
				};
			}

			namespace Server
			{
				/// <summary>
				/// unsolited psot of client info
				/// </summary>
				class ClientInfoPost : public Client::ClientInfoResponse
				{
				public:
					ClientInfoPost() {
						messageType = MessageType::Post;
					}

					// Inherited via IResponseContent
					virtual uint64_t FunctionType() override { return ServerFunctions::PostClientInfo; }

					static IMessage* Create()
					{
						return new ClientInfoPost;
					}
				};
				/// <summary>
				/// unsolicited post of client stats
				/// </summary>
				class ClientStatsPost : public  Client::ClientStatsResponse
				{
				public:
					ClientStatsPost()
					{
						messageType = MessageType::Post;
					}

					// Inherited via IResponseContent
					virtual uint64_t FunctionType() override { return ServerFunctions::PostClientStats; }

					static IMessage* Create()
					{
						return new ClientStatsPost;
					}

				};
			}
		}

		void RegisterCommonCommunicationFunctions(std::shared_ptr<IData> data);

		class FunctionRegistry
		{
		private:
			static inline std::unordered_map<uint64_t, std::function<Functions::IMessage*()>> _requests;
			static inline std::unordered_map<uint64_t, std::function<Functions::IMessage*()>> _responses;
			static inline std::unordered_map<uint64_t, std::function<Functions::IMessage*()>> _posts;

		public:
			static Functions::IMessage* CreateMessage(Buffer::ArrayBuffer& buffer);

			static void RegisterIMessageFactory(Functions::MessageType messageType, uint64_t functionType, std::function<Functions::IMessage*()> create);
		};

		class ICommunication
		{
		protected:
			enum class CorrespondenceType
			{
				None = 0,
				Callback,
			};

			struct ICorrespondence
			{
				virtual ~ICorrespondence() = default;
				virtual CorrespondenceType GetType() = 0;
			};
			struct Correspondence : public ICorrespondence
			{
				virtual CorrespondenceType GetType() { return CorrespondenceType::None; }
			};

			struct CorrespondenceCallback : public ICorrespondence
			{
				virtual CorrespondenceType GetType() { return CorrespondenceType::Callback; }
				std::function<void(ICorrespondence*)> _func;
			};

			struct ClientCommInfo
			{
			private:
				std::atomic_flag _nextCorrespondenceIDLock = ATOMIC_FLAG_INIT;

				boost::unordered_flat_map<uint64_t /*correspondence id*/, ICorrespondence* /*callback*/> _correspondenceMap;
				std::atomic_flag _correspondenceMapLock = ATOMIC_FLAG_INIT;

				FormID _clientID = 0;

				uint64_t _nextCorrespondenceID = 1;

			public:
				ClientCommInfo(FormID clientID) : _clientID(clientID) {}
				~ClientCommInfo();

				uint64_t GetCorrespondenceID(ICorrespondence* corr);

				ICorrespondence* GetCorrespondence(uint64_t id);

				void DeleteCorrespondence(uint64_t id);

				/// <summary>
				/// Atomically removes and returns the correspondence with this id, but only if [accept] (when given) agrees.
				/// The caller owns the result. Because the entry is gone afterwards, a response can be used only once:
				/// replaying it finds nothing. Returns null for unknown ids or when [accept] refuses (entry stays).
				/// </summary>
				ICorrespondence* TakeCorrespondence(uint64_t id, const std::function<bool(ICorrespondence*)>& accept = {});

				/// <summary>
				/// Drops all open correspondences (e.g. when the connection ended: answers can no longer belong to them)
				/// </summary>
				void Clear();
			};
		};
	}
}
