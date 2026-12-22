#include "Objects/AdministrativeSchedule.h"

#include <algorithm>
#include <unordered_set>

#include "CommonLib/LoadResolver.h"

using namespace CommonLib;

namespace ServerN
{
	namespace
	{
		using Interval = AdministrativeSchedule::Interval;
		using Intervals = std::vector<Interval>;

		/// <summary>
		/// a + b (both sorted and merged)
		/// </summary>
		Intervals Union(const Intervals& a, const Intervals& b)
		{
			Intervals all = a;
			all.insert(all.end(), b.begin(), b.end());
			AdministrativeSchedule::Normalize(all);
			return all;
		}

		/// <summary>
		/// a - b (both sorted and merged)
		/// </summary>
		Intervals Subtract(const Intervals& a, const Intervals& b)
		{
			Intervals out;
			for (auto cur : a) {
				for (auto& cut : b) {
					if (cut.end <= cur.begin)
						continue;
					if (cut.begin >= cur.end)
						break;
					if (cut.begin > cur.begin)
						out.push_back({ cur.begin, cut.begin });
					cur.begin = cut.end;
					if (cur.begin >= cur.end)
						break;
				}
				if (cur.begin < cur.end)
					out.push_back(cur);
			}
			return out;
		}

		size_t IntervalsSize(const Intervals& v)
		{
			return 4 + v.size() * 8;
		}

		void WriteIntervals(Buffer::ArrayBuffer& buffer, const Intervals& v)
		{
			uint32_t count = static_cast<uint32_t>(v.size());
			SAVE_WRITE(buffer, uint32_t, count);
			for (auto& i : v) {
				int32_t begin = static_cast<int32_t>(i.begin.count());
				int32_t end = static_cast<int32_t>(i.end.count());
				SAVE_WRITE(buffer, int32_t, begin);
				SAVE_WRITE(buffer, int32_t, end);
			}
		}

		bool ReadIntervals(Buffer::ArrayBuffer& buffer, Intervals& out)
		{
			uint32_t count = buffer.Read<uint32_t>();
			if (count > AdministrativeSchedule::kMaxIntervalsPerDay || static_cast<int64_t>(count) * 8 > buffer.Free())
				return false;
			out.clear();
			for (uint32_t i = 0; i < count; i++) {
				Interval iv;
				iv.begin = std::chrono::seconds(buffer.Read<int32_t>());
				iv.end = std::chrono::seconds(buffer.Read<int32_t>());
				out.push_back(iv);
			}
			return AdministrativeSchedule::Normalize(out);
		}

		size_t HashIntervals(size_t h, const Intervals& v)
		{
			for (auto& i : v) {
				h = h * 1099511628211ull ^ std::hash<int64_t>{}(i.begin.count());
				h = h * 1099511628211ull ^ std::hash<int64_t>{}(i.end.count());
			}
			return h;
		}
	}

	bool AdministrativeSchedule::Normalize(std::vector<Interval>& intervals)
	{
		for (auto& i : intervals)
			if (i.begin < std::chrono::seconds(0) || i.end > kDay || i.begin >= i.end)
				return false;
		std::sort(intervals.begin(), intervals.end(), [](const Interval& a, const Interval& b) { return a.begin < b.begin; });
		Intervals merged;
		for (auto& i : intervals) {
			if (!merged.empty() && i.begin <= merged.back().end)
				merged.back().end = std::max(merged.back().end, i.end);
			else
				merged.push_back(i);
		}
		intervals = std::move(merged);
		return true;
	}

	static CommonLib::Ref<AdministrativeSchedule> g_schedule;
	static std::mutex g_scheduleLock;

	Ref<AdministrativeSchedule> AdministrativeSchedule::Open(std::shared_ptr<IData> data)
	{
		if (!data)
			return nullptr;
		// loaded from a save: InitializeLate has registered it already
		Ref<AdministrativeSchedule> schedule = Get();
		if (!schedule) {
			for (auto& form : data->GetFormsOfType<AdministrativeSchedule>()) {
				if (form && !form->IsDeleted()) {
					schedule = form;
					break;
				}
			}
		}
		if (!schedule)
			schedule = data->CreateForm<AdministrativeSchedule>();
		if (!schedule) {
			logcritical("Cannot create the administrative schedule form");
			return nullptr;
		}
		schedule->SetData(data);
		Register(schedule);
		return schedule;
	}

