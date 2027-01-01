#include "selftest.h"

#include <algorithm>
#include <cstdio>

namespace {
const I2cName kNames[] = {
    {0x14, "GT911 touch (alt address)"},
    {0x5D, "GT911 touch"},
    {0x23, "CH422G expander (open-drain outputs)"},
    {0x24, "CH422G expander (mode)"},
    {0x26, "CH422G expander (inputs)"},
    {0x38, "CH422G expander (outputs)"},
    {0x44, "temperature sensor"},
    {0x45, "temperature sensor"},
    {0x46, "temperature sensor"},
    {0x68, "DS3231 clock"},
    {0x57, "AT24C32 EEPROM on the DS3231 board"},
    {0x40, "INA219 battery monitor"},
};
std::string hex(uint8_t a) {
  char b[8];
  snprintf(b, sizeof b, "0x%02X", a);
  return b;
}
}  // namespace

const char* i2c_device_name(uint8_t a) {
  for (const auto& n : kNames)
    if (n.addr == a) return n.name;
  if (a >= 0x41 && a <= 0x4F) return "INA219 battery monitor (address pins changed?)";
  if (a >= 0x50 && a <= 0x56) return "EEPROM on the DS3231 board (address pins changed?)";
  return "unknown";
}

const char* step_result_text(StepResult r) {
  switch (r) {
    case StepResult::Pass: return "PASS";
    case StepResult::Fail: return "FAIL";
    case StepResult::Skip: return "SKIP";
    default: return "----";
  }
}

SelfTest::SelfTest() { reset(); }

void SelfTest::reset() {
  steps_ = {
      {"i2c", "1. I2C scan", false},
      {"temp", "2. Temperature sensor", false},
      {"rtc", "3. DS3231 clock", false},
      {"ina219", "4. INA219 battery", false},
      {"sd", "5. SD card", false},
      {"touch", "6. Touch corners", true},
      {"display", "7. Display colours and grid", true},
      {"alarm", "8. Alarm sound levels", true},
      {"bluetooth", "9. Bluetooth scan", true},
      {"backlight", "10. Backlight on/off", true},
  };
}

void SelfTest::set(int i, StepResult r, const std::string& d) {
  if (i < 0 || i >= static_cast<int>(steps_.size())) return;
  steps_[i].result = r;
  steps_[i].detail = d;
}

void SelfTest::run_auto(int i, SelfTestHw& hw) {
  switch (i) {
    case I2C: {
      std::vector<uint8_t> s = hw.scan_sensor_bus();
      std::vector<uint8_t> t = hw.shared_bus() ? std::vector<uint8_t>{} : hw.scan_touch_bus();
      std::string d;
      auto list = [&](const char* bus, const std::vector<uint8_t>& v) {
        d += bus;
        d += ":";
        if (v.empty()) d += " none";
        for (uint8_t a : v) d += " " + hex(a) + " " + i2c_device_name(a) + ";";
        d += " ";
      };
      list(hw.shared_bus() ? "bus" : "sensor bus", s);
      if (!hw.shared_bus()) list("touch bus", t);
      auto has = [&](uint8_t a) {
        return std::find(s.begin(), s.end(), a) != s.end() || std::find(t.begin(), t.end(), a) != t.end();
      };
      std::string missing;
      if (!has(0x44) && !has(0x45) && !has(0x46)) missing += " temperature sensor";
      if (!has(0x68)) missing += " DS3231";
      if (!has(0x40)) missing += " INA219";
      if (!has(0x5D) && !has(0x14)) missing += " GT911";
      int unknown = 0;
      for (uint8_t a : s)
        if (std::string(i2c_device_name(a)) == "unknown") ++unknown;
      if (!missing.empty()) d += "Missing:" + missing + ".";
      if (unknown) d += " " + std::to_string(unknown) + " unknown address(es).";
      set(i, missing.empty() ? StepResult::Pass : StepResult::Fail, d);
      break;
    }
    case TEMP: {
      float c, rh;
      if (!hw.read_temp(c, rh)) {
        set(i, StepResult::Fail, "No answer from the SHT4x (0x44 to 0x46). Check 3V3, GND, SDA, SCL.");
      } else {
        char b[96];
        snprintf(b, sizeof b, "%.2f C, %.1f %%RH", c, rh);
        bool sane = c > -20 && c < 60 && rh >= 0 && rh <= 100;
        set(i, sane ? StepResult::Pass : StepResult::Fail, std::string(b) + (sane ? "" : " (out of range)") + (hw.temp_chip().empty() ? "" : ", " + hw.temp_chip()));
      }
      break;
    }
    case RTC: {
      Civil c;
      bool lost = false;
      if (!hw.read_rtc(c, lost)) {
        set(i, StepResult::Fail, "No answer from the DS3231 (0x68).");
      } else {
        char b[96];
        snprintf(b, sizeof b, "%04d-%02d-%02d %02d:%02d:%02d", c.year, c.month, c.day, c.hour, c.minute, c.second);
        set(i, StepResult::Pass,
            std::string(b) + (lost ? ". It lost power: set the time in Settings." : ". Kept time with power off."));
      }
      break;
    }
    case INA219: {
      float v, ma;
      if (!hw.read_ina219(v, ma)) {
        set(i, StepResult::Fail, "No answer from the INA219 (0x40).");
      } else {
        char b[96];
        snprintf(b, sizeof b, "%.3f V, %.0f mA (%s)", v, ma, ma < 0 ? "charging" : "discharging");
        bool sane = v > 2.5f && v < 4.4f;
        set(i, sane ? StepResult::Pass : StepResult::Fail,
            std::string(b) + (sane ? "" : ". Voltage is outside 2.5 to 4.4 V: check the wiring."));
      }
      break;
    }
    case SD: {
      std::string d;
      bool ok = hw.sd_test(d);
      set(i, ok ? StepResult::Pass : StepResult::Fail, d);
      break;
    }
    default: break;
  }
}

void SelfTest::run_all_auto(SelfTestHw& hw) {
  for (int i = I2C; i <= SD; ++i) run_auto(i, hw);
}

std::string SelfTest::report(const std::string& header) const {
  std::string r = header + "\n";
  for (const auto& s : steps_) {
    r += std::string(step_result_text(s.result)) + "  " + s.name;
    if (!s.detail.empty()) r += ": " + s.detail;
    r += "\n";
  }
  char b[96];
  snprintf(b, sizeof b, "Total: %d pass, %d fail, %d skip, %d not run\n", count(StepResult::Pass),
           count(StepResult::Fail), count(StepResult::Skip), count(StepResult::NotRun));
  return r + b;
}

int SelfTest::count(StepResult r) const {
  return static_cast<int>(std::count_if(steps_.begin(), steps_.end(), [&](const SelfTestStep& s) { return s.result == r; }));
}
