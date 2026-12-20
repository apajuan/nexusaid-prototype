// events.csv lines (R5.1, R5.2, decision 6).
//
// Format:  time,event,detail...
//   time   YYYY-MM-DD HH:MM:SS local, or "0000-00-00 00:00:00" when the
//          clock is not set yet
//   event  BOOT GLUCOSE INJECTION INJECTION_UNDO TEMP BATTERY ALARM_ON
//          ALARM_SILENCED ALARM_CLEAR SCHEDULE_SAVED TIME_SET SELFTEST
//          SETTING LOG_NOTE
//   detail free fields; key=value where it helps the log tool
// Fields never contain commas or newlines (they are replaced).
#pragma once
#include <string>
#include <vector>

#include "timeutil.h"

struct LogEntry {
  std::string event;
  std::vector<std::string> fields;
};

namespace eventlog {

constexpr const char* kHeader = "time,event,detail...";

std::string clean_field(const std::string& s);
std::string format_line(WallTime t, bool time_valid, const LogEntry& e);  // ends with '\n'

struct ParsedLine {
  bool time_valid = false;
  WallTime time = 0;
  std::string event;
  std::vector<std::string> fields;
  // Value of "key=value" field, or "" if missing.
  std::string get(const std::string& key) const;
};

// Parse one line (without the '\n'). Returns false for the header, blank or
// broken lines. A cut-off last line is simply rejected (R5.4).
bool parse_line(const std::string& line, ParsedLine& out);

// Split a whole buffer into complete lines. A final piece without '\n' is
// dropped, because a power cut may have cut it short (R5.4, U15).
std::vector<std::string> complete_lines(const std::string& buf);

}  // namespace eventlog
