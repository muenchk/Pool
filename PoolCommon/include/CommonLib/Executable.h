#pragma once


#include <list>
#include <string>
#include <filesystem>

#include "CommonLib/Serializable.h"

namespace CommonLib
{
	class Executable : public ISerializable
	{
	private:
		static const uint32_t version = 0x1;

	protected:
		std::list<std::string> _alternatives;
		bool _exists = false;
		std::filesystem::path _path = "";

		std::string _name;

		uint32_t _type;

		void Init();

	public:
		static const uint32_t kFormType = FormType::Executable;

		struct ApplicationType
		{
			enum ApplicationTypes
			{
				CMD,
				Script,
			};
		};

		virtual size_t GetDataSize();
		virtual bool WriteData(Buffer::ArrayBuffer& buffer);
		virtual bool ReadData(Buffer::ArrayBuffer& buffer, LoadResolver* resolver);
		virtual void InitializeEarly(LoadResolver* resolver);
		virtual void InitializeLate(LoadResolver* resolver);
		virtual void Delete();
		virtual void Clear();
		virtual uint32_t GetType() {
			return FormType::Executable;
		}
		virtual size_t Hash();
		virtual void CopyTo(ISerializable* other) override;

		Executable() {}
		Executable(std::string path);
		Executable(std::list<std::string> alternatives);
		virtual ~Executable() {}

		virtual bool Exists();
		virtual std::filesystem::path GetPath();

		virtual void SetName(std::string name);
		virtual std::string GetName() override;

		virtual void SetApplicationType(uint32_t type);
		virtual uint32_t GetApplicationType();
	};

	class ExecutableFactory : public ISerializableFactory
	{
	public:
		// Inherited via ISerializableFactory
		ISerializable* CreateForm(IData* data) override;

		static ExecutableFactory* GetSingleton();
	};
}
