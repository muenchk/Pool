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
			}
		}
	}
}
