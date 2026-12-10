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
			};
		};

		namespace Functions
		{
			static const uint16_t version = 0x1;

			enum class MessageType : unsigned char
			{
				Request = 1,
				Post = 1,
			};

			class IRequestParameter 
			{
				virtual uint64_t FunctionType() = 0;
				virtual size_t GetDataSize();
				virtual bool ReadData(Buffer::ArrayBuffer& buffer);
				virtual bool WriteData(Buffer::ArrayBuffer& buffer);
			};

			class IResponseContent
			{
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
				class ClientInfoRequest : public IRequestParameter
				{
					// Inherited via IRequestParameter
					virtual uint64_t FunctionType() override { return ClientFunctions::RequestClientInfo; }
				};

				class ClientInfoResponse : public IResponseContent
				{
				public:
					std::string os = "";
					std::string systemName = "";

					uint64_t maxmemory = 0;

					// Inherited via IResponseContent
					virtual uint64_t FunctionType() override { return ClientFunctions::RequestClientInfo; }

					virtual bool ReadData(Buffer::ArrayBuffer& buffer) override;
					virtual bool WriteData(Buffer::ArrayBuffer& buffer) override;
				};

				class ClientStatusRequest : public IRequestParameter
				{
					// Inherited via IResponseContent
					virtual uint64_t FunctionType() override { return ClientFunctions::RequestClientStats; }
				};

				class ClientStatusResponse : public IResponseContent
				{
				public:
					uint64_t usedMemory = 0;
					float cpuLoad = 0;
					float gpuLoad = 0;

					// Inherited via IResponseContent
					virtual uint64_t FunctionType() override { return ClientFunctions::RequestClientStats; }
				};
			}

			namespace Server
			{
				class ClientInfoPost : public Client::ClientInfoResponse
				{
					// Inherited via IResponseContent
					virtual uint64_t FunctionType() override { return ServerFunctions::PostClientInfo; }
				};
				class ClientStatsPost : public  Client::ClientStatusRequest
				{
					// Inherited via IResponseContent
					virtual uint64_t FunctionType() override { return ServerFunctions::PostClientStats; }

				};
			}
		}

		void RegisterCommonCommunicationFunctions(std::shared_ptr<IData> data);

		class FuncionRegistry
		{
		private:
			std::unordered_map < uint64_t,
		};
	}
}
