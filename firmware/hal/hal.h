// Hardware interfaces (R2.5). One real version for the board (hal/esp/) and
// one fake version for the PC (hal/sim/). The app never includes this file;
// only the runtime glue (hal/runtime.cpp) and the drivers do.
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "glucose.h"
#include "hub.h"
#include "storage.h"
#include "timeutil.h"

namespace hal {

// DS3231 (R4.8). Holds local time.
class Rtc {
 public:
  virtual ~Rtc() = default;
  // ok=false if the chip did not answer. lost_power=true if its oscillator
  // stopped (OSF flag), so the time is not to be trusted.
  virtual bool read(Civil& out, bool& lost_power) = 0;
  virtual bool write(const Civil& c) = 0;  // also clears the lost-power flag
};

// SHT4x or SHT31 (R4.5).
class TempSensor {
 public:
  virtual ~TempSensor() = default;
  virtual bool read(float& celsius, float& rh) = 0;
  virtual std::string chip() const { return ""; }  // which chip answered last, for the self-test
};

// INA219 (R4.7.4). current_ma > 0 = leaving the pack.
class BatterySensor {
 public:
  virtual ~BatterySensor() = default;
  virtual bool read(float& bus_v, float& current_ma) = 0;
};

// Alarm sound (R3.1, R3.2). Patterns are played without blocking.
class AlarmSound {
 public:
  virtual ~AlarmSound() = default;
  virtual void play(AlarmLevel level) = 0;
  virtual void stop() = 0;
  virtual bool playing() = 0;
  virtual void set_volume(int level_1_to_3) = 0;  // ignored by the buzzer
  virtual bool has_volume() = 0;
  virtual void poll(MonoMs now) = 0;  // for drivers that need the main loop
};

class Backlight {
 public:
  virtual ~Backlight() = default;
  virtual void set_percent(int pct) = 0;
};

// Bluetooth glucose meter link (R4.4). Callbacks run on the main task: the
// driver queues them and runtime calls poll().
class MeterLink {
 public:
  struct Events {
    std::function<void(MeterState, const std::string&)> state;
    std::function<void(const FoundMeter&)> found;
    std::function<void(const GlucoseMeasurement&)> measurement;
    std::function<void(int count, bool ok, const std::string&)> sync_done;
    std::function<void(uint32_t newest_seq)> meter_reset;
    std::function<void(bool)> bonded;
  };
  virtual ~MeterLink() = default;
  virtual bool begin(const Events& ev) = 0;
  virtual void set_last_seq(uint32_t seq) = 0;  // ask for records after this one
  virtual void pair_scan() = 0;
  virtual void pair_connect(const std::string& addr) = 0;
  virtual void pair_cancel() = 0;
  virtual void passkey(uint32_t pin) = 0;
  virtual void forget() = 0;
  // Self-test step 9: scan for any device offering 0x1808.
  virtual void selftest_scan(int seconds) = 0;
  virtual void poll() = 0;
};

// Anything the self-test needs that is not above.
class Board {
 public:
  virtual ~Board() = default;
  virtual std::vector<uint8_t> i2c_scan_sensors() = 0;  // sensor bus
  virtual std::vector<uint8_t> i2c_scan_touch() = 0;    // touch bus (may be the same bus)
  virtual bool sensors_share_touch_bus() = 0;
  virtual bool sd_selftest(std::string& detail) = 0;    // mount, write, read back, delete
  virtual std::string reset_reason() = 0;
  virtual std::string chip_info() = 0;
  virtual void reboot() = 0;
  virtual MonoMs mono_ms() = 0;
};

}  // namespace hal
