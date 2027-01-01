// Self-test / bring-up mode (R6). The steps and the report live here; the
// hardware calls go through SelfTestHw, which the runtime fills in.
#pragma once
#include <string>
#include <vector>

#include "alarms.h"
#include "timeutil.h"

struct I2cName {
  uint8_t addr;
  const char* name;
};
// Name for an I2C address on this kit, or "unknown".
const char* i2c_device_name(uint8_t addr);

class SelfTestHw {
 public:
  virtual ~SelfTestHw() = default;
  virtual std::vector<uint8_t> scan_sensor_bus() = 0;
  virtual std::vector<uint8_t> scan_touch_bus() = 0;
  virtual bool shared_bus() = 0;
  virtual bool read_temp(float& c, float& rh) = 0;
  virtual std::string temp_chip() { return ""; }  // which sensor answered, e.g. "SHT4x at 0x44"
  virtual bool read_rtc(Civil& c, bool& lost_power) = 0;
  virtual bool read_ina219(float& v, float& ma) = 0;
  virtual bool sd_test(std::string& detail) = 0;
};

enum class StepResult : uint8_t { NotRun, Pass, Fail, Skip };
const char* step_result_text(StepResult r);

struct SelfTestStep {
  const char* id;    // short id for the log, e.g. "i2c"
  const char* name;  // shown on screen
  bool interactive;  // needs the user (touch, display, alarm, backlight, Bluetooth wait)
  StepResult result = StepResult::NotRun;
  std::string detail;
};

class SelfTest {
 public:
  SelfTest();
  void reset();
  std::vector<SelfTestStep>& steps() { return steps_; }
  // Runs one of the automatic steps (0..4) now.
  void run_auto(int index, SelfTestHw& hw);
  void run_all_auto(SelfTestHw& hw);
  void set(int index, StepResult r, const std::string& detail);
  // Plain text report for the serial port and selftest_<date>.txt (R6.3).
  std::string report(const std::string& header) const;
  int count(StepResult r) const;

  enum Index { I2C = 0, TEMP, RTC, INA219, SD, TOUCH, DISPLAY, ALARM, BLUETOOTH, BACKLIGHT, kCount };

 private:
  std::vector<SelfTestStep> steps_;
};
