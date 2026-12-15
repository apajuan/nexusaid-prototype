#pragma once
#include "esp_i2c.h"
#include "esp_storage.h"
#include "hal.h"

class EspBoard : public hal::Board {
 public:
  I2cBus* touch_bus = nullptr;
  I2cBus* sensor_bus = nullptr;
  SdCard* sd = nullptr;

  std::vector<uint8_t> i2c_scan_sensors() override;
  std::vector<uint8_t> i2c_scan_touch() override;
  bool sensors_share_touch_bus() override { return touch_bus == sensor_bus; }
  bool sd_selftest(std::string& detail) override;
  std::string reset_reason() override;
  std::string chip_info() override;
  void reboot() override;
  MonoMs mono_ms() override;
};
