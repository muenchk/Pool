#pragma once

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
		// Inherited via ISerializable
		bool ReadData(CommonLib::Buffer::ArrayBuffer& buffer, CommonLib::LoadResolver* resolver) override;
		void InitializeEarly(CommonLib::LoadResolver* resolver) override;
		void InitializeLate(CommonLib::LoadResolver* resolver) override;
		void Delete() override;
		void Clear() override;
		uint32_t GetType() override;
		size_t Hash() override;

		bool Authenticate(std::string password);
		bool ChangePassword(std::string oldpassword, std::string newpassword);
		bool ChangePassword(std::string newpassword);

		std::string GetName();
		void SetName(std::string name);

		std::string GetFullName();
		void SetFullName(std::string fullname);
	};
}
