#include "Objects/AdministrativeSchedule.h"

namespace ServerN
{
	bool AdministrativeSchedule::IsWorkHours(Ref<Network::OrganizationalUnit> ou)
	{
		return false;
	}
	void AdministrativeSchedule::ChangeWorkHours(Ref<Network::OrganizationalUnit> ou, DayOfWeek day, std::vector<Interval> intervals)
	{
		if (auto itr = schedules.find(ou); itr != schedules.end()) {
			// exists -> update schedule
			itr->second->schedule[(uint32_t)day].workHours = intervals;
		} else {
			// doesnt exist -> create schedule
			auto ptr = std::make_unique<Info>();
			ptr->schedule[(uint32_t)day].workHours = intervals;
			schedules.insert_or_assign(ou, std::move(ptr));
		}
	}
	void AdministrativeSchedule::AddException(Ref<Network::OrganizationalUnit> ou, Exception e)
	{
		if (auto itr = schedules.find(ou); itr != schedules.end()) {
			// exists -> update schedule
			itr->second->exceptions.push_back(e);
		} else {
			// doesnt exist -> create schedule
			auto ptr = std::make_unique<Info>();
			ptr->exceptions.push_back(e);
			schedules.insert_or_assign(ou, std::move(ptr));
		}
	}
	AdministrativeSchedule::Info AdministrativeSchedule::GetSchedule(Ref<Network::OrganizationalUnit> ou)
	{
		if (auto itr = schedules.find(ou); itr != schedules.end()) {
			// exists -> update schedule
			Info i = *(itr->second.get());
			return i;
		} else
			return Info{};
	}
	bool AdministrativeSchedule::ReadData(Buffer::ArrayBuffer& buffer, LoadResolver* resolver)
	{
		return false;
	}
	void AdministrativeSchedule::InitializeEarly(LoadResolver* resolver)
	{
	}
	void AdministrativeSchedule::InitializeLate(LoadResolver* resolver)
	{
	}
	void AdministrativeSchedule::Delete()
	{
	}
	void AdministrativeSchedule::Clear()
	{
	}
	uint32_t AdministrativeSchedule::GetType()
	{
		return 0;
	}
	size_t AdministrativeSchedule::Hash()
	{
		return size_t();
	}
	void AdministrativeSchedule::CopyTo(ISerializable* other)
	{
		throw std::runtime_error("AdministrativeSchedule can not be copied");
	}
}
