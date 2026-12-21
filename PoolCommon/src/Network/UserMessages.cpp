#include "CommonLib/Network/UserMessages.h"


namespace CommonLib
{
	namespace Network
	{
		const char* toString(UserResult r)
		{
			switch (r) {
			case UserResult::Ok: return "ok";
			case UserResult::InvalidCredentials: return "invalid user name or password";
			case UserResult::AdministratorLocalOnly: return "Administrator can only log in from the server machine";
			case UserResult::TemporarilyLocked: return "too many failed attempts, try again later";
			case UserResult::NotLoggedIn: return "not logged in";
			case UserResult::NotAllowed: return "not allowed";
			case UserResult::AlreadyExists: return "user already exists";
			case UserResult::InvalidArgument: return "invalid argument";
			case UserResult::NotFound: return "user not found";
			case UserResult::ServerError: return "server error";
			}
			return "unknown";
		}

		namespace Functions
		{
			namespace Client
			{
				size_t LoginRequest::GetDataSize()
				{
					return IMessage::GetDataSize() + 2 + Buffer::_sizeof(username) + Buffer::_sizeof(password);
				}
				bool LoginRequest::ReadData(Buffer::ArrayBuffer& buffer)
				{
					IMessage::ReadData(buffer);
					switch (buffer.Read<uint16_t>()) {
					case 0x1:
						username = buffer.Read<std::string>();
						password = buffer.Read<std::string>();
						return true;
					default:
						return false;
					}
				}
				bool LoginRequest::WriteData(Buffer::ArrayBuffer& buffer)
				{
					SAVE_WRITE_EXPR(IMessage::WriteData(buffer));
					SAVE_WRITE(buffer, uint16_t, version);
					SAVE_WRITE(buffer, std::string, username);
					SAVE_WRITE(buffer, std::string, password);
					return true;
				}

				size_t CreateUserRequest::GetDataSize()
				{
					return IMessage::GetDataSize() + 2 + Buffer::_sizeof(username) + Buffer::_sizeof(fullname) + Buffer::_sizeof(password) + 8;
				}
				bool CreateUserRequest::ReadData(Buffer::ArrayBuffer& buffer)
				{
					IMessage::ReadData(buffer);
					switch (buffer.Read<uint16_t>()) {
					case 0x1:
						username = buffer.Read<std::string>();
						fullname = buffer.Read<std::string>();
						password = buffer.Read<std::string>();
						permissions = buffer.Read<uint64_t>();
						return true;
					default:
						return false;
					}
				}
				bool CreateUserRequest::WriteData(Buffer::ArrayBuffer& buffer)
				{
					SAVE_WRITE_EXPR(IMessage::WriteData(buffer));
					SAVE_WRITE(buffer, uint16_t, version);
					SAVE_WRITE(buffer, std::string, username);
					SAVE_WRITE(buffer, std::string, fullname);
					SAVE_WRITE(buffer, std::string, password);
					SAVE_WRITE(buffer, uint64_t, permissions);
					return true;
				}

				size_t GrantPermissionsRequest::GetDataSize()
				{
					return IMessage::GetDataSize() + 2 + Buffer::_sizeof(username) + 8;
				}
				bool GrantPermissionsRequest::ReadData(Buffer::ArrayBuffer& buffer)
				{
					IMessage::ReadData(buffer);
					switch (buffer.Read<uint16_t>()) {
					case 0x1:
						username = buffer.Read<std::string>();
						permissions = buffer.Read<uint64_t>();
						return true;
					default:
						return false;
					}
				}
				bool GrantPermissionsRequest::WriteData(Buffer::ArrayBuffer& buffer)
				{
					SAVE_WRITE_EXPR(IMessage::WriteData(buffer));
					SAVE_WRITE(buffer, uint16_t, version);
					SAVE_WRITE(buffer, std::string, username);
					SAVE_WRITE(buffer, uint64_t, permissions);
					return true;
				}