	Ref<AdministrativeSchedule> AdministrativeSchedule::Get()
	{
		std::lock_guard guard(g_scheduleLock);
		return g_schedule;
	}

	void AdministrativeSchedule::Register(Ref<AdministrativeSchedule> schedule)
	{
		std::lock_guard guard(g_scheduleLock);
		g_schedule = schedule;
	}

	void AdministrativeSchedule::SetData(std::shared_ptr<IData> data)
	{
		std::lock_guard guard(_mutex);
		_data = data;
	}

	void AdministrativeSchedule::SetUnitLookup(std::function<bool(FormID, FormID&)> lookup)
	{
		std::lock_guard guard(_mutex);
		_lookupOverride = std::move(lookup);
	}

	std::function<bool(FormID, FormID&)> AdministrativeSchedule::GetLookup()
	{
		std::shared_ptr<IData> data;
		{
			std::lock_guard guard(_mutex);
			if (_lookupOverride)
				return _lookupOverride;
			data = _data.lock();
		}
		if (!data)
			return nullptr;
		return [data](FormID unit, FormID& parent) {
			auto ou = data->ResolveFormID<Network::OrganizationalUnit>(unit);
			if (!ou || ou->IsDeleted())
				return false;
			parent = ou->GetParentOU();
			return true;
		};
	}

	std::vector<FormID> AdministrativeSchedule::Chain(FormID ou)
	{
		// the lookup takes the data store's locks, so it must never run while our own mutex is held
		auto lookup = GetLookup();
		std::vector<FormID> chain;
		std::unordered_set<FormID> seen;
		FormID cur = ou;
		while (cur != 0 && chain.size() < kMaxDepth && seen.insert(cur).second) {
			chain.push_back(cur);
			FormID parent = 0;
			if (!lookup || !lookup(cur, parent))
				break;
			cur = parent;
		}
		return chain;
	}

	std::vector<AdministrativeSchedule::Interval> AdministrativeSchedule::EffectiveLocked(const std::vector<FormID>& chain, std::chrono::sys_days date)
	{
		// own level is chain[0]; stop at the first level that does not inherit
		size_t top = 0;
		for (size_t i = 0; i < chain.size(); i++) {
			top = i;
			auto itr = _entries.find(chain[i]);
			if (itr != _entries.end() && !itr->second.inherit)
				break;
		}

		const size_t weekday = std::chrono::weekday{ date }.iso_encoding() - 1;
		Intervals result;
		if (chain.empty())
			return result;
		// root first, own last: own comes on top
		for (size_t i = top + 1; i-- > 0;) {
			auto itr = _entries.find(chain[i]);
			if (itr == _entries.end())
				continue;
			const Info& info = itr->second;
			result = Union(result, info.schedule[weekday].workHours);
			for (auto& e : info.exceptions) {
				// the part of the span that falls on this date
				const std::chrono::sys_seconds dayBegin = date;
				const std::chrono::sys_seconds dayEnd = dayBegin + kDay;
				const auto from = std::max(e.begin, dayBegin);
				const auto to = std::min(e.end, dayEnd);
				if (from >= to)
					continue;
				Intervals part{ { from - dayBegin, to - dayBegin } };
				result = e.mode == ExceptionMode::Work ? Union(result, part) : Subtract(result, part);
			}
		}
		return result;
	}

	bool AdministrativeSchedule::IsWorkLocked(const std::vector<FormID>& chain, std::chrono::system_clock::time_point when)
	{
		auto date = std::chrono::floor<std::chrono::days>(when);
		auto secs = std::chrono::floor<std::chrono::seconds>(when - date);
		for (auto& i : EffectiveLocked(chain, std::chrono::sys_days{ date }))
			if (i.begin <= secs && secs < i.end)
				return true;
		return false;
	}

	bool AdministrativeSchedule::IsWorkHours(FormID ou, std::chrono::system_clock::time_point when)
	{
		auto chain = Chain(ou);
		std::lock_guard guard(_mutex);
		return IsWorkLocked(chain, when);
	}

