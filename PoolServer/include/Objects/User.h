#pragma once

namespace ServerN
{
	class User : public CommonLib::ISerializable
	{
	private:
		std::string _name;
		std::string _fullname;
		

	public:
		// Inherited via ISerializable
		bool ReadData(CommonLib::Buffer::ArrayBuffer& buffer, CommonLib::LoadResolver* resolver) override;
		void InitializeEarly(CommonLib::LoadResolver* resolver) override;
		void InitializeLate(CommonLib::LoadResolver* resolver) override;
		void Delete() override;
		void Clear() override;
		uint32_t GetType() override;
		size_t Hash() override;
	};
}
