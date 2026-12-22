#include "CommonLib/Network/Computer.h"

#include "CommonLib/Utility.h"

namespace CommonLib
{
	namespace Network
	{
		std::string MacAddress::string()
		{
			return Utility::GetHex(addr[0]) + "::" +
			       Utility::GetHex(addr[1]) + "::" +
			       Utility::GetHex(addr[2]) + "::" +
			       Utility::GetHex(addr[3]) + "::" +
			       Utility::GetHex(addr[4]) + "::" +
			       Utility::GetHex(addr[5]);
		}

		std::string IPAddress::string()
		{
			return std::to_string(addr[0]) + "." +
			       std::to_string(addr[1]) + "." +
			       std::to_string(addr[2]) + "." +
			       std::to_string(addr[3]);
		}


		size_t Computer::GetDataSize()
		{
			size_t sz = OrganizationalUnit::GetDataSize()  // form stuff
			            + 4                           // version
			            + 4                           // computer type
			            + 4                           // os type
			            + 6 + 8                       // mac address
			            + 4 + 8                       // ip address
			            + 8                           // identity
			            + 8                           // oldidentity
				;
			sz += Buffer::_sizeof(_name);
			sz += Buffer::_sizeof(_os);

			return sz;
		}

		bool Computer::WriteData(Buffer::ArrayBuffer& buffer)
		{
			SAVE_WRITE_EXPR(OrganizationalUnit::WriteData(buffer));

			SAVE_WRITE(buffer, uint32_t, version);
			SAVE_WRITE(buffer, uint32_t, (uint32_t)_computerType);
			SAVE_WRITE(buffer, uint32_t, (uint32_t)_osType);
			SAVE_WRITE_BUFFER(buffer, _ip.addr, 4);
			SAVE_WRITE_BUFFER(buffer, _mac.addr, 6);
			SAVE_WRITE(buffer, std::string, _name);
			SAVE_WRITE(buffer, std::string, _os);
			SAVE_WRITE(buffer, uint64_t, _oldidentity);
			SAVE_WRITE(buffer, uint64_t, _identity);

			return true;
		}

		bool Computer::ReadData(Buffer::ArrayBuffer& buffer, LoadResolver* resolver)
		{
			OrganizationalUnit::ReadData(buffer, resolver);

			uint32_t vers = buffer.Read<uint32_t>();
			switch (vers) {
			case 0x1:
				{
					_computerType = (ComputerType)buffer.Read<uint32_t>();
					_osType = (OSType)buffer.Read<uint32_t>();
					buffer.Read(_ip.addr, 4);
					buffer.Read(_mac.addr, 6);
					_name = buffer.Read<std::string>();
					_os = buffer.Read<std::string>();
					_oldidentity = buffer.Read<uint64_t>();
					_identity = buffer.Read<uint64_t>();
				}
				return true;
			default:
				return false;
			}
		}

		void Computer::InitializeEarly(LoadResolver* resolver)
		{
			// nothing to do
		}

		void Computer::InitializeLate(LoadResolver* resolver)
		{
			// nothing to do
		}

		void Computer::Delete()
		{
			Clear();
		}

		bool Computer::CanDelete()
		{
			return true;
		}

		void Computer::Clear()
		{
			// nothing to do really
		}

		uint32_t Computer::GetType()
		{
			return FormType::Computer;
		}

		void Computer::CopyTo(ISerializable* other)
		{
			if (other) {
				OrganizationalUnit::CopyTo(other);
				if (auto comp = other->As<Computer>(); comp) {
					comp->_computerType = _computerType;
					comp->_osType = _osType;
					comp->_name = _name;
					comp->_os = _os;
					comp->_ip = _ip;
					comp->_mac = _mac;
				}
				other->SetChanged();
			}
		}

		std::string Computer::GetName()
		{
			return _name;
		}

		void Computer::SetName(std::string name)
		{
			SetChanged();
			_name = name;
		}

		IPAddress Computer::GetIPAddress()
		{
			return _ip;
		}

		void Computer::SetIPAddress(IPAddress ip)
		{
			SetChanged();
			_ip = ip;
		}
		
		MacAddress Computer::GetMacAddresss()
		{
			return _mac;
		}

		void Computer::SetMacAddress(MacAddress mac)
		{
			SetChanged();
			_mac = mac;
		}

		ComputerType Computer::GetComputerType()
		{
			return _computerType;
		}

		void Computer::SetComputerType(ComputerType type)
		{
			SetChanged();
			_computerType = type;
		} 

		std::string Computer::GetOS()
		{
			return _os;
		}

		void Computer::SetOS(std::string os)
		{
			SetChanged();
			_os = os;
		}

		OSType Computer::GetOSType()
		{
			return _osType;
		}

		void Computer::SetOSType(OSType type)
		{
			SetChanged();
			_osType = type;
		}

		uint64_t Computer::GetIdentity()
		{
			return _identity;
		}

		void Computer::SetIdentity(int64_t identity)
		{
			SetChanged();
			_oldidentity = _identity;
			_identity = identity;
		}

		uint64_t Computer::GetOldIdentity()
		{
			return _oldidentity;
		}

		std::vector<Ref<OrganizationalUnit>> Computer::GetUnits()
		{
			return std::vector<Ref<OrganizationalUnit>>{ this };
		}

		size_t Computer::Hash()
		{
			size_t hs = std::hash<ComputerType>{}(_computerType);
			hs = hs ^ (std::hash<OSType>{}(_osType) << 1);
			hs = hs ^ (std::hash<std::string>{}(_name) << 1);
			hs = hs ^ (std::hash<std::string>{}(_os) << 1);
			hs = hs ^ (std::hash<std::string>{}(_ip.string()) << 1);
			hs = hs ^ (std::hash<std::string>{}(_mac.string()) << 1);
			hs = hs ^ (std::hash<uint64_t>{}(_oldidentity) << 1);
			hs = hs ^ (std::hash<uint64_t>{}(_identity) << 1);

			hs = hs ^ (std::hash<size_t>{}(OrganizationalUnit::Hash()) << 1);

			return hs;
		}

		ISerializable* ComputerFactory::CreateForm(IData* data)
		{
			return new Computer();
		}
		ComputerFactory* ComputerFactory::GetSingleton()
		{
			static ComputerFactory factory;
			return std::addressof(factory);
		}
	}
}
