#include "console.h"

#include <cstdio>
#include <sstream>

#include "version.h"

namespace {
const char* kHelp =
    "Commands:\n"
    "  help                              this list\n"
    "  version                           firmware version and build date\n"
    "  status                            time, sensors, battery, meter, alarms\n"
    "  time                              show the hub time\n"
    "  time set YYYY-MM-DD HH:MM:SS      set the clock (writes the DS3231)\n"
    "  i2cscan                           list I2C devices\n"
    "  selftest                          run self-test steps 1 to 5 (no touch needed)\n"
    "  log tail [n]                      last n log lines (default 20)\n"
    "  silence                           silence sounding alarms\n"
    "  testmode on|off                   control readings may trigger alarms (60 min)\n"
    "  sound high|medium|low             play an alarm pattern\n"
    "  meter pair|cancel|forget          Bluetooth meter pairing\n"
    "  meter pin NNNNNN                  type the PIN shown on the meter\n"
    "  reboot                            restart the hub\n";

std::string fmt(const char* f, double a) {
  char b[64];
  snprintf(b, sizeof b, f, a);
  return b;
}
}  // namespace

std::string Console::handle(const std::string& raw) {
  std::string line = raw;
  while (!line.empty() && (line.back() == '\r' || line.back() == '\n' || line.back() == ' ')) line.pop_back();
  std::istringstream is(line);
  std::string cmd;
  is >> cmd;
  if (cmd.empty()) return "";
  if (cmd == "help" || cmd == "?") return kHelp;
  if (cmd == "version")
    return std::string("NexusAid hub ") + NEXUSAID_VERSION + " (" + NEXUSAID_TARGET + "), built " + NEXUSAID_BUILD_DATE +
           "\n";
  if (cmd == "time") {
    std::string sub;
    is >> sub;
    if (sub.empty())
      return hub_.clock_valid() ? timeutil::iso(hub_.now()) + "\n" : "Clock not set. Use: time set YYYY-MM-DD HH:MM:SS\n";
    if (sub == "set") {
      std::string d, t;
      is >> d >> t;
      WallTime w;
      if (!timeutil::parse_iso(d + " " + t, w)) return "Bad time. Use: time set 2026-12-15 07:05:00\n";
      if (!hub_.set_clock(timeutil::to_civil(w), "console")) return "Refused: time must be 2026 or later.\n";
      return "Clock set to " + timeutil::iso(w) + "\n";
    }
    return "Use: time  or  time set YYYY-MM-DD HH:MM:SS\n";
  }
  if (cmd == "i2cscan") {
    std::string o;
    auto list = [&](const char* name, const std::vector<uint8_t>& v) {
      o += std::string(name) + ":\n";
      if (v.empty()) o += "  (nothing answered)\n";
      for (uint8_t a : v) {
        char b[16];
        snprintf(b, sizeof b, "  0x%02X  ", a);
        o += b + std::string(i2c_device_name(a)) + "\n";
      }
    };
    list(hw_.shared_bus() ? "I2C bus" : "Sensor bus", hw_.scan_sensor_bus());
    if (!hw_.shared_bus()) list("Touch bus", hw_.scan_touch_bus());
    return o;
  }
  if (cmd == "selftest") {
    st_.reset();
    st_.run_all_auto(hw_);
    for (int i = 0; i <= SelfTest::SD; ++i) {
      auto& s = st_.steps()[i];
      hub_.log_selftest(s.id, step_result_text(s.result), s.detail);
    }
    return st_.report("Self-test (console, steps 1 to 5). Steps 6 to 10 need the touchscreen: Settings > Run self-test.");
  }
  if (cmd == "log") {
    std::string sub;
    int n = 20;
    is >> sub >> n;
    if (sub != "tail") return "Use: log tail [n]\n";
    if (n < 1) n = 1;
    if (n > 500) n = 500;
    std::string o;
    for (const auto& l : hub_.log_tail(n)) o += l + "\n";
    return o;
  }
  if (cmd == "status") {
    std::string o;
    o += "Time:      " + (hub_.clock_valid() ? timeutil::iso(hub_.now()) : std::string("not set")) + "\n";
    const auto& t = hub_.temp();
    o += "Insulin:   " + (t.has_value() ? fmt("%.1f C", t.value()) : std::string("no reading")) + " (" +
         temp_label_text(t.label()) + ")\n";
    const auto& b = hub_.battery();
    o += "Battery:   " +
         (b.ok() ? std::to_string(b.percent()) + "% " + fmt("%.2f V ", b.volts()) + fmt("%.0f mA", b.current_ma()) +
                       (b.charging() ? " charging" : "")
                 : std::string("no reading")) +
         "\n";
    o += "Meter:     " + std::string(meter_state_text(hub_.meter_state())) + ", last seq " +
         std::to_string(hub_.last_seq()) + "\n";
    o += std::string("SD card:   ") + (hub_.sd_ok() ? "ok" : "not in or not working") + "\n";
    o += std::string("Test mode: ") + (hub_.test_mode() ? "on" : "off") + "\n";
    o += "Alarms:\n";
    if (hub_.alarms().active().empty()) o += "  none\n";
    for (const auto& a : hub_.alarms().active())
      o += std::string("  [") + level_name(a.c.level) + (a.sounding ? ", sounding" : "") + "] " + a.c.title + "\n";
    return o;
  }
  if (cmd == "silence") {
    hub_.silence_alarms();
    return "Silenced.\n";
  }
  if (cmd == "testmode") {
    std::string v;
    is >> v;
    if (v != "on" && v != "off") return "Use: testmode on|off\n";
    hub_.set_test_mode(v == "on");
    return std::string("Test mode ") + v + "\n";
  }
  if (cmd == "sound") {
    std::string v;
    is >> v;
    AlarmLevel l = v == "high" ? AlarmLevel::High : v == "medium" ? AlarmLevel::Medium : AlarmLevel::Low;
    hub_.play_test_sound(l);
    return "Playing " + std::string(level_name(l)) + "\n";
  }
  if (cmd == "meter") {
    std::string v;
    is >> v;
    if (v == "pair") {
      hub_.pair_start();
      return "Scanning for meters. Put the meter in pairing mode.\n";
    }
    if (v == "cancel") {
      hub_.pair_cancel();
      return "Pairing cancelled.\n";
    }
    if (v == "forget") {
      hub_.forget_meter();
      return "Meter forgotten.\n";
    }
    if (v == "pin") {
      unsigned long pin = 0;
      is >> pin;
      hub_.enter_passkey(static_cast<uint32_t>(pin));
      return "PIN sent.\n";
    }
    return "Use: meter pair|cancel|forget|pin NNNNNN\n";
  }
  if (cmd == "reboot") {
    hub_.log_note("reboot from console");
    return "REBOOT\n";
  }
  return "Unknown command. Type help.\n";
}
