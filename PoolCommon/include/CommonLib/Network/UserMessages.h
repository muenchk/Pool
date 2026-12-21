/*
* Messages used by the UI client to log in, log out and manage user accounts on the server.
* Only UI clients (enrolled with role "client") may send them; agents never do.
* (Server status messages live in ServerMessages.h.)
*/

#pragma once

#include "CommonLib/Network/Communication.h"

#include <vector>

namespace CommonLib
{
	namespace Network
	{
		/// <summary>
		/// Outcome of a user management request
		/// </summary>
		enum class UserResult : uint16_t
		{
			Ok = 0,
			/// <summary>
			/// unknown user or wrong password (deliberately not distinguished)
			/// </summary>
			InvalidCredentials = 1,
			/// <summary>
			/// the Administrator account can only log in from the machine the server runs on
			AdministratorLocalOnly = 2,
			/// <summary>
			/// too many failed attempts: wait before trying again
			TemporarilyLocked = 3,
			NotLoggedIn = 4,
			/// <summary>
			/// the logged in user lacks a permission needed for this request
			/// </summary>
			NotAllowed = 5,
			AlreadyExists = 6,
			InvalidArgument = 7,
			NotFound = 8,
			/// <summary>
			/// the server could not store the change
			/// </summary>
			ServerError = 9,
		};

		const char* toString(UserResult r);

		/// <summary>
		/// Limits enforced by the server (and checked by clients before sending)
		/// </summary>
		struct UserLimits
		{
			static constexpr size_t kMaxNameLength = 32;
			static constexpr size_t kMaxFullNameLength = 128;
			static constexpr size_t kMinPasswordLength = 8;
			static constexpr size_t kMaxPasswordLength = 128;
		};

		namespace Functions
		{
			namespace Client
			{
				/// <summary>
				/// Log in as a user. Valid for the lifetime of the connection.
				/// </summary>
				class LoginRequest : public IMessage
				{
					static const uint16_t version = 0x1;
				public:
					std::string username;
					std::string password;

					LoginRequest() { messageType = MessageType::Request; }
					uint64_t FunctionType() override { return ServerFunctions::Login; }
					size_t GetDataSize() override;
					bool ReadData(Buffer::ArrayBuffer& buffer) override;
					bool WriteData(Buffer::ArrayBuffer& buffer) override;
					static IMessage* Create() { return new LoginRequest; }
				};

				/// <summary>
				/// Create a new user account (requires the CreateNewUser permission).
				/// [permissions] are granted on top of the default ones; granting needs GrantUserPermissions
				/// and only permissions the requester has; GrantUserPermissions itself can only be granted by "Administrator".
				/// </summary>
				class CreateUserRequest : public IMessage
				{
					static const uint16_t version = 0x1;
				public:
					std::string username;
					std::string fullname;
					std::string password;
					uint64_t permissions = 0;

					CreateUserRequest() { messageType = MessageType::Request; }
					uint64_t FunctionType() override { return ServerFunctions::CreateUser; }
					size_t GetDataSize() override;
					bool ReadData(Buffer::ArrayBuffer& buffer) override;
					bool WriteData(Buffer::ArrayBuffer& buffer) override;
					static IMessage* Create() { return new CreateUserRequest; }
				};

				/// <summary>
				/// Grant additional permissions to an existing user (same rules as when creating).
				/// </summary>
				class GrantPermissionsRequest : public IMessage
				{
					static const uint16_t version = 0x1;
				public:
					std::string username;
					uint64_t permissions = 0;

					GrantPermissionsRequest() { messageType = MessageType::Request; }
					uint64_t FunctionType() override { return ServerFunctions::GrantPermissions; }
					size_t GetDataSize() override;
					bool ReadData(Buffer::ArrayBuffer& buffer) override;
					bool WriteData(Buffer::ArrayBuffer& buffer) override;
					static IMessage* Create() { return new GrantPermissionsRequest; }
				};

				/// <summary>
				/// Delete a user account (requires the DeleteUser permission; never the Administrator, never oneself;
				/// deleting an admin (GrantUserPermissions) is reserved for the Administrator).
				/// </summary>
				class DeleteUserRequest : public IMessage
				{
					static const uint16_t version = 0x1;
				public:
					std::string username;

