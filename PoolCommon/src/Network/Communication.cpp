#include "CommonLib/Network/Communication.h"
#include "CommonLib/Network/UserMessages.h"
#include "CommonLib/Network/ServerMessages.h"
#include "CommonLib/Network/UnitMessages.h"
#include "CommonLib/Network/ServerManagementMessages.h"
#include "CommonLib/Network/FormMessages.h"
#include "CommonLib/Data.h"
#include "CommonLib/Utility.h"

#define RegisterFunction(object) \
	FunctionRegistry::RegisterIMessageFactory(object{}.messageType, object{}.FunctionType(), object::Create);

namespace CommonLib
{
	namespace Network
	{
		void RegisterCommonCommunicationFunctions(std::shared_ptr<IData> data)
		{
			//data->RegisterFunctionFactory(...);

			// Client 
			RegisterFunction(Functions::Client::ClientInfoRequest);
			RegisterFunction(Functions::Client::ClientInfoResponse);
			RegisterFunction(Functions::Client::ClientStatsRequest);
			RegisterFunction(Functions::Client::ClientStatsResponse);
			
			// Server
			RegisterFunction(Functions::Server::ClientInfoPost);
			RegisterFunction(Functions::Server::ClientStatsPost);

			// User management (UI client -> server and back)
			RegisterFunction(Functions::Client::LoginRequest);
			RegisterFunction(Functions::Client::CreateUserRequest);
			RegisterFunction(Functions::Client::GrantPermissionsRequest);
			RegisterFunction(Functions::Server::LoginResponse);
			RegisterFunction(Functions::Server::CreateUserResponse);
			RegisterFunction(Functions::Server::GrantPermissionsResponse);
			RegisterFunction(Functions::Client::DeleteUserRequest);
			RegisterFunction(Functions::Server::DeleteUserResponse);
			RegisterFunction(Functions::Client::ListUsersRequest);
			RegisterFunction(Functions::Server::ListUsersResponse);
			RegisterFunction(Functions::Client::OverviewRequest);
			RegisterFunction(Functions::Server::OverviewResponse);
			RegisterFunction(Functions::Client::LogoutRequest);
			RegisterFunction(Functions::Server::LogoutResponse);
			RegisterFunction(Functions::Client::ListUnitsRequest);
			RegisterFunction(Functions::Server::ListUnitsResponse);
			RegisterFunction(Functions::Client::CreatePoolRequest);
			RegisterFunction(Functions::Server::CreatePoolResponse);
			RegisterFunction(Functions::Client::RenamePoolRequest);
			RegisterFunction(Functions::Server::RenamePoolResponse);
			RegisterFunction(Functions::Client::DeletePoolRequest);
			RegisterFunction(Functions::Server::DeletePoolResponse);
			RegisterFunction(Functions::Client::MoveUnitRequest);
			RegisterFunction(Functions::Server::MoveUnitResponse);
			RegisterFunction(Functions::Client::RequestFormRequest);
			RegisterFunction(Functions::Server::RequestFormResponse);
			RegisterFunction(Functions::Client::ShutdownServerRequest);
			RegisterFunction(Functions::Server::ShutdownServerResponse);
			RegisterFunction(Functions::Client::RestartServerRequest);
			RegisterFunction(Functions::Server::RestartServerResponse);
			RegisterFunction(Functions::Client::UpdateServerRequest);
			RegisterFunction(Functions::Server::UpdateServerResponse);
			RegisterFunction(Functions::Client::SaveServerRequest);
			RegisterFunction(Functions::Server::SaveServerResponse);
			RegisterFunction(Functions::Client::BackupServerRequest);
			RegisterFunction(Functions::Server::BackupServerResponse);
		}


		namespace Functions
		{
			size_t IMessage::GetDataSize()
			{
				return 4    // version
				       + 8  // function type
				       + 2  // message type (request vs. post)
				       + 8  // correspondence id
					;
			}
			bool IMessage::ReadData(Buffer::ArrayBuffer& buffer)
			{
				uint16_t vers = buffer.Read<uint16_t>();
				switch (vers)
				{
				case 0x1:
					correspondenceID = buffer.Read<uint64_t>();
					return true;
				default:
					return false;
				}
			}
			bool IMessage::WriteData(Buffer::ArrayBuffer& buffer)
			{
				SAVE_WRITE(buffer, uint64_t, FunctionType());
				SAVE_WRITE(buffer, uint16_t, (uint16_t)messageType);
				SAVE_WRITE(buffer, uint16_t, version);
				SAVE_WRITE(buffer, uint64_t, correspondenceID);

				return true;
			}

			namespace Client
			{

				size_t ClientInfoResponse::GetDataSize()
				{
					return IMessage::GetDataSize()        // base size
					       + 2                            // version
					       + limits.GetDataSize() // system limits
						;
				}

				bool ClientInfoResponse::ReadData(Buffer::ArrayBuffer& buffer)
				{
					IMessage::ReadData(buffer);

					uint16_t vers = buffer.Read<uint16_t>();
					switch (vers) {
					case 0x1:
						limits.ReadData(buffer);
						return true;
					default:
						return false;
					}
				}

				bool ClientInfoResponse::WriteData(Buffer::ArrayBuffer& buffer)
				{
					SAVE_WRITE_EXPR(IMessage::WriteData(buffer));
					SAVE_WRITE(buffer, uint16_t, version);
					SAVE_WRITE_EXPR(limits.WriteData(buffer));
					return true;
				}