	std::vector<AdministrativeSchedule::Interval> AdministrativeSchedule::WorkIntervals(FormID ou, std::chrono::sys_days date)
	{
		auto chain = Chain(ou);
		std::lock_guard guard(_mutex);
		return EffectiveLocked(chain, date);
	}

	std::optional<std::chrono::system_clock::time_point> AdministrativeSchedule::NextWorkChange(FormID ou, std::chrono::system_clock::time_point from)
	{
		auto chain = Chain(ou);
		std::lock_guard guard(_mutex);
		if (_entries.empty())
			return std::nullopt;

		const bool current = IsWorkLocked(chain, from);
		const auto start = std::chrono::floor<std::chrono::days>(from);
		for (int d = 0; d <= kLookAheadDays; d++) {
			const std::chrono::sys_days date = std::chrono::sys_days{ start } + std::chrono::days{ d };
			for (auto& i : EffectiveLocked(chain, date)) {
				for (auto offset : { i.begin, i.end }) {
					std::chrono::system_clock::time_point t = date + offset;
					// an end at 24:00 only counts if the next day does not go on working
					if (t > from && IsWorkLocked(chain, t) != current)
						return t;
				}
			}
		}
		return std::nullopt;
	}

	bool AdministrativeSchedule::UnitExists(FormID ou)
	{
		if (ou == 0) {
			logwarn("No unit given");
			return false;
		}
		auto lookup = GetLookup();
		FormID parent = 0;
		if (lookup && !lookup(ou, parent)) {
			logwarn("Unit {} does not exist", ou);
			return false;
		}
		return true;
	}

	bool AdministrativeSchedule::SetWorkHours(FormID ou, DayOfWeek day, std::vector<Interval> intervals)
	{
		if (static_cast<uint32_t>(day) > 6) {
			logwarn("Cannot set work hours of unit {}: invalid weekday {}", ou, static_cast<uint32_t>(day));
			return false;
		}
		if (intervals.size() > kMaxIntervalsPerDay) {
			logwarn("Cannot set work hours of unit {}: {} intervals given, at most {} allowed per day", ou, intervals.size(), kMaxIntervalsPerDay);
			return false;
		}
		if (!Normalize(intervals)) {
			logwarn("Cannot set work hours of unit {}: invalid interval, it must lie within one day and begin before it ends", ou);
			return false;
		}
		if (!UnitExists(ou))
			return false;

		std::lock_guard guard(_mutex);
		if (_entries.find(ou) == _entries.end() && _entries.size() >= kMaxEntries) {
			logwarn("Cannot create a schedule for unit {}: limit of {} schedules reached", ou, kMaxEntries);
			return false;
		}
		_entries[ou].schedule[static_cast<uint32_t>(day)].workHours = std::move(intervals);
		SetChanged();
		return true;
	}

	bool AdministrativeSchedule::ValidateException(Exception& e)
	{
		if (e.mode != ExceptionMode::Work && e.mode != ExceptionMode::Free) {
			logwarn("Invalid exception mode {}", static_cast<int>(e.mode));
			return false;
		}
		if (e.begin >= e.end) {
			logwarn("Invalid exception: it begins at {} and ends at {} (seconds since epoch), it must end after it begins", e.begin.time_since_epoch().count(), e.end.time_since_epoch().count());
			return false;
		}
		return true;
	}

	bool AdministrativeSchedule::AddException(FormID ou, Exception exception)
	{
		if (!ValidateException(exception) || !UnitExists(ou))
			return false;

		std::lock_guard guard(_mutex);
		auto itr = _entries.find(ou);
		if (itr == _entries.end() && _entries.size() >= kMaxEntries) {
			logwarn("Cannot create a schedule for unit {}: limit of {} schedules reached", ou, kMaxEntries);
			return false;
		}
		Info& info = _entries[ou];
		if (info.exceptions.size() >= kMaxExceptions) {
			logwarn("Cannot add an exception to unit {}: limit of {} exceptions reached", ou, kMaxExceptions);
			return false;
		}
		info.exceptions.push_back(std::move(exception));
		SetChanged();
		return true;
	}

	bool AdministrativeSchedule::RemoveException(FormID ou, size_t index)
	{
		std::lock_guard guard(_mutex);
		auto itr = _entries.find(ou);
		if (itr == _entries.end() || index >= itr->second.exceptions.size()) {
			logwarn("Unit {} has no exception with index {}", ou, index);
			return false;
		}
		itr->second.exceptions.erase(itr->second.exceptions.begin() + static_cast<std::ptrdiff_t>(index));
		SetChanged();
		return true;
	}