					DeleteUserRequest() { messageType = MessageType::Request; }
					uint64_t FunctionType() override { return ServerFunctions::DeleteUser; }
					size_t GetDataSize() override;
					bool ReadData(Buffer::ArrayBuffer& buffer) override;
					bool WriteData(Buffer::ArrayBuffer& buffer) override;
					static IMessage* Create() { return new DeleteUserRequest; }
				};

				/// <summary>
				/// End the login of this connection. The connection stays up; a new login is needed afterwards.
				/// </summary>
				class LogoutRequest : public IMessage
				{
					static const uint16_t version = 0x1;
				public:
					LogoutRequest() { messageType = MessageType::Request; }
					uint64_t FunctionType() override { return ServerFunctions::Logout; }
					size_t GetDataSize() override;
					bool ReadData(Buffer::ArrayBuffer& buffer) override;
					bool WriteData(Buffer::ArrayBuffer& buffer) override;
					static IMessage* Create() { return new LogoutRequest; }
				};

				/// <summary>
				/// Ask for the list of user accounts (needs one of the user management permissions).
				/// </summary>
				class ListUsersRequest : public IMessage
				{
					static const uint16_t version = 0x1;
				public:
					ListUsersRequest() { messageType = MessageType::Request; }
					uint64_t FunctionType() override { return ServerFunctions::ListUsers; }
					size_t GetDataSize() override;
					bool ReadData(Buffer::ArrayBuffer& buffer) override;
					bool WriteData(Buffer::ArrayBuffer& buffer) override;
					static IMessage* Create() { return new ListUsersRequest; }
				};
			}

			namespace Server
			{
				/// <summary>
				/// Answer to a user management request. [permissions] are the effective permissions of the
				/// logged in user (login) or of the affected user (create / grant).
				/// </summary>
				template <uint64_t Function>
				class UserResponse : public IMessage
				{
					static const uint16_t version = 0x1;
				public:
					UserResult result = UserResult::ServerError;
					uint64_t permissions = 0;
					std::string message;

					UserResponse() { messageType = MessageType::Response; }
					uint64_t FunctionType() override { return Function; }
					size_t GetDataSize() override
					{
						return IMessage::GetDataSize() + 2 + 2 + 8 + Buffer::_sizeof(message);
					}
					bool ReadData(Buffer::ArrayBuffer& buffer) override
					{
						IMessage::ReadData(buffer);
						switch (buffer.Read<uint16_t>()) {
						case 0x1:
							result = static_cast<UserResult>(buffer.Read<uint16_t>());
							permissions = buffer.Read<uint64_t>();
							message = buffer.Read<std::string>();
							return true;
						default:
							return false;
						}
					}
					bool WriteData(Buffer::ArrayBuffer& buffer) override
					{
						SAVE_WRITE_EXPR(IMessage::WriteData(buffer));
						SAVE_WRITE(buffer, uint16_t, version);
						SAVE_WRITE(buffer, uint16_t, static_cast<uint16_t>(result));
						SAVE_WRITE(buffer, uint64_t, permissions);
						SAVE_WRITE(buffer, std::string, message);
						return true;
					}
					static IMessage* Create() { return new UserResponse; }
				};

				using LoginResponse = UserResponse<ServerFunctions::Login>;
				using CreateUserResponse = UserResponse<ServerFunctions::CreateUser>;
				using GrantPermissionsResponse = UserResponse<ServerFunctions::GrantPermissions>;
				using DeleteUserResponse = UserResponse<ServerFunctions::DeleteUser>;
				using LogoutResponse = UserResponse<ServerFunctions::Logout>;

				struct UserInfo
				{
					std::string name;
					std::string fullname;
					uint64_t permissions = 0;
					bool isAdministrator = false;
				};

				class ListUsersResponse : public IMessage
				{
					static const uint16_t version = 0x1;
				public:
					UserResult result = UserResult::ServerError;
					std::string message;
					std::vector<UserInfo> users;

					ListUsersResponse() { messageType = MessageType::Response; }
					uint64_t FunctionType() override { return ServerFunctions::ListUsers; }
					size_t GetDataSize() override;
					bool ReadData(Buffer::ArrayBuffer& buffer) override;
					bool WriteData(Buffer::ArrayBuffer& buffer) override;
					static IMessage* Create() { return new ListUsersResponse; }
				};
			}
		}
	}
}