				size_t ClientStatsResponse::GetDataSize()
				{
					// ensure that we fail here if we inadvertandly changed the class without making changes here
					static_assert(sizeof(Utility::SystemUsage) == 56);
					return IMessage::GetDataSize()         // base size
					       + 1                             // couldRetrieve
					       + sizeof(Utility::SystemUsage)  // system usage
						;
				}

				bool ClientStatsResponse::ReadData(Buffer::ArrayBuffer& buffer)
				{
					IMessage::ReadData(buffer);

					uint16_t vers = buffer.Read<uint16_t>();
					switch (vers) {
					case 0x1:
						usage = buffer.Read<Utility::SystemUsage>();
						couldRetrieveValues = buffer.Read<bool>();
						return true;
					default:
						return false;
					}
				}

				bool ClientStatsResponse::WriteData(Buffer::ArrayBuffer& buffer)
				{
					SAVE_WRITE_EXPR(IMessage::WriteData(buffer));
					SAVE_WRITE(buffer, uint16_t, version);
					SAVE_WRITE(buffer, Utility::SystemUsage, usage);
					SAVE_WRITE(buffer, bool, couldRetrieveValues);
					return true;
				}

			}

			namespace Server
			{

			}
		}
		Functions::IMessage* FunctionRegistry::CreateMessage(Buffer::ArrayBuffer& buffer)
		{
			uint64_t functiontype = buffer.Read<uint64_t>();
			Functions::MessageType messagetype = (Functions::MessageType)buffer.Read<uint16_t>();

			Functions::IMessage* func = nullptr;
			switch (messagetype) {
			case Functions::MessageType::Post:
				if (auto itr = _posts.find(functiontype); itr != _posts.end())
				{
					func = itr->second();
					func->ReadData(buffer);
					return func;
				} else {
					logwarn("Trying to create IMessage for POST message and unknown function type: {}", Utility::GetHex(functiontype));
					if (func)
						delete func;
					return nullptr;
				}
				break;
			case Functions::MessageType::Request:
				if (auto itr = _requests.find(functiontype); itr != _requests.end()) {
					func = itr->second();
					func->ReadData(buffer);
					return func;
				} else {
					logwarn("Trying to create IMessage for REQUEST message and unknown function type: {}", Utility::GetHex(functiontype));
					if (func)
						delete func;
					return nullptr;
				}
				break;
			case Functions::MessageType::Response:
				if (auto itr = _responses.find(functiontype); itr != _responses.end()) {
					func = itr->second();
					func->ReadData(buffer);
					return func;
				} else {
					logwarn("Trying to create IMessage for RESPONSE message and unknown function type: {}", Utility::GetHex(functiontype));
					if (func)
						delete func;
					return nullptr;
				}
				break;
			default:
				logwarn("Trying to create IMessage of unknown message type");
				return nullptr;
			}
		}
		void FunctionRegistry::RegisterIMessageFactory(Functions::MessageType messageType, uint64_t functionType, std::function<Functions::IMessage*()> create)
		{
			switch (messageType) {
			case Functions::MessageType::Post:
				_posts.insert_or_assign(functionType, create);
				break;
			case Functions::MessageType::Request:
				_requests.insert_or_assign(functionType, create);
				break;
			case Functions::MessageType::Response:
				_responses.insert_or_assign(functionType, create);
				break;
			}
		}
		ICommunication::ClientCommInfo::~ClientCommInfo()
		{
			for (auto& [id, corr] : _correspondenceMap) {
				delete corr;
			}
			_correspondenceMap.clear();
		}
		uint64_t ICommunication::ClientCommInfo::GetCorrespondenceID(ICorrespondence* corr)
		{
			uint64_t id = 0;
			{
				Spinlock guard(_nextCorrespondenceIDLock);
				id = _nextCorrespondenceID++;
			}
			if (corr != nullptr) {
				Spinlock guard(_correspondenceMapLock);
				if (auto itr = _correspondenceMap.find(id); itr != _correspondenceMap.end()) {
					delete itr->second;
					logcritical("Reused Correspondence id for client {}", Utility::GetHex(_clientID));
				}
				_correspondenceMap.insert_or_assign(id, corr);
			}
			return id;
		}
		ICommunication::ICorrespondence* ICommunication::ClientCommInfo::GetCorrespondence(uint64_t id)
		{
			Spinlock guard(_correspondenceMapLock);
			if (auto itr = _correspondenceMap.find(id); itr != _correspondenceMap.end()) {
				return itr->second;
			} else {
				return nullptr;
			}
		}
		void ICommunication::ClientCommInfo::DeleteCorrespondence(uint64_t id)
		{
			Spinlock guard(_correspondenceMapLock);
			if (auto itr = _correspondenceMap.find(id); itr != _correspondenceMap.end()) {
				delete itr->second;
				_correspondenceMap.erase(itr);
			}
		}
		ICommunication::ICorrespondence* ICommunication::ClientCommInfo::TakeCorrespondence(uint64_t id, const std::function<bool(ICorrespondence*)>& accept)
		{
			Spinlock guard(_correspondenceMapLock);
			auto itr = _correspondenceMap.find(id);
			if (itr == _correspondenceMap.end())
				return nullptr;
			if (accept && !accept(itr->second))
				return nullptr;
			ICorrespondence* corr = itr->second;
			_correspondenceMap.erase(itr);
			return corr;
		}
		void ICommunication::ClientCommInfo::Clear()
		{
			Spinlock guard(_correspondenceMapLock);
			for (auto& [id, corr] : _correspondenceMap)
				delete corr;
			_correspondenceMap.clear();
		}
	}
}
