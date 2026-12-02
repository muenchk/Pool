#include "Data.h"
#include "Utility.h"

namespace CommonLib
{
	void Data::ReadFormAndRegister(Buffer::ArrayBuffer& buffer)
	{
		auto form = CreateForm(buffer);
		if (form) {
			RegisterForm(form);
		}
	}

	Buffer::ArrayBuffer& Data::CreateRecord(Ref<ISerializable> form)
	{
		size_t sz = 8  // size
		            + form->GetDataSize();
		Buffer::ArrayBuffer buffer(sz);
		buffer.Write<size_t>(sz);
		form->WriteData(buffer);

		return buffer;
	}

	std::string Data::GetSaveName()
	{
		std::string name = GetSaveNameOnly();

		if (_loadedSaveNumber > 0) {
			_priorSaves.push_back(_loadedSaveNumber);
		}
		_loadedSaveNumber = _saveNumber;
		_saveNumber++;
		return name;
	}

	std::string Data::GetSaveNameOnly()
	{
		return _settings->GetDataSettings()._saveFileName.string() + "_" + std::to_string(_saveNumber) + _settings->GetDataSettings()._saveExtension.string();
	}

	void Data::LoadIntern(std::filesystem::path path, std::shared_ptr<Settings> settings, bool ignorepriorsaves)
	{

	}

	Data::Data()
	{
	}

	void Data::Init()
	{
	}

	void Data::RegisterFormFactory(uint64_t formType, ISerializableFactory* factory)
	{
		loginfo("Registered form factory: {}", Utility::GetHex(formType));
		_formFactories.insert_or_assign(formType, factory);
	}

	void Data::RegisterFunctionFactory(uint64_t functionType, IFunctionFactory* factory)
	{
		loginfo("Registered callback factory: {}", Utility::GetHex(functionType));
		_functionFactories.insert_or_assign(functionType, factory);
	}

	Ref<ISerializable> Data::CreateForm(Buffer::ArrayBuffer& buffer)
	{
		try {
			uint64_t type = ISerializable::ReadType(buffer);

			auto form = MakeForm(type);

			if (!form) {
				logwarn("could not create form of type {}", type);
				return nullptr;
			}
			try {
				form->ReadData(buffer, lresolve);
			}
			catch (std::exception& e) {
				logwarn("An error occurred while reading a form of type: {}, error: {}", type, e.what());
				return nullptr;
			}
			return form;
		}
		catch (std::exception& e)
		{
			logwarn("An error occurred while reading a form: {}", e.what());
			return nullptr;
		}
	}

	std::shared_ptr<IFunction> Data::CreateFunction(uint64_t functionType)
	{
		if (_functionFactories.contains(functionType)) {
			return _functionFactories.at(functionType)->CreateFunction(this);
		}
		return nullptr;
	}

	std::shared_ptr<IFunction> Data::CreateFunction(Buffer::ArrayBuffer& buffer)
	{
		uint64_t type = buffer.Read<uint64_t>();
		auto ptr = CreateFunction(type);
		if (!ptr) {
			logwarn("Function factory missing for type: {}", type);
			return nullptr;
		}
		ptr->ReadData(buffer, lresolve);
		return ptr;
	}
}
