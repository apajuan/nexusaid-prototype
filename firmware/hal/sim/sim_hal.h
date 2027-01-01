// Fake hardware for the PC simulator (D3). Everything here is driven by a
// simulated clock so the simulator can run at 1x, 60x or 600x.
#pragma once
#include <deque>
#include <map>
#include <string>
#include <vector>

#include "hal.h"
#include "posix_fs.h"

namespace sim {

struct World {
  MonoMs mono = 0;               // simulated milliseconds since the world began
  MonoMs boot_mono = 0;          // world time of the last hub power-on
  WallTime rtc_base = 0;         // RTC time at rtc_base_mono
  MonoMs rtc_base_mono = 0;
  bool rtc_present = true;
  bool rtc_lost_power = false;
  float env_c = 6.0f;            // what the pocket would read with no lag
  float sensor_c = 6.0f;         // the sensor (follows env_c with a 2 min lag)
  bool sht_present = true;
  float battery_pct = 80.0f;
  bool charger = false;
  bool sd_present = true;
  int backlight = 80;
  std::vector<std::string> sounds;  // every pattern played
  // Fake meter memory (what the meter holds).
  struct Rec {
    uint16_t seq;
    WallTime t;
    int mgdl;
    bool control;
  };
  std::vector<Rec> meter_mem;
  uint16_t meter_next_seq = 51;
  bool meter_on = true;           // the meter's Bluetooth
  bool meter_bonded = true;       // starts paired, like the browser simulator
  WallTime rtc_now() const { return rtc_base + (mono - rtc_base_mono) / 1000; }
  void advance(MonoMs ms);
};

World& world();

class Rtc : public hal::Rtc {
 public:
  bool read(Civil& c, bool& lost) override;
  bool write(const Civil& c) override;
};
class Temp : public hal::TempSensor {
 public:
  bool read(float& c, float& rh) override;
};
class Battery : public hal::BatterySensor {
 public:
  bool read(float& v, float& ma) override;
};
class Sound : public hal::AlarmSound {
 public:
  void play(AlarmLevel l) override;
  void stop() override {}
  bool playing() override { return false; }
  void set_volume(int) override {}
  bool has_volume() override { return false; }
  void poll(MonoMs) override {}
  bool quiet = false;  // do not print (scripts)
};
class Backlight : public hal::Backlight {
 public:
  void set_percent(int p) override { world().backlight = p; }
};

// Acts like a standard Glucose Profile meter (the Accu-Chek Instant): sends every record newer than the hub's
// last sequence number about 1.5 s after it "advertises".
class Meter : public hal::MeterLink {
 public:
  bool begin(const Events& ev) override;
  void set_last_seq(uint32_t s) override { last_seq_ = s; }
  void pair_scan() override;
  void pair_connect(const std::string& addr) override;
  void pair_cancel() override;
  void passkey(uint32_t pin) override;
  void forget() override;
  void selftest_scan(int seconds) override;
  void poll() override;
  static constexpr uint32_t kPin = 123456;

 private:
  Events ev_;
  uint32_t last_seq_ = 0;
  MonoMs sync_at_ = 0;
  MonoMs scan_until_ = 0;
  enum { Idle, Scanning, Connecting, WaitPin, PinCheck } st_ = Idle;
  uint32_t pin_ = 0;
  MonoMs step_at_ = 0;
  MeterState shown_ = MeterState::Off;
  void set_state(MeterState s, const std::string& d = "");
};

class Board : public hal::Board {
 public:
  std::vector<uint8_t> i2c_scan_sensors() override;
  std::vector<uint8_t> i2c_scan_touch() override { return {0x23, 0x24, 0x26, 0x38, 0x5D}; }
  bool sensors_share_touch_bus() override { return false; }
  bool sd_selftest(std::string& d) override;
  std::string reset_reason() override { return reset_reason_; }
  std::string chip_info() override { return "PC simulator"; }
  void reboot() override {}
  // Like esp_timer: counts from this power-on, not from the start of the world.
  MonoMs mono_ms() override { return world().mono - world().boot_mono; }
  std::string reset_reason_ = "poweron";
  std::string sd_root;
};

class FileKv : public KeyValueStore {
 public:
  explicit FileKv(std::string path);
  bool get_int(const char* k, int32_t& o) override;
  bool set_int(const char* k, int32_t v) override;
  bool erase(const char* k) override;

 private:
  void save();
  std::string path_;
  std::map<std::string, int32_t> v_;
};

}  // namespace sim
