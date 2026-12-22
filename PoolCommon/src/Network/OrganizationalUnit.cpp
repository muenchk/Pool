#include "CommonLib/Network/OrganizationalUnit.h"

namespace CommonLib
{
	namespace Network
	{
		bool OrganizationalUnit::IsParentOU(Ref<OrganizationalUnit> ou)
		{
			if (!ou)
				return false;
			return ou->GetFormID() == _parentOU;
		}
		FormID OrganizationalUnit::GetParentOU()
		{
			return _parentOU;
		}
		void OrganizationalUnit::SetParentOU(Ref<OrganizationalUnit> ou)
		{
			if (!ou)
				return;
			_parentOU = ou->GetFormID();
		}
		void OrganizationalUnit::SetParentOU(FormID ou)
		{
			_parentOU = ou;
		}
		size_t OrganizationalUnit::GetDataSize()
		{
			size_t sz = ISerializable::GetDataSize()  // form stuff
			            + 4                           // version
			            + 8                           // _parentOU
				;
			return sz;
		}
		bool OrganizationalUnit::WriteData(Buffer::ArrayBuffer& buffer)
		{
			SAVE_WRITE_EXPR(ISerializable::WriteData(buffer));

			SAVE_WRITE(buffer, uint32_t, version);
			SAVE_WRITE(buffer, FormID, _parentOU);
			return true;
		}
		bool OrganizationalUnit::ReadData(Buffer::ArrayBuffer& buffer, LoadResolver* resolver)
		{
			ISerializable::ReadData(buffer, resolver);

			uint32_t vers = buffer.Read<uint32_t>();

			switch (vers)
			{
			case 0x1:
				_parentOU = buffer.Read<FormID>();
				return true;
			default:
				return false;
			}
		}
		size_t OrganizationalUnit::Hash()
		{
			size_t hs = std::hash<FormID>{}(_parentOU);
			return hs;
		}
		void OrganizationalUnit::CopyTo(ISerializable* other)
		{
			if (other) {
				ISerializable::CopyTo(other);
				if (auto ou = dynamic_cast<OrganizationalUnit*>(other); ou) {
					ou->_parentOU = _parentOU;
				}
			}
		}
	}
}
