#pragma once

#include <chrono>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "CommonLib/Network/OrganizationalUnit.h"
#include "Definitions.h"

namespace ServerN
{
	/// <summary>
	/// The administrative schedule: "work hours" of organizational units (pools and computers), all in UTC.
	/// While a unit is in its work hours, no scheduled executions may run on it.
	///
	/// Every unit may own a schedule entry (Info): a weekly pattern plus exceptions (spans from a date and time to a date and time).
	/// A unit inherits the hours and exceptions of its parent pools unless its entry has inherit == false.
	/// Its own hours come on top: the effective hours of a day are built from the topmost inherited level down
	/// to the unit itself. At each level the weekday's intervals are added, then the exceptions are applied in
	/// order (Work adds hours, Free removes them), so a unit can add to or cancel what its parents define.
	///
	/// Intervals never cross midnight (a night shift is two intervals on two days).
	/// The class does its own locking, but no authorization and no saving: callers check permissions and call Data::Save.
	/// </summary>
	class AdministrativeSchedule : public CommonLib::ISerializable
	{
	public:
		enum DayOfWeek : uint32_t
		{
			Monday = 0,
			Tuesday,
			Wednesday,
			Thursday,
			Friday,
			Saturday,
			Sunday,
		};

		static constexpr std::chrono::seconds kDay{ 86400 };

		/// <summary>
		/// [begin, end) in seconds since midnight UTC, valid when 0 <= begin < end <= 86400
		/// </summary>
		struct Interval
		{
			std::chrono::seconds begin{ 0 };
			std::chrono::seconds end{ 0 };

			bool operator==(const Interval& o) const { return begin == o.begin && end == o.end; }
		};

		enum class ExceptionMode : uint8_t
		{
			/// <summary>adds work hours</summary>
			Work = 0,
			/// <summary>removes work hours (holiday)</summary>
			Free = 1,
		};

		/// <summary>
		/// A continuous span from one date and time to another (UTC), e.g. day 1 15:00 until day 13 07:00.
		/// [begin, end): Work makes the whole span work hours, Free removes work hours from it.
		/// </summary>
		struct Exception
		{
			std::chrono::sys_seconds begin{};
			std::chrono::sys_seconds end{};
			ExceptionMode mode = ExceptionMode::Work;
		};

		struct Day
		{
			std::vector<Interval> workHours;
		};

		/// <summary>
		/// The own schedule of one unit
		/// </summary>
		struct Info
		{
			/// <summary>false: ignore everything the parents define</summary>
			bool inherit = true;
			Day schedule[7];
			std::vector<Exception> exceptions;
		};

		static constexpr size_t kMaxEntries = 200000;
		static constexpr size_t kMaxIntervalsPerDay = 64;
		static constexpr size_t kMaxExceptions = 1000;
		static constexpr size_t kMaxDepth = 64;
		static constexpr int kLookAheadDays = 366;

		static const uint32_t kFormType = CommonLib::FormTypeAdditional::AdministrativeSchedule;

		/// <summary>
		/// Finds the one schedule form in the data store and creates it on the first start. A loaded schedule is already
		/// operational and returned by Get() once the data is loaded: Open only has to create a missing one.
		/// </summary>
		static CommonLib::Ref<AdministrativeSchedule> Open(std::shared_ptr<IData> data);
		/// <summary>The shared instance: set when the schedule is loaded from a save or created by Open (empty before)</summary>
		static CommonLib::Ref<AdministrativeSchedule> Get();

		/// <summary>
		/// Connects the schedule to the data store (to walk up the parents and to check that a unit exists).
		/// A form that was loaded from a save does this itself in InitializeEarly; only a newly created one needs it.
		/// </summary>
		void SetData(std::shared_ptr<IData> data);

