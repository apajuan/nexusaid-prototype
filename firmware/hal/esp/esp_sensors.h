// SHT4x or SHT31 (temperature), DS3231 (clock) and INA219 (battery) on the sensor bus.
#pragma once
#include <string>

#include "esp_i2c.h"
#include "hal.h"

// Works with an SHT4x (SHT40, 41, 43, 45) or an SHT31, at any of their
// addresses. It finds out by itself which one is fitted.
class ShtSensor : public hal::TempSensor {
 public:
  static constexpr int kAddrs = 3;
  void attach(I2cBus& bus, const uint8_t (&addrs)[kAddrs]) { bus_ = &bus; addrs_ = addrs; }
  bool read(float& c, float& rh) override;
  std::string chip() const override;

 private:
  enum class Kind : uint8_t { None, Sht4x, Sht31 };
  bool identify();
  bool measure(float& c, float& rh);
  I2cBus* bus_ = nullptr;
  const uint8_t* addrs_ = nullptr;
  I2cDev devs_[kAddrs];
  I2cDev* dev_ = nullptr;
  Kind kind_ = Kind::None;
};

class Ds3231 : public hal::Rtc {
 public:
  void attach(I2cBus& bus, uint8_t addr) { bus_ = &bus; addr_ = addr; }
  bool read(Civil& out, bool& lost_power) override;
  bool write(const Civil& c) override;

 private:
  bool ensure();
  I2cBus* bus_ = nullptr;
  uint8_t addr_ = 0x68;
  I2cDev dev_;
};

class Ina219 : public hal::BatterySensor {
 public:
  void attach(I2cBus& bus, uint8_t addr, float shunt_ohm) {
    bus_ = &bus;
    addr_ = addr;
    shunt_ = shunt_ohm;
  }
  bool read(float& bus_v, float& current_ma) override;

 private:
  bool ensure();
  I2cBus* bus_ = nullptr;
  uint8_t addr_ = 0x40;
  float shunt_ = 0.1f;
  bool configured_ = false;
  I2cDev dev_;
};

// Sensirion CRC-8 (poly 0x31, init 0xFF). Exposed for the unit test.
uint8_t sht_crc8(const uint8_t* d, int n);
