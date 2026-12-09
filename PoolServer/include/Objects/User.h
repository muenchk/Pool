#pragma once

#include "Definitions.h"

namespace ServerN
{
	class User : public CommonLib::ISerializable
	{
		static const uint32_t version = 0x1;

	private:
		std::string _name;
		std::string _fullname;
		
		CommonLib::Cryptography::IHash* _passwordHash = nullptr;

	public:
		static const uint32_t kFormType = CommonLib::FormTypeAdditional::User;
		// Inherited via ISerializable
		virtual bool ReadData(CommonLib::Buffer::ArrayBuffer& buffer, CommonLib::LoadResolver* resolver) override;
		virtual void InitializeEarly(CommonLib::LoadResolver* resolver) override;
		virtual void InitializeLate(CommonLib::LoadResolver* resolver) override;
		virtual void Delete() override;
		virtual void Clear() override;
		virtual uint32_t GetType() override;
		virtual size_t Hash() override;
		virtual void CopyTo(ISerializable* other) override;

		bool Authenticate(std::string password);
		bool ChangePassword(std::string oldpassword, std::string newpassword);
		bool ChangePassword(std::string newpassword);

		std::string GetName();
		void SetName(std::string name);

		std::string GetFullName();
		void SetFullName(std::string fullname);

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
