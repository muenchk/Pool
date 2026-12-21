#pragma once

#include "Definitions.h"

namespace ServerN
{
	/// <summary>
	/// A user account, stored in the server's save data.
	/// Passwords are never stored: only a salted PBKDF2-HMAC-SHA512 hash.
	/// The object itself does no locking and no authorization: UserManager serializes access and
	/// decides who may do what.
	/// </summary>
	class User : public CommonLib::ISerializable
	{
		static const uint32_t version = 0x1;

		static constexpr uint32_t kHashIterations = 600000;
		static constexpr size_t kSaltLength = 16;
		static constexpr size_t kHashLength = 32;

	private:
		std::string _name;
		std::string _fullname;

		uint64_t _permissions = CommonLib::UserPermissions::kDefault;
		/// <summary>
		/// the built-in "Administrator" account (name alone is not what identifies it)
		/// </summary>
		bool _defaultAdministrator = false;

		uint32_t _iterations = 0;
		std::string _salt;
		std::string _hash;

		static std::string DeriveHash(const std::string& password, const std::string& salt, uint32_t iterations);

	public:
		static const uint32_t kFormType = CommonLib::FormTypeAdditional::User;
		// Inherited via ISerializable
		virtual size_t GetDataSize() override;
		virtual bool WriteData(CommonLib::Buffer::ArrayBuffer& buffer) override;
		virtual bool ReadData(CommonLib::Buffer::ArrayBuffer& buffer, CommonLib::LoadResolver* resolver) override;
		virtual void InitializeEarly(CommonLib::LoadResolver* resolver) override;
		virtual void InitializeLate(CommonLib::LoadResolver* resolver) override;
		virtual void Delete() override;
		virtual void Clear() override;
		virtual uint32_t GetType() override;
		virtual size_t Hash() override;
		virtual void CopyTo(ISerializable* other) override;
		virtual std::string GetName() override;

		/// <summary>
		/// Checks the password (constant time). A user without a password hash never authenticates.
		/// </summary>
		bool Authenticate(const std::string& password);
		bool ChangePassword(const std::string& oldpassword, const std::string& newpassword);
		/// <summary>
		/// Sets a new password with a fresh salt, without knowing the old one (administrative reset / account creation)
		/// </summary>
		bool ChangePassword(const std::string& newpassword);
		/// <summary>
		/// Spends the time a real password check would take. Used for unknown user names so that response time
		/// does not reveal whether an account exists.
		/// </summary>
		static void BurnPasswordCheckTime(const std::string& password);

		void SetName(std::string name);
		void SetFullName(std::string fullname);
		std::string GetFullName();

		uint64_t GetPermissions() const { return _permissions; }
		void SetPermissions(uint64_t permissions) { _permissions = permissions; }
		/// <summary>
		/// Whether the user has all of [permission]. "Root" implies every permission.
		/// </summary>
		bool HasPermission(uint64_t permission) const;
		void AddPermissions(uint64_t permissions) { _permissions |= permissions; }

		bool IsDefaultAdministrator() const { return _defaultAdministrator; }
		void SetDefaultAdministrator(bool value) { _defaultAdministrator = value; }

		virtual ~User();
	};

	class UserFactory : public CommonLib::ISerializableFactory
	{
	public:
		// Inherited via ISerializableFactory
		CommonLib::ISerializable* CreateForm(CommonLib::IData* data) override;

		static UserFactory* GetSingleton();
	};
}