	bool AdministrativeSchedule::SetInherit(FormID ou, bool inherit)
	{
		if (!UnitExists(ou))
			return false;
		std::lock_guard guard(_mutex);
		auto itr = _entries.find(ou);
		if (itr == _entries.end()) {
			if (inherit)
				return true;  // nothing to do: no entry already inherits
			if (_entries.size() >= kMaxEntries) {
				logwarn("Cannot create a schedule for unit {}: limit of {} schedules reached", ou, kMaxEntries);
				return false;
			}
		}
		_entries[ou].inherit = inherit;
		SetChanged();
		return true;
	}

	AdministrativeSchedule::Info AdministrativeSchedule::GetSchedule(FormID ou)
	{
		std::lock_guard guard(_mutex);
		if (auto itr = _entries.find(ou); itr != _entries.end())
			return itr->second;
		return Info{};
	}

	bool AdministrativeSchedule::HasSchedule(FormID ou)
	{
		std::lock_guard guard(_mutex);
		return _entries.find(ou) != _entries.end();
	}

	bool AdministrativeSchedule::RemoveSchedule(FormID ou)
	{
		std::lock_guard guard(_mutex);
		if (_entries.erase(ou) == 0)
			return false;
		SetChanged();
		return true;
	}

	size_t AdministrativeSchedule::InfoSize(const Info& info)
	{
		size_t sz = 1;  // inherit
		for (auto& day : info.schedule)
			sz += IntervalsSize(day.workHours);
		sz += 4;  // exception count
		for (auto& e : info.exceptions)
			sz += 8 + 8 + 1;
		return sz;
	}

	size_t AdministrativeSchedule::GetDataSize()
	{
		std::lock_guard guard(_mutex);
		size_t sz = ISerializable::GetDataSize()  // form stuff
		            + 4                           // version
		            + 4                           // entry count
			;
		for (auto& [id, info] : _entries)
			sz += 8 + InfoSize(info);
		return sz;
	}

	bool AdministrativeSchedule::WriteData(Buffer::ArrayBuffer& buffer)
	{
		std::lock_guard guard(_mutex);
		SAVE_WRITE_EXPR(ISerializable::WriteData(buffer));

		SAVE_WRITE(buffer, uint32_t, version);
		uint32_t count = static_cast<uint32_t>(_entries.size());
		SAVE_WRITE(buffer, uint32_t, count);
		for (auto& [id, info] : _entries) {
			FormID formid = id;
			SAVE_WRITE(buffer, FormID, formid);
			uint8_t inherit = info.inherit ? 1 : 0;
			SAVE_WRITE(buffer, uint8_t, inherit);
			for (auto& day : info.schedule)
				WriteIntervals(buffer, day.workHours);
			uint32_t exceptions = static_cast<uint32_t>(info.exceptions.size());
			SAVE_WRITE(buffer, uint32_t, exceptions);
			for (auto& e : info.exceptions) {
				int64_t first = e.begin.time_since_epoch().count();
				int64_t last = e.end.time_since_epoch().count();
				uint8_t mode = static_cast<uint8_t>(e.mode);
				SAVE_WRITE(buffer, int64_t, first);
				SAVE_WRITE(buffer, int64_t, last);
				SAVE_WRITE(buffer, uint8_t, mode);
			}
		}
		return true;
	}