		/// <summary>
		/// Whether [ou] is in its work hours at [when]
		/// </summary>
		bool IsWorkHours(CommonLib::FormID ou, std::chrono::system_clock::time_point when = std::chrono::system_clock::now());
		/// <summary>
		/// Effective work hours (inheritance and exceptions applied) of one date, sorted and merged
		/// </summary>
		std::vector<Interval> WorkIntervals(CommonLib::FormID ou, std::chrono::sys_days date);
		/// <summary>
		/// The next moment after [from] at which [ou] enters or leaves its work hours.
		/// Nothing if that does not happen within kLookAheadDays.
		/// </summary>
		std::optional<std::chrono::system_clock::time_point> NextWorkChange(CommonLib::FormID ou, std::chrono::system_clock::time_point from);

		/// <summary>
		/// Replaces the intervals of one weekday of the unit's own schedule (sorted and merged on the way in)
		/// </summary>
		bool SetWorkHours(CommonLib::FormID ou, DayOfWeek day, std::vector<Interval> intervals);
		bool AddException(CommonLib::FormID ou, Exception exception);
		bool RemoveException(CommonLib::FormID ou, size_t index);
		bool SetInherit(CommonLib::FormID ou, bool inherit);
		/// <summary>
		/// The unit's own entry (not the effective hours); an empty default if it has none
		/// </summary>
		Info GetSchedule(CommonLib::FormID ou);
		bool HasSchedule(CommonLib::FormID ou);
		/// <summary>
		/// Deletes the unit's own entry (it then inherits everything)
		/// </summary>
		bool RemoveSchedule(CommonLib::FormID ou);

		/// <summary>
		/// Sorts and merges overlapping / touching intervals. Fails (false) if one is invalid.
		/// </summary>
		static bool Normalize(std::vector<Interval>& intervals);

		// Inherited via ISerializable
		size_t GetDataSize() override;
		bool WriteData(CommonLib::Buffer::ArrayBuffer& buffer) override;
		bool ReadData(CommonLib::Buffer::ArrayBuffer& buffer, CommonLib::LoadResolver* resolver) override;
		void InitializeEarly(CommonLib::LoadResolver* resolver) override;
		void InitializeLate(CommonLib::LoadResolver* resolver) override;
		void Delete() override;
		void Clear() override;
		uint32_t GetType() override;
		size_t Hash() override;
		void CopyTo(CommonLib::ISerializable* other) override;

	#pragma region Test
		/// <summary>
		/// Replaces how units are looked up: returns false if the unit does not exist, otherwise its parent (0 = none).
		/// Replaces the lookup through the data store; meant for testing.
		/// </summary>
		void SetUnitLookup(std::function<bool(CommonLib::FormID unit, CommonLib::FormID& parent)> lookup);
	#pragma endregion

	private:
		static const uint32_t version = 0x1;

		std::mutex _mutex;
		/// weak: the data store owns this form, a strong reference would keep both alive forever
		std::weak_ptr<IData> _data;
		std::function<bool(CommonLib::FormID, CommonLib::FormID&)> _lookupOverride;
		std::unordered_map<CommonLib::FormID, Info> _entries;

		/// <summary>
		/// The unit and its parents, own first. Looks the units up, so it must be called without holding the mutex.
		/// </summary>
		/// <summary>
		/// How units are looked up right now (the override, else the data store); empty if neither is available
		/// </summary>
		std::function<bool(CommonLib::FormID, CommonLib::FormID&)> GetLookup();
		static void Register(CommonLib::Ref<AdministrativeSchedule> schedule);
		std::vector<CommonLib::FormID> Chain(CommonLib::FormID ou);
		std::vector<Interval> EffectiveLocked(const std::vector<CommonLib::FormID>& chain, std::chrono::sys_days date);
		bool IsWorkLocked(const std::vector<CommonLib::FormID>& chain, std::chrono::system_clock::time_point when);
		bool UnitExists(CommonLib::FormID ou);
		static bool ValidateException(Exception& e);
		static size_t InfoSize(const Info& info);
	};

	class AdministrativeScheduleFactory : public CommonLib::ISerializableFactory
	{
	public:
		// Inherited via ISerializableFactory
		CommonLib::ISerializable* CreateForm(CommonLib::IData* data) override;

		static AdministrativeScheduleFactory* GetSingleton();
	};
}
