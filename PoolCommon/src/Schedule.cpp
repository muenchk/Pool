#include "CommonLib/Schedule.h"

namespace CommonLib
{
	void Schedule::SetScheduleType(ScheduleType type)
	{
		_type = type;
	}
	void Schedule::SetDaysOfWeek(uint32_t days)
	{
		_daysOfWeek = days;
	}
	void Schedule::EnableDayOfMonth(uint8_t day)
	{
		_daysOfMonth.insert(day);
	}
	void Schedule::DisableDayOfMonth(uint8_t day)
	{
		_daysOfMonth.erase(day);
	}
	void Schedule::SetTime(uint8_t minute, uint8_t hour)
	{
		_time.minute = minute;
		_time.hour = hour;
	}
	void Schedule::SetDate(uint8_t day, uint8_t month, int32_t year)
	{
		_date.day = day;
		_date.month = month;
		_date.year = year;
	}
	std::set<uint8_t>& Schedule::GetDaysOfMonth()
	{
		return _daysOfMonth;
	}
	std::chrono::system_clock::time_point Schedule::GetTimePoint(uint8_t minute, uint8_t hour, uint8_t day, uint8_t month, uint32_t year)
	{
		std::tm tm = {
			/*sec*/ 0,
			/*min*/ minute,
			/*hour*/ hour,
			/*day*/ day,
			/*month*/ month,
			/*year*/ (int)year
		};
		tm.tm_isdst = -1; // from local timezone
		return std::chrono::system_clock::from_time_t(std::mktime(&tm));
	}
	bool Schedule::Ready()
	{
		if (_alreadyRun)
			return false;

		auto now = std::chrono::system_clock::now();
		auto dayPoint = floor<std::chrono::days>(now);

		auto matchDay = [&]() {

			switch (_type) {
			case ScheduleType::Weekly:
				{
					std::chrono::weekday dow{ dayPoint };
					if ((_daysOfWeek & (1 << (dow.iso_encoding() - 1))) > 0) {
						return true;
					}
				}
				break;
			case ScheduleType::Monthly:
				{
					std::chrono::year_month_day date{ dayPoint };
					return _daysOfMonth.contains((uint8_t)unsigned(date.day()));
				}
				break;
			case ScheduleType::Once:
				{
					std::chrono::year_month_day date{ dayPoint };
					return unsigned(date.day()) == _date.day &&
					       unsigned(date.month()) == _date.month &&
					       date.year().operator int() == _date.year;
				}
				break;
			}
			return false;
		};

		if (matchDay()) {
			auto timeOfDay = now - dayPoint;
			// schedule today, now check the time
			std::chrono::hh_mm_ss hh(timeOfDay);
			if (hh.hours().count() >= _time.hour || hh.hours().count() == _time.hour && hh.minutes().count() >= _time.minute) {
				return true;
			}
		}

		return false;
	}
	void Schedule::SetAlreadyRun()
	{
		_alreadyRun = true;
	}
	void Schedule::UnsetAlreadyRun()
	{
		_alreadyRun = false;
	}
}
