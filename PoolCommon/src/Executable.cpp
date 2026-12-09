#include "CommonLib/Executable.h"

namespace CommonLib
{
	void Executable::Init()
	{
		for (auto& str : _alternatives)
		{
			std::filesystem::path path = str;
			path = std::filesystem::absolute(path);
			if (std::filesystem::exists(path)) {
				_path = path;
				_exists = true;
				break;
			}
		}
		_path = "";
		_exists = false;
	}

	size_t CommonLib::Executable::GetDataSize()
	{
		size_t sz = ISerializable::GetDataSize()  // form stuff
		            + 4                           // version
		            + 8                           // size of alernatives
			;

		for (auto& alt : _alternatives)
			sz += Buffer::_sizeof(alt);
		
		return sz;
	}

	bool CommonLib::Executable::WriteData(Buffer::ArrayBuffer& buffer)
	{
		SAVE_WRITE_EXPR(ISerializable::WriteData(buffer));

		SAVE_WRITE(buffer, uint32_t, version);
		SAVE_WRITE(buffer, size_t, _alternatives.size());
		for (auto& alt : _alternatives)
		{
			SAVE_WRITE(buffer, std::string, alt);
		}

		return true;
	}

	bool CommonLib::Executable::ReadData(Buffer::ArrayBuffer& buffer, LoadResolver* resolver)
	{
		ISerializable::ReadData(buffer, resolver);

		uint32_t vers = buffer.Read<uint32_t>();

		switch (vers) {
		case 0x1:
			{
				size_t sz = buffer.Read<size_t>();
				for (size_t i = 0; i < sz; i++) {
					_alternatives.push_back(buffer.Read<std::string>());
				}
				// find actual path on machine
				Init();
			}
			return true;

		default:
			return false;
		}
	}
	void Executable::InitializeEarly(LoadResolver* resolver)
	{
	}
	void Executable::InitializeLate(LoadResolver* resolver)
	{
	}
	void Executable::Delete()
	{
		Clear();
	}
	void Executable::Clear()
	{
		_exists = false;
		_path = "";
		_alternatives.clear();
	}
	size_t Executable::Hash()
	{
		// _name
		size_t hs = std::hash<std::string>{}(_name);
		// _type
		hs = hs ^ (std::hash<uint32_t>{}(_type) << 1);
		// _alternatives
		for (auto& alt : _alternatives)
			hs = hs ^ (std::hash<std::string>{}(alt) << 1);

		return hs;
	}

	void Executable::CopyTo(ISerializable* other)
	{
		if (other) {
			ISerializable::CopyTo(other);

			if (auto exec = other->As<Executable>(); exec) {
				exec->_alternatives = _alternatives;
				exec->_exists = _exists;
				exec->_path = _path;
				exec->_name = _name;
				exec->_type = _type;
			}
		}
	}

	Executable::Executable(std::string path)
	{
		_alternatives = { path };
		Init();
	}

	Executable::Executable(std::list<std::string> alternatives)
	{
		_alternatives = alternatives;
	}

	bool Executable::Exists()
	{
		return _exists;
	}

	std::filesystem::path Executable::GetPath()
	{
		return _path;
	}

	void Executable::SetName(std::string name)
	{
		_name = name;
	}

	std::string Executable::GetName()
	{
		return _name;
	}

	void Executable::SetApplicationType(uint32_t type)
	{
		_type = type;
	}

	uint32_t Executable::GetApplicationType()
	{
		return _type;
	}

	ISerializable* ExecutableFactory::CreateForm(IData* data)
	{
		return new Executable();
	}
	ExecutableFactory* ExecutableFactory::GetSingleton()
	{
		static ExecutableFactory factory;
		return std::addressof(factory);
	}
}
