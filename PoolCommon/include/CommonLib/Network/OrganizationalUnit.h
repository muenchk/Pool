#pragma once

#include <string>

#include "CommonLib/Serializable.h"

namespace CommonLib
{
	namespace Network
	{
		class OrganizationalUnit : public ISerializable
		{
		private:
			static const uint32_t version = 0x1;
			
		protected:
			FormID _parentOU = 0;

		public:
			virtual std::string GetName() = 0;

			virtual std::vector<Ref<OrganizationalUnit>> GetUnits() = 0;

			virtual bool IsParentOU(Ref<OrganizationalUnit> ou);
			virtual FormID GetParentOU();
			virtual void SetParentOU(Ref<OrganizationalUnit> ou);
			virtual void SetParentOU(FormID ou);

			// Inherited via ISerializable
			virtual size_t GetDataSize();
			virtual bool WriteData(Buffer::ArrayBuffer& buffer);
			virtual bool ReadData(Buffer::ArrayBuffer& buffer, LoadResolver* resolver);

			virtual void CopyTo(ISerializable* other) override;
			size_t Hash() override;
		};
	}
}
