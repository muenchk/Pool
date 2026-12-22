#include "CommonLib/Network/Pool.h"
#include "CommonLib/LoadResolver.h"

namespace CommonLib
{
	namespace Network
	{
		std::string Pool::GetName()
		{
			return _name;
		}
		std::vector<Ref<OrganizationalUnit>> Pool::GetUnits()
		{
			return _members;
		}
		size_t Pool::GetDataSize()
		{
			size_t sz = OrganizationalUnit::GetDataSize()  // form stuff
			            + 4                                // version
			            + 8                                // size of _members
				;
			sz += Buffer::_sizeof(_name);
			sz += _members.size() * 8;

			return sz;
		}
		bool Pool::WriteData(Buffer::ArrayBuffer& buffer)
		{
			SAVE_WRITE_EXPR(OrganizationalUnit::WriteData(buffer));

			SAVE_WRITE(buffer, uint32_t, version);
			SAVE_WRITE(buffer, std::string, _name);
			SAVE_WRITE(buffer, size_t, _members.size());
			for (auto& member : _members) {
				if (member) {
					SAVE_WRITE(buffer, FormID, member->GetFormID());
				} else {
					SAVE_WRITE(buffer, FormID, 0);
				}
			}

			return true;
		}
		bool Pool::ReadData(Buffer::ArrayBuffer& buffer, LoadResolver* resolver)
		{
			if (_loadData == nullptr)
				_loadData = new LoadData;

			OrganizationalUnit::ReadData(buffer, resolver);

			uint32_t vers = buffer.Read<uint32_t>();
			switch (vers) {
			case 0x1:
				{
					_name = buffer.Read<std::string>();
					size_t sz = buffer.Read<size_t>();
					for (size_t i = 0; i < sz; i++) {
						_loadData->_memberIDs.push_back(buffer.Read<FormID>());
					}
				}
				break;
			default:
				logwarn("Unknown Pool version");
				return false;
			}

			return true;
		}
		void Pool::InitializeEarly(LoadResolver* resolver)
		{
		}
		void Pool::InitializeLate(LoadResolver* resolver)
		{
			if (_loadData) {
				for (auto& formid : _loadData->_memberIDs) {
					auto member = resolver->ResolveFormIDRaw(formid);
					if (member) {
						if (auto ptr = dynamic_pointer_cast<OrganizationalUnit>(member); ptr) {
							_members.push_back(ptr);
							continue;
						}
					}
					logcritical("Cannot find Pool member with formid: {}", formid);
				}
				delete _loadData;
				_loadData = nullptr;
			}
		}
		void Pool::Delete()
		{
			Clear();
		}
		void Pool::Clear()
		{
			_members.clear();
		}
		uint32_t Pool::GetType()
		{
			return FormType::Pool;
		}
		size_t Pool::Hash()
		{
			size_t hs = std::hash<std::string>{}(_name);
			for (auto& member : _members)
				hs = (hs * 31) ^ (member ? std::hash<FormID>{}(member->GetFormID()) : 0);

			hs = hs ^ (std::hash<size_t>{}(OrganizationalUnit::Hash()) << 1);
			return hs;
		}
		void Pool::CopyTo(ISerializable* other)
		{
			if (other) {
				OrganizationalUnit::CopyTo(other);
				if (auto pool = other->As<Pool>(); pool) {
					pool->_name = _name;
					pool->_members = _members;
				}
			}
		}
		bool Pool::HasMember(FormID formid)
		{
			for (auto& member : _members)
				if (member && member->GetFormID() == formid)
					return true;
			return false;
		}
		void Pool::SetName(std::string name)
		{
			_name = name;
			SetChanged();
		}
		ISerializable* PoolFactory::CreateForm(IData* data)
		{
			return new Pool();
		}
		PoolFactory* PoolFactory::GetSingleton()
		{
			static PoolFactory factory;
			return std::addressof(factory);
		}
	}
}