	bool AdministrativeSchedule::ReadData(Buffer::ArrayBuffer& buffer, LoadResolver* resolver)
	{
		ISerializable::ReadData(buffer, resolver);

		std::unordered_map<FormID, Info> loaded;
		try {
			uint32_t vers = buffer.Read<uint32_t>();
			switch (vers) {
			case 0x1:
				{
					constexpr int64_t kMinEntrySize = 8 + 1 + 7 * 4 + 4;
					uint32_t count = buffer.Read<uint32_t>();
					if (count > kMaxEntries || static_cast<int64_t>(count) * kMinEntrySize > buffer.Free()) {
						logwarn("Invalid entry count {}", count);
						return false;
					}
					for (uint32_t n = 0; n < count; n++) {
						FormID id = buffer.Read<FormID>();
						Info info;
						info.inherit = buffer.Read<uint8_t>() != 0;
						for (auto& day : info.schedule)
							if (!ReadIntervals(buffer, day.workHours))
								return false;
						uint32_t exceptions = buffer.Read<uint32_t>();
						if (exceptions > kMaxExceptions || static_cast<int64_t>(exceptions) * 17 > buffer.Free())
							return false;
						for (uint32_t i = 0; i < exceptions; i++) {
							Exception e;
							e.begin = std::chrono::sys_seconds{ std::chrono::seconds{ buffer.Read<int64_t>() } };
							e.end = std::chrono::sys_seconds{ std::chrono::seconds{ buffer.Read<int64_t>() } };
							uint8_t mode = buffer.Read<uint8_t>();
							if (mode > 1 || e.begin >= e.end)
								return false;
							e.mode = static_cast<ExceptionMode>(mode);
							info.exceptions.push_back(std::move(e));
						}
						if (id == 0 || !loaded.emplace(id, std::move(info)).second)
							return false;
					}
				}
				break;
			default:
				logwarn("Unknown AdministrativeSchedule version {}", vers);
				return false;
			}
		} catch (const std::exception& e) {
			logwarn("Cannot read data: {}", e.what());
			return false;
		}

		std::lock_guard guard(_mutex);
		_entries = std::move(loaded);
		return true;
	}

	void AdministrativeSchedule::InitializeEarly(LoadResolver* resolver)
	{
		// from here on the schedule can look up units: it is operational as soon as the save is loaded
		if (resolver)
			SetData(resolver->GetData());
	}

	void AdministrativeSchedule::InitializeLate(LoadResolver* resolver)
	{
		if (!resolver)
			return;
		SetData(resolver->GetData());
		Register(this);
		// forget the schedules of units that do not exist any more (looked up without holding our mutex)
		std::vector<FormID> ids;
		{
			std::lock_guard guard(_mutex);
			for (auto& [id, info] : _entries)
				ids.push_back(id);
		}
		for (FormID id : ids) {
			auto unit = resolver->ResolveFormIDRaw(id);
			if (unit && !unit->IsDeleted())
				continue;
			logwarn("Dropping the schedule of unit {}, it does not exist anymore", id);
			std::lock_guard guard(_mutex);
			_entries.erase(id);
			SetChanged();
		}
	}

	void AdministrativeSchedule::Delete()
	{
		Clear();
	}

	void AdministrativeSchedule::Clear()
	{
		std::lock_guard guard(_mutex);
		_entries.clear();
		_data.reset();
		_lookupOverride = nullptr;
	}

	uint32_t AdministrativeSchedule::GetType()
	{
		return kFormType;
	}

	size_t AdministrativeSchedule::Hash()
	{
		std::lock_guard guard(_mutex);
		size_t hs = _entries.size();
		for (auto& [id, info] : _entries) {
			size_t h = std::hash<FormID>{}(id) * 31 + (info.inherit ? 1 : 0);
			for (auto& day : info.schedule)
				h = HashIntervals(h * 31 + 7, day.workHours);
			for (auto& e : info.exceptions) {
				h = h * 31 + static_cast<size_t>(e.begin.time_since_epoch().count());
				h = h * 31 + static_cast<size_t>(e.end.time_since_epoch().count());
				h = h * 31 + static_cast<size_t>(e.mode);
			}
			hs ^= h;  // entries are unordered: combine without order
		}
		return hs;
	}

	void AdministrativeSchedule::CopyTo(ISerializable* other)
	{
		if (!other)
			return;
		ISerializable::CopyTo(other);
		if (auto schedule = dynamic_cast<AdministrativeSchedule*>(other); schedule && schedule != this) {
			std::scoped_lock guard(_mutex, schedule->_mutex);
			schedule->_entries = _entries;
		}
	}

	ISerializable* AdministrativeScheduleFactory::CreateForm(CommonLib::IData* data)
	{
		return new AdministrativeSchedule;
	}

	AdministrativeScheduleFactory* AdministrativeScheduleFactory::GetSingleton()
	{
		static AdministrativeScheduleFactory factory;
		return std::addressof(factory);
	}
}
