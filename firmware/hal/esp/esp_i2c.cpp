#include "esp_i2c.h"

#include <cstring>

namespace {
constexpr int kTimeoutMs = 50;
}

bool I2cBus::begin(int port, int sda, int scl, uint32_t hz, bool internal_pullups) {
  i2c_master_bus_config_t c = {};
  c.i2c_port = static_cast<i2c_port_num_t>(port);
  c.sda_io_num = static_cast<gpio_num_t>(sda);
  c.scl_io_num = static_cast<gpio_num_t>(scl);
  c.clk_source = I2C_CLK_SRC_DEFAULT;
  c.glitch_ignore_cnt = 7;
  // The ESP32 internal pull-ups (~45k) are far too weak for a 50 cm cable;
  // they only help when a module has none. Real pull-ups are on the modules.
  c.flags.enable_internal_pullup = internal_pullups;
  hz_ = hz;
  return i2c_new_master_bus(&c, &bus_) == ESP_OK;
}

bool I2cBus::probe(uint8_t addr) { return bus_ && i2c_master_probe(bus_, addr, kTimeoutMs) == ESP_OK; }

std::vector<uint8_t> I2cBus::scan() {
  std::vector<uint8_t> v;
  if (!bus_) return v;
  for (uint8_t a = 0x08; a < 0x78; ++a)
    if (probe(a)) v.push_back(a);
  return v;
}

bool I2cDev::attach(I2cBus& bus, uint8_t addr) {
  if (!bus.ok()) return false;
  i2c_device_config_t c = {};
  c.dev_addr_length = I2C_ADDR_BIT_LEN_7;
  c.device_address = addr;
  c.scl_speed_hz = bus.hz();
  addr_ = addr;
  return i2c_master_bus_add_device(bus.handle(), &c, &dev_) == ESP_OK;
}

bool I2cDev::write(const uint8_t* d, size_t n) { return dev_ && i2c_master_transmit(dev_, d, n, kTimeoutMs) == ESP_OK; }
bool I2cDev::read(uint8_t* d, size_t n) { return dev_ && i2c_master_receive(dev_, d, n, kTimeoutMs) == ESP_OK; }
bool I2cDev::write_read(const uint8_t* w, size_t wn, uint8_t* r, size_t rn) {
  return dev_ && i2c_master_transmit_receive(dev_, w, wn, r, rn, kTimeoutMs) == ESP_OK;
}
bool I2cDev::reg_write8(uint8_t reg, uint8_t v) {
  uint8_t b[2] = {reg, v};
  return write(b, 2);
}
bool I2cDev::reg_read(uint8_t reg, uint8_t* d, size_t n) { return write_read(&reg, 1, d, n); }
bool I2cDev::reg16_read(uint16_t reg, uint8_t* d, size_t n) {
  uint8_t r[2] = {static_cast<uint8_t>(reg >> 8), static_cast<uint8_t>(reg)};
  return write_read(r, 2, d, n);
}
bool I2cDev::reg16_write(uint16_t reg, const uint8_t* d, size_t n) {
  uint8_t b[34];
  if (n > 32) return false;
  b[0] = static_cast<uint8_t>(reg >> 8);
  b[1] = static_cast<uint8_t>(reg);
  memcpy(b + 2, d, n);
  return write(b, n + 2);
}