				size_t DeleteUserRequest::GetDataSize()
				{
					return IMessage::GetDataSize() + 2 + Buffer::_sizeof(username);
				}
				bool DeleteUserRequest::ReadData(Buffer::ArrayBuffer& buffer)
				{
					IMessage::ReadData(buffer);
					switch (buffer.Read<uint16_t>()) {
					case 0x1:
						username = buffer.Read<std::string>();
						return true;
					default:
						return false;
					}
				}
				bool DeleteUserRequest::WriteData(Buffer::ArrayBuffer& buffer)
				{
					SAVE_WRITE_EXPR(IMessage::WriteData(buffer));
					SAVE_WRITE(buffer, uint16_t, version);
					SAVE_WRITE(buffer, std::string, username);
					return true;
				}

				size_t LogoutRequest::GetDataSize()
				{
					return IMessage::GetDataSize() + 2;
				}
				bool LogoutRequest::ReadData(Buffer::ArrayBuffer& buffer)
				{
					IMessage::ReadData(buffer);
					return buffer.Read<uint16_t>() == 0x1;
				}
				bool LogoutRequest::WriteData(Buffer::ArrayBuffer& buffer)
				{
					SAVE_WRITE_EXPR(IMessage::WriteData(buffer));
					SAVE_WRITE(buffer, uint16_t, version);
					return true;
				}

				size_t ListUsersRequest::GetDataSize()
				{
					return IMessage::GetDataSize() + 2;
				}
				bool ListUsersRequest::ReadData(Buffer::ArrayBuffer& buffer)
				{
					IMessage::ReadData(buffer);
					return buffer.Read<uint16_t>() == 0x1;
				}
				bool ListUsersRequest::WriteData(Buffer::ArrayBuffer& buffer)
				{
					SAVE_WRITE_EXPR(IMessage::WriteData(buffer));
					SAVE_WRITE(buffer, uint16_t, version);
					return true;
				}
			}

			namespace Server
			{
				namespace
				{
					// the lists come from the network: never trust a count
					constexpr uint32_t kMaxListEntries = 100000;
				}

				size_t ListUsersResponse::GetDataSize()
				{
					size_t size = IMessage::GetDataSize() + 2 + 2 + Buffer::_sizeof(message) + 4;
					for (auto& u : users)
						size += Buffer::_sizeof(u.name) + Buffer::_sizeof(u.fullname) + 8 + 1;
					return size;
				}
				bool ListUsersResponse::ReadData(Buffer::ArrayBuffer& buffer)
				{
					IMessage::ReadData(buffer);
					switch (buffer.Read<uint16_t>()) {
					case 0x1:
						{
							result = static_cast<UserResult>(buffer.Read<uint16_t>());
							message = buffer.Read<std::string>();
							const uint32_t count = buffer.Read<uint32_t>();
							if (count > kMaxListEntries)
								return false;
							users.clear();
							for (uint32_t i = 0; i < count; i++) {
								UserInfo u;
								u.name = buffer.Read<std::string>();
								u.fullname = buffer.Read<std::string>();
								u.permissions = buffer.Read<uint64_t>();
								u.isAdministrator = buffer.Read<uint8_t>() != 0;
								users.push_back(std::move(u));
							}
							return true;
						}
					default:
						return false;
					}
				}
				bool ListUsersResponse::WriteData(Buffer::ArrayBuffer& buffer)
				{
					SAVE_WRITE_EXPR(IMessage::WriteData(buffer));
					SAVE_WRITE(buffer, uint16_t, version);
					SAVE_WRITE(buffer, uint16_t, static_cast<uint16_t>(result));
					SAVE_WRITE(buffer, std::string, message);
					SAVE_WRITE(buffer, uint32_t, static_cast<uint32_t>(users.size()));
					for (auto& u : users) {
						SAVE_WRITE(buffer, std::string, u.name);
						SAVE_WRITE(buffer, std::string, u.fullname);
						SAVE_WRITE(buffer, uint64_t, u.permissions);
						SAVE_WRITE(buffer, uint8_t, static_cast<uint8_t>(u.isAdministrator ? 1 : 0));
					}
					return true;
				}
			}
		}
	}
}
