/*
* Common declarations of remote functions for server / client
*/

#pragma once

#include "CommonLib/Function.h"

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
				PostClientInfo,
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
				RequestClientInfo,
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
					ClientInfoRequest() {
						messageType = MessageType::Request;
					}
					// Inherited via IRequestParameter
					virtual uint64_t FunctionType() override { return ClientFunctions::RequestClientInfo; }
				};

				/// <summary>
				/// reponse to client info request
				/// </summary>
				class ClientInfoResponse : public IMessage
				{
				public:
					std::string os = "";
					std::string systemName = "";

					uint64_t maxmemory = 0;

					ClientInfoResponse()
					{
						messageType = MessageType::Response;
					}
					// Inherited via IResponseContent
					virtual uint64_t FunctionType() override { return ClientFunctions::RequestClientInfo; }

					virtual bool ReadData(Buffer::ArrayBuffer& buffer) override;
					virtual bool WriteData(Buffer::ArrayBuffer& buffer) override;
				};

				/// <summary>
				/// request client stats
				/// </summary>
				class ClientStatsRequest : public IMessage
				{
					ClientStatsRequest()
					{
						messageType = MessageType::Request;
					}
					// Inherited via IResponseContent
					virtual uint64_t FunctionType() override { return ClientFunctions::RequestClientStats; }
				};

				/// <summary>
				/// reponse to client stats request
				/// </summary>
				class ClientStatsResponse : public IMessage
				{
				public:
					uint64_t usedMemory = 0;
					float cpuLoad = 0;
					float gpuLoad = 0;

					ClientStatsResponse()
					{
						messageType = MessageType::Response;
					}
					// Inherited via IResponseContent
					virtual uint64_t FunctionType() override { return ClientFunctions::RequestClientStats; }
				};
			}

			namespace Server
			{
				/// <summary>
				/// unsolited psot of client info
				/// </summary>
				class ClientInfoPost : public Client::ClientInfoResponse
				{
					ClientInfoPost() {
						messageType = MessageType::Post;
					}

					// Inherited via IResponseContent
					virtual uint64_t FunctionType() override { return ServerFunctions::PostClientInfo; }
				};
				/// <summary>
				/// unsolicited post of client stats
				/// </summary>
				class ClientStatsPost : public  Client::ClientStatsResponse
				{
					ClientStatsPost()
					{
						messageType = MessageType::Post;
					}

					// Inherited via IResponseContent
					virtual uint64_t FunctionType() override { return ServerFunctions::PostClientStats; }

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
		};
	}
}
