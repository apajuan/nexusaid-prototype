// SHT31 (temperature), DS3231 (clock) and INA219 (battery) on the sensor bus.
#pragma once
#include "esp_i2c.h"
#include "hal.h"

class Sht31 : public hal::TempSensor {
 public:
  void attach(I2cBus& bus, uint8_t addr) { bus_ = &bus; addr_ = addr; }
  bool read(float& c, float& rh) override;

 private:
  I2cBus* bus_ = nullptr;
  uint8_t addr_ = 0x44;
  I2cDev dev_;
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
