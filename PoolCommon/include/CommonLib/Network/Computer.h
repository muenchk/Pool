#pragma once 

#include "CommonLib/Serializable.h"
#include "CommonLib/BufferOperations.h"
#include "CommonLib/Network/OrganizationalUnit.h"

#include <set>

namespace CommonLib
{
	class ExecutionTask;

	namespace Network
	{
		enum class ComputerType
		{
			/// <summary>
			/// Reports about the system, can run programs on the host
			/// </summary>
			Agent = 1 << 0,
			/// <summary>
			/// A server, including the main host
			/// </summary>
			Server = 1 << 1,
			/// <summary>
			/// Client that only reports the systems stats but cannot run programs or modify the host
			/// </summary>
			StatClient = 1 << 2,
			/// <summary>
			/// Client with a UI allowed to administer the server and view all data
			/// </summary>
			DataClient = 1 << 3,
		};
		enum class OSType
		{
			Windows,
			Linux,
			MacOS,
		};
		struct MacAddress
		{
			unsigned char addr[6];

			std::string string();

			bool operator==(const MacAddress& other) const
			{
				return strncmp((char*)addr, (char*)other.addr, 6) == 0;
			}
		};
		struct IPAddress
		{
			unsigned char addr[4];

			std::string string();

			bool operator==(const IPAddress& other) const {
				return *((uint32_t*)addr) == *((uint32_t*)other.addr);
			}
		};
		class Computer : public OrganizationalUnit
		{

		private:
			static const uint32_t version = 0x1;

		protected:
			ComputerType _computerType = ComputerType::StatClient;
			OSType _osType = OSType::MacOS;

			std::string _name = "Anonymous Computer";
			std::string _os = "Unknown";

			IPAddress _ip;
			MacAddress _mac;

			uint64_t _identity = 0;
			uint64_t _oldidentity = 0;

		public:
			static const uint32_t kFormType = FormType::Computer;

			// Inherited via ISerializable
			virtual size_t GetDataSize();
			virtual bool WriteData(Buffer::ArrayBuffer& buffer);
			virtual bool ReadData(Buffer::ArrayBuffer& buffer, LoadResolver* resolver);
			virtual void InitializeEarly(LoadResolver* resolver);
			virtual void InitializeLate(LoadResolver* resolver);
			virtual void Delete();
			virtual bool CanDelete();
			virtual void Clear();
			virtual uint32_t GetType();
			virtual void CopyTo(ISerializable* other) override;
			size_t Hash() override;
			
			virtual ~Computer() {}

			struct ComputerFlags
			{
				enum Flags : EnumType
				{
				};
			};

			virtual std::string GetName() override;
			virtual void SetName(std::string name);

			virtual IPAddress GetIPAddress();
			virtual void SetIPAddress(IPAddress ip);

			virtual MacAddress GetMacAddresss();
			virtual void SetMacAddress(MacAddress mac);

			virtual ComputerType GetComputerType();
			virtual void SetComputerType(ComputerType type);

			virtual std::string GetOS();
			virtual void SetOS(std::string os);

			virtual OSType GetOSType();
			virtual void SetOSType(OSType type);

			virtual uint64_t GetIdentity();
			virtual void SetIdentity(int64_t identity);

			virtual uint64_t GetOldIdentity();

			// Inherited via OrganizationalUnit
			virtual std::vector<Ref<OrganizationalUnit>> GetUnits() override;
		};

		class ComputerFactory : public ISerializableFactory
		{
		public:
// Inherited via ISerializableFactory
			ISerializable* CreateForm(IData* data) override;

			static ComputerFactory* GetSingleton();
		};
	}
}
