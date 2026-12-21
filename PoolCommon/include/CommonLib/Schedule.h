#pragma once


namespace CommonLib
{
	class Schedule
	{
	public:
		enum DaysOfWeek
		{
			None = 0,
			Monday = 1 << 0,
			Tuesday = 1 << 1,
			Wednesday = 1 << 2,
			Thursday = 1 << 3,
			Friday = 1 << 4,
			Saturday = 1 << 5,
			Sunday = 1 << 6,
		};

		enum class ScheduleType
		{
			Weekly, 
			Monthly,
			Once,
		};

		struct Time
		{
			uint8_t hour = 0;
			uint8_t minute = 0;
		};

		struct Date
		{
			int32_t year = 0;
			uint8_t month = 0;
			uint8_t day = 0;
		};

	private:
		ScheduleType _type = ScheduleType::Once;
		uint32_t _daysOfWeek = DaysOfWeek::None;
		std::set<uint8_t> _daysOfMonth;

		Time _time;
		Date _date;

		bool _alreadyRun = false;

	public:

		void SetScheduleType(ScheduleType type);
		void SetDaysOfWeek(uint32_t days);
		void EnableDayOfMonth(uint8_t day);
		void DisableDayOfMonth(uint8_t day);
		void SetTime(uint8_t minute, uint8_t hour);
		void SetDate(uint8_t day, uint8_t month, int32_t year);

		std::set<uint8_t>& GetDaysOfMonth();
		std::chrono::system_clock::time_point GetTimePoint(uint8_t minute, uint8_t hour, uint8_t day, uint8_t month, uint32_t year);

		bool Ready();

		void SetAlreadyRun();
		void UnsetAlreadyRun();
	};
}
