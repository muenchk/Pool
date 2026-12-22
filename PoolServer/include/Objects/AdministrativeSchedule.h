#pragma once

#include "CommonLib/Network/OragnizationalUnit.h"
#include "Definitions.h"

namespace ServerN
{
	/// <summary>
	/// Defines work hours where 
	/// </summary>
	class AdministrativeSchedule : ISerializable
	{
	public:
		enum DayOfWeek
		{
			Monday = 0,
			Tuesday,
			Wednesday,
			Thursday,
			Friday,
			Saturday,
			Sunday,
		};

		struct Interval
		{
			std::chrono::seconds begin;
			std::chrono::seconds end;
		};

		struct Exception
		{
			std::chrono::day dayBegin;
			std::chrono::day dayEnd;
			std::chrono::seconds timeBegin;
			std::chrono::seconds timeEnd;
		};

		struct Day
		{
			std::vector<Interval> workHours;
		};

		struct Info
		{
			Day schedule[7];
			std::vector<Exception> exceptions;
		};

	private:
		static const uint32_t version = 0x1;

		unordered_form_map<Network::OrganizationalUnit, std::unique_ptr<Info>> schedules;

	public:

		bool IsWorkHours(Ref<Network::OrganizationalUnit> ou);
		void ChangeWorkHours(Ref<Network::OrganizationalUnit> ou, DayOfWeek day, std::vector<Interval> intervals);
		void AddException(Ref<Network::OrganizationalUnit> ou, Exception e);
		Info GetSchedule(Ref<Network::OrganizationalUnit> ou);

		static const uint32_t kFormType = CommonLib::FormTypeAdditional::AdministrativeSchedule;
		// Inherited via ISerializable
		virtual size_t GetDataSize() override;
		virtual bool WriteData(CommonLib::Buffer::ArrayBuffer& buffer) override;
		bool ReadData(Buffer::ArrayBuffer& buffer, LoadResolver* resolver) override;
		void InitializeEarly(LoadResolver* resolver) override;
		void InitializeLate(LoadResolver* resolver) override;
		virtual uint32_t GetType()
		{
			return FormTypeAdditional::AdministrativeSchedule;
		}
		void Delete() override;
		void Clear() override;
		uint32_t GetType() override;
		size_t Hash() override;
		virtual void CopyTo(ISerializable* other) override;
	};
}
