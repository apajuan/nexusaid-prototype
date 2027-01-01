#include "timeutil.h"

#include <cstdio>

namespace timeutil {

// Howard Hinnant's public-domain civil date algorithms.
int64_t days_from_civil(int y, int m, int d) {
  y -= m <= 2;
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + static_cast<int64_t>(doe) - 719468;
}

void civil_from_days(int64_t z, int& y, int& m, int& d) {
  z += 719468;
  const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
  const unsigned doe = static_cast<unsigned>(z - era * 146097);
  const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const unsigned mp = (5 * doy + 2) / 153;
  d = static_cast<int>(doy - (153 * mp + 2) / 5 + 1);
  m = static_cast<int>(mp < 10 ? mp + 3 : mp - 9);
  y = static_cast<int>(static_cast<int64_t>(yoe) + era * 400 + (m <= 2));
}

WallTime from_civil(const Civil& c) {
  return days_from_civil(c.year, c.month, c.day) * kDay + c.hour * kHour + c.minute * kMinute + c.second;
}

Civil to_civil(WallTime t) {
  Civil c;
  const WallTime ds = day_start(t);
  civil_from_days(ds / kDay, c.year, c.month, c.day);
  int s = static_cast<int>(t - ds);
  c.hour = s / 3600;
  c.minute = (s / 60) % 60;
  c.second = s % 60;
  return c;
}

bool valid_civil(const Civil& c) {
  static const int mdays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (c.year < 2000 || c.year > 2099 || c.month < 1 || c.month > 12) return false;
  bool leap = (c.year % 4 == 0 && c.year % 100 != 0) || c.year % 400 == 0;
  int md = mdays[c.month - 1] + (c.month == 2 && leap ? 1 : 0);
  return c.day >= 1 && c.day <= md && c.hour >= 0 && c.hour < 24 && c.minute >= 0 && c.minute < 60 &&
         c.second >= 0 && c.second < 60;
}

int weekday(WallTime t) {
  int64_t days = day_start(t) / kDay;  // 1970-01-01 was a Thursday (4)
  int w = static_cast<int>((days + 4) % 7);
  return w < 0 ? w + 7 : w;
}

static const char* kWd[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
static const char* kMo[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};

std::string iso(WallTime t) {
  Civil c = to_civil(t);
  char b[48];
  snprintf(b, sizeof b, "%04d-%02d-%02d %02d:%02d:%02d", c.year, c.month, c.day, c.hour, c.minute, c.second);
  return b;
}

std::string date_ymd(WallTime t) {
  Civil c = to_civil(t);
  char b[32];
  snprintf(b, sizeof b, "%04d-%02d-%02d", c.year, c.month, c.day);
  return b;
}

std::string hm12(int m) {
  m = ((m % 1440) + 1440) % 1440;
  int h = m / 60;
  const char* ap = h < 12 ? "AM" : "PM";
  h = h % 12;
  if (h == 0) h = 12;
  char b[32];
  snprintf(b, sizeof b, "%d:%02d %s", h, m % 60, ap);
  return b;
}

std::string time12(WallTime t) { return hm12(minute_of_day(t)); }

std::string date_short(WallTime t) {
  Civil c = to_civil(t);
  char b[48];
  snprintf(b, sizeof b, "%s %d %s", kWd[weekday(t)], c.day, kMo[c.month - 1]);
  return b;
}

std::string date_long(WallTime t) {
  Civil c = to_civil(t);
  return date_short(t) + " " + std::to_string(c.year);
}

std::string when(WallTime t, WallTime now) {
  WallTime a = day_start(t), b = day_start(now);
  if (a == b) return "Today " + time12(t);
  if (b - a == kDay) return "Yesterday " + time12(t);
  return date_short(t) + ", " + time12(t);
}

std::string ago(WallTime then, WallTime now) {
  WallTime d = now - then;
  if (d < 0) return "later than the hub clock";
  if (d < 60) return "just now";
  int64_t m = d / 60;
  if (m < 60) return std::to_string(m) + " min ago";
  int64_t h = m / 60;
  if (h < 48) return std::to_string(h) + " h " + std::to_string(m % 60) + " min ago";
  return std::to_string(h / 24) + " days ago";
}

bool parse_iso(const std::string& s, WallTime& out) {
  Civil c;
  int n = 0;
  c.second = 0;
  if (sscanf(s.c_str(), "%d-%d-%d %d:%d:%d%n", &c.year, &c.month, &c.day, &c.hour, &c.minute, &c.second, &n) == 6 ||
      sscanf(s.c_str(), "%d-%d-%d %d:%d%n", &c.year, &c.month, &c.day, &c.hour, &c.minute, &n) == 5) {
    if (!valid_civil(c)) return false;
    out = from_civil(c);
    return true;
  }
  return false;
}

}  // namespace timeutil
