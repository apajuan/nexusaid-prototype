#include "eventlog.h"

#include <cctype>

namespace eventlog {

namespace {
const char* kKnown[] = {"BOOT",          "GLUCOSE",     "INJECTION",  "INJECTION_UNDO", "TEMP",
                        "BATTERY",       "ALARM_ON",    "ALARM_SILENCED", "ALARM_CLEAR", "SCHEDULE_SAVED",
                        "TIME_SET",      "SELFTEST",    "SETTING",    "LOG_NOTE",       "METER"};
bool known_event(const std::string& e) {
  for (const char* k : kKnown)
    if (e == k) return true;
  return false;
}
}  // namespace

std::string clean_field(const std::string& s) {
  std::string o;
  o.reserve(s.size());
  for (char c : s) {
    if (c == ',' || c == ';')
      o.push_back(' ');
    else if (c == '\n' || c == '\r' || c == '\0')
      o.push_back(' ');
    else
      o.push_back(c);
  }
  return o;
}

std::string format_line(WallTime t, bool valid, const LogEntry& e) {
  std::string s = valid ? timeutil::iso(t) : std::string("0000-00-00 00:00:00");
  s += ',';
  s += clean_field(e.event);
  for (const auto& f : e.fields) {
    s += ',';
    s += clean_field(f);
  }
  s += '\n';
  return s;
}

std::string ParsedLine::get(const std::string& key) const {
  const std::string k = key + "=";
  for (const auto& f : fields)
    if (f.compare(0, k.size(), k) == 0) return f.substr(k.size());
  return "";
}

bool parse_line(const std::string& line, ParsedLine& out) {
  if (line.empty() || line.size() < 21) return false;
  std::vector<std::string> parts;
  std::string cur;
  for (char c : line) {
    if (c == ',') {
      parts.push_back(cur);
      cur.clear();
    } else if (c != '\r') {
      cur.push_back(c);
    }
  }
  parts.push_back(cur);
  if (parts.size() < 2) return false;
  out = ParsedLine{};
  if (parts[0] == "0000-00-00 00:00:00") {
    out.time_valid = false;
  } else {
    if (parts[0].size() != 19 || !timeutil::parse_iso(parts[0], out.time)) return false;
    out.time_valid = true;
  }
  out.event = parts[1];
  if (!known_event(out.event)) return false;
  out.fields.assign(parts.begin() + 2, parts.end());
  return true;
}

std::vector<std::string> complete_lines(const std::string& buf) {
  std::vector<std::string> v;
  size_t start = 0;
  for (size_t i = 0; i < buf.size(); ++i) {
    if (buf[i] == '\n') {
      v.push_back(buf.substr(start, i - start));
      start = i + 1;
    }
  }
  return v;  // anything after the last '\n' is an unfinished line
}

}  // namespace eventlog
