// Thin wrapper over the ESP-IDF i2c_master driver (IDF 6.x).
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

#include "driver/i2c_master.h"

class I2cBus {
 public:
  bool begin(int port, int sda, int scl, uint32_t hz, bool internal_pullups);
  bool ok() const { return bus_ != nullptr; }
  std::vector<uint8_t> scan();
  bool probe(uint8_t addr);
  i2c_master_bus_handle_t handle() const { return bus_; }
  uint32_t hz() const { return hz_; }

 private:
  i2c_master_bus_handle_t bus_ = nullptr;
  uint32_t hz_ = 100000;
};

class I2cDev {
 public:
  bool attach(I2cBus& bus, uint8_t addr);
  bool attached() const { return dev_ != nullptr; }
  bool write(const uint8_t* d, size_t n);
  bool read(uint8_t* d, size_t n);
  bool write_read(const uint8_t* w, size_t wn, uint8_t* r, size_t rn);
  // 8-bit register helpers.
  bool reg_write8(uint8_t reg, uint8_t v);
  bool reg_read(uint8_t reg, uint8_t* d, size_t n);
  // 16-bit register address (GT911).
  bool reg16_read(uint16_t reg, uint8_t* d, size_t n);
  bool reg16_write(uint16_t reg, const uint8_t* d, size_t n);
  uint8_t addr() const { return addr_; }

 private:
  i2c_master_dev_handle_t dev_ = nullptr;
  uint8_t addr_ = 0;
};
