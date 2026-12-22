#pragma once

#include "CommonLib/Network/OrganizationalUnit.h"

namespace CommonLib
{
	namespace Network
	{
		class Pool : public OrganizationalUnit
		{
			static const uint32_t version = 0x1;
		private:
			std::string _name;

			std::vector<Ref<OrganizationalUnit>> _members;

			struct LoadData
			{
				std::vector<FormID> _memberIDs;
			};
			LoadData* _loadData = nullptr;

		public:
			static const uint32_t kFormType = FormType::Pool;

			// Inherited via OrganizationalUnit
			std::string GetName() override;
			std::vector<Ref<OrganizationalUnit>> GetUnits() override;

			// Inherited via 
			virtual size_t GetDataSize() override;
			virtual bool WriteData(Buffer::ArrayBuffer& buffer) override;
			virtual bool ReadData(Buffer::ArrayBuffer& buffer, LoadResolver* resolver) override;
			virtual void InitializeEarly(LoadResolver* resolver) override;
			virtual void InitializeLate(LoadResolver* resolver) override;
			virtual void Delete() override;
			virtual void Clear() override;
			virtual uint32_t GetType() override;
			virtual size_t Hash() override;
			virtual void CopyTo(ISerializable* other) override;

			template <class T>
			requires std::is_base_of<ISerializable, T>::value && std::is_base_of<OrganizationalUnit, T>::value
			void AddMember(Ref<T> member)
			{
				if (std::find(_members.begin(), _members.end(), member) == _members.end()) {
					_members.push_back(member);
					member->SetParentOU(_formid);
					SetChanged();
				}
			}

			template <class T>
				requires std::is_base_of<ISerializable, T>::value && std::is_base_of<OrganizationalUnit, T>::value
			void RemoveMember(Ref<T> member)
			{
				if (auto itr = std::find(_members.begin(), _members.end(), member); itr != _members.end()) {
					_members.erase(itr);
					member->SetParentOU(0);
					SetChanged();
				}
			}

			/// <summary>
			/// Whether the unit with this form id is a direct member of this pool.
			/// </summary>
			bool HasMember(FormID formid);

			void SetName(std::string name);
		};

		class PoolFactory : public ISerializableFactory
		{
		public:
			// Inherited via ISerializableFactory
			ISerializable* CreateForm(IData* data) override;

			static PoolFactory* GetSingleton();
		};
	}
}
