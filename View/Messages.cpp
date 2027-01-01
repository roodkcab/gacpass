#include "Messages.h"
#include <ctime>

using namespace vl;
using namespace i18n;

WString view::DescribeTime(int64_t time, int64_t now)
{
	int64_t minutes = (now - time) / 60000;
	if (minutes < 1) return T(Id::JustNow);
	if (minutes < 60) return Quantity({ Id::MinuteAgo, Id::MinutesAgo }, minutes);
	if (minutes < 24 * 60) return Quantity({ Id::HourAgo, Id::HoursAgo }, minutes / 60);
	int64_t days = minutes / 60 / 24;
	if (days < 7) return Quantity({ Id::DayAgo, Id::DaysAgo }, days);
	if (days < 14) return T(Id::LastWeek);
	return CalendarDate(time, now);
}

WString view::CalendarDate(int64_t time, int64_t now)
{
	tm then{}, today{};
	time_t seconds = time / 1000, current = now / 1000;
#ifdef _WIN32
	if (localtime_s(&then, &seconds) || localtime_s(&today, &current)) return L"";
#else
	if (!localtime_r(&seconds, &then) || !localtime_r(&current, &today)) return L"";
#endif
	auto month = T(static_cast<Id>(static_cast<int>(Id::January) + then.tm_mon));
	if (then.tm_year == today.tm_year) return T(Id::MonthDay, month, then.tm_mday == 1 ? T(Id::FirstDay) : itow(then.tm_mday));
	return T(Id::YearMonth, itow(then.tm_year + 1900), month);
}
