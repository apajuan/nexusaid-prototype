// Time helpers. Plain C++, no OS calls.
//
// Two kinds of time are used everywhere (R4.6.7):
//   WallTime  seconds since 1970-01-01 00:00 in LOCAL time (Asia/Manila, UTC+8,
//             no daylight saving). The DS3231 holds local time, so no time
//             zone maths is needed. Used for dose times and the log.
//   MonoMs    milliseconds since boot from a clock that never jumps. Used for
//             every duration: silences, undo, beeps, screen timeout.
#pragma once
#include <cstdint>
#include <string>

using WallTime = int64_t;
using MonoMs = int64_t;

constexpr WallTime kMinute = 60;
constexpr WallTime kHour = 3600;
constexpr WallTime kDay = 86400;

struct Civil {
  int year = 2026, month = 1, day = 1, hour = 0, minute = 0, second = 0;
};

namespace timeutil {

int64_t days_from_civil(int y, int m, int d);
void civil_from_days(int64_t z, int& y, int& m, int& d);
WallTime from_civil(const Civil& c);
Civil to_civil(WallTime t);
bool valid_civil(const Civil& c);

inline WallTime day_start(WallTime t) {
  WallTime d = t / kDay;
  if (t < 0 && t % kDay) --d;
  return d * kDay;
}
inline int minute_of_day(WallTime t) { return static_cast<int>((t - day_start(t)) / 60); }
int weekday(WallTime t);  // 0 = Sunday

std::string iso(WallTime t);                 // 2026-12-15 07:05:00
std::string date_ymd(WallTime t);            // 2026-12-15
std::string hm12(int minute_of_day);         // 7:05 AM
std::string time12(WallTime t);              // 7:05 AM
std::string date_short(WallTime t);          // Tue 15 Dec
std::string date_long(WallTime t);           // Tue 15 Dec 2026
std::string when(WallTime t, WallTime now);  // Today 7:05 AM / Yesterday 8:00 PM / Mon 14 Dec, 7:05 AM
std::string ago(WallTime then, WallTime now);  // just now / 5 min ago / 2 h 10 min ago / 3 days ago
bool parse_iso(const std::string& s, WallTime& out);  // YYYY-MM-DD HH:MM[:SS]

// Earliest valid time. A DS3231 that lost power reads 2000-01-01, so anything
// before this means "the clock was never set". (R4.8.2)
constexpr WallTime kEarliestValid = 1767225600;  // 2026-01-01 00:00 (as local)

}  // namespace timeutil
