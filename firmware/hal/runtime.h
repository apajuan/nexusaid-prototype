// Glue between the hardware (hal::*), the app core (Hub) and the UI. The same
// code runs on the board (main/main.cpp) and in the PC simulator (sim/).
#pragma once
#include <memory>
#include <string>

#include "console.h"
#include "hal.h"
#include "hub.h"
#include "selftest.h"
#include "storage.h"

struct Platform {
  hal::Rtc* rtc = nullptr;
  hal::TempSensor* temp = nullptr;
  hal::BatterySensor* battery = nullptr;
  hal::AlarmSound* sound = nullptr;
  hal::Backlight* backlight = nullptr;
  hal::MeterLink* meter = nullptr;
  hal::Board* board = nullptr;
  FileSystem* flash = nullptr;
  FileSystem* sd = nullptr;
  KeyValueStore* kv = nullptr;
  uint32_t random_id = 0;
  // Print to the serial port (or the terminal in the simulator).
  void (*print)(const std::string&) = nullptr;
};

class Runtime : public SelfTestHw {
 public:
  explicit Runtime(const Platform& p);
  // Read the clock, rebuild state from flash, start Bluetooth.
  void begin();
  // Call every 10 to 50 ms from the UI task.
  void step();
  // Wall time from the monotonic clock plus the last RTC read.
  WallTime wall() const;
  bool wall_valid() const { return wall_valid_; }

  // Touch gate (R4.7.1): call with the raw "pressed" state from the touch
  // driver. Returns the state LVGL should see. A press that wakes the screen
  // is hidden from LVGL until it is released.
  bool touch_gate(bool pressed);

  // A line typed on the serial console.
  void console_line(const std::string& line);

  Hub& hub() { return *hub_; }
  SelfTest& selftest() { return selftest_; }
  LogStore& store() { return *store_; }
  bool reboot_requested() const { return reboot_; }
  void simulate_power_cut();  // simulator: drop everything not in flash

  // SelfTestHw
  std::vector<uint8_t> scan_sensor_bus() override;
  std::vector<uint8_t> scan_touch_bus() override;
  bool shared_bus() override;
  bool read_temp(float& c, float& rh) override;
  std::string temp_chip() override;
  bool read_rtc(Civil& c, bool& lost) override;
  bool read_ina219(float& v, float& ma) override;
  bool sd_test(std::string& detail) override;

 private:
  void read_clock(bool at_boot);
  MonoMs rtc_wait_ms() const;
  void handle_requests();
  void print(const std::string& s) {
    if (p_.print) p_.print(s);
  }

  Platform p_;
  std::unique_ptr<LogStore> store_;
  std::unique_ptr<Hub> hub_;
  std::unique_ptr<Console> console_;
  SelfTest selftest_;

  WallTime wall_base_ = 0;
  MonoMs wall_base_mono_ = 0;
  bool wall_valid_ = false;
  MonoMs next_temp_ = 0, next_batt_ = 0, next_rtc_ = 0, next_sd_ = 0, next_backlight_ = 0;
  uint32_t told_seq_ = 0xFFFFFFFF;
  bool touch_swallow_ = false;
  bool touch_was_ = false;
  int backlight_override_ = -1;
  int last_backlight_ = -2;
  bool reboot_ = false;
};
