#include "esp_sensors.h"

#include <cstdio>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

uint8_t sht_crc8(const uint8_t* d, int n) {
  uint8_t crc = 0xFF;
  for (int i = 0; i < n; ++i) {
    crc ^= d[i];
    for (int b = 0; b < 8; ++b) crc = (crc & 0x80) ? static_cast<uint8_t>((crc << 1) ^ 0x31) : static_cast<uint8_t>(crc << 1);
  }
  return crc;
}

// ---------------------------------------------------------------- SHT4x or SHT31
// The two families share addresses but not commands. The SHT31's "measure"
// (0x24 0x00) is "heater on, 110 mW" to an SHT4x, which would warm the sensor
// and give a wrong temperature. So first ask what the chip is, with commands
// that are harmless to both, and only then measure.
// Commands: Sensirion's arduino-i2c-sht4x driver, and the Linux sht4x driver.
bool ShtSensor::identify() {
  kind_ = Kind::None;
  for (int i = 0; i < kAddrs; ++i) {
    if (!bus_->probe(addrs_[i])) continue;
    I2cDev& d = devs_[i];
    if (!d.attached() && !d.attach(*bus_, addrs_[i])) continue;
    dev_ = &d;
    uint8_t r[6];
    const uint8_t serial = 0x89;  // SHT4x serial number. Half a command to an SHT31: ignored
    if (d.write(&serial, 1)) {
      vTaskDelay(pdMS_TO_TICKS(3));
      if (d.read(r, 6) && sht_crc8(r, 2) == r[2] && sht_crc8(r + 3, 2) == r[5]) {
        kind_ = Kind::Sht4x;
        return true;
      }
    }
    // SHT31 status register. Not a command the SHT4x knows.
    if (d.reg16_read(0xF32D, r, 3) && sht_crc8(r, 2) == r[2]) {
      kind_ = Kind::Sht31;
      return true;
    }
  }
  return false;
}

bool ShtSensor::measure(float& c, float& rh) {
  const bool sht4x = kind_ == Kind::Sht4x;
  // Both: one measurement, high precision. SHT4x 8.3 ms max, SHT31 15 ms max.
  // A delay can end up to one tick early, so wait a little longer.
  const uint8_t cmd4x = 0xFD, cmd31[2] = {0x24, 0x00};
  if (!(sht4x ? dev_->write(&cmd4x, 1) : dev_->write(cmd31, 2))) return false;
  vTaskDelay(pdMS_TO_TICKS(sht4x ? 12 : 20));
  uint8_t d[6];
  if (!dev_->read(d, 6)) return false;
  if (sht_crc8(d, 2) != d[2] || sht_crc8(d + 3, 2) != d[5]) return false;  // corrupted on the cable
  const float st = static_cast<float>(d[0] << 8 | d[1]), srh = static_cast<float>(d[3] << 8 | d[4]);
  c = -45.0f + 175.0f * st / 65535.0f;
  rh = sht4x ? -6.0f + 125.0f * srh / 65535.0f : 100.0f * srh / 65535.0f;
  if (rh < 0) rh = 0;  // the SHT4x formula can go slightly past both ends
  if (rh > 100) rh = 100;
  return true;
}

// A missing sensor is looked for again on every read, so it can be plugged in
// later. After a failed read the chip is asked again what it is, in case
// another one was plugged in.
bool ShtSensor::read(float& c, float& rh) {
  if (!bus_ || (kind_ == Kind::None && !identify())) return false;
  if (measure(c, rh)) return true;
  kind_ = Kind::None;
  return false;
}

std::string ShtSensor::chip() const {
  if (kind_ == Kind::None) return "";
  char b[24];
  snprintf(b, sizeof b, "%s at 0x%02X", kind_ == Kind::Sht4x ? "SHT4x" : "SHT31", dev_->addr());
  return b;
}

// ---------------------------------------------------------------- DS3231
namespace {
uint8_t bcd2bin(uint8_t v) { return static_cast<uint8_t>((v >> 4) * 10 + (v & 0x0F)); }
uint8_t bin2bcd(int v) { return static_cast<uint8_t>(((v / 10) << 4) | (v % 10)); }
}  // namespace

bool Ds3231::ensure() { return bus_ && (dev_.attached() || dev_.attach(*bus_, addr_)); }

bool Ds3231::read(Civil& out, bool& lost_power) {
  if (!ensure()) return false;
  uint8_t r[7];
  if (!dev_.reg_read(0x00, r, 7)) return false;
  uint8_t status = 0;
  if (!dev_.reg_read(0x0F, &status, 1)) return false;
  lost_power = (status & 0x80) != 0;  // OSF: oscillator stopped at some point (R4.8.2)
  out.second = bcd2bin(r[0] & 0x7F);
  out.minute = bcd2bin(r[1] & 0x7F);
  if (r[2] & 0x40) {  // 12-hour mode (we always write 24-hour, but a new module may differ)
    int h = bcd2bin(r[2] & 0x1F);
    bool pm = r[2] & 0x20;
    out.hour = (h % 12) + (pm ? 12 : 0);
  } else {
    out.hour = bcd2bin(r[2] & 0x3F);
  }
  out.day = bcd2bin(r[4] & 0x3F);
  out.month = bcd2bin(r[5] & 0x1F);
  out.year = 2000 + bcd2bin(r[6]) + ((r[5] & 0x80) ? 100 : 0);
  return true;
}

bool Ds3231::write(const Civil& c) {
  if (!ensure()) return false;
  int dow = timeutil::weekday(timeutil::from_civil(c)) + 1;  // 1..7, only stored
  uint8_t b[8] = {0x00,
                  bin2bcd(c.second),
                  bin2bcd(c.minute),
                  bin2bcd(c.hour),  // bit 6 = 0: 24-hour mode
                  static_cast<uint8_t>(dow),
                  bin2bcd(c.day),
                  static_cast<uint8_t>(bin2bcd(c.month) | (c.year >= 2100 ? 0x80 : 0)),
                  bin2bcd(c.year % 100)};
  if (!dev_.write(b, 8)) return false;
  // Clear OSF; keep the 32 kHz output off and alarms off (EN32kHz = 0).
  uint8_t status = 0;
  if (!dev_.reg_read(0x0F, &status, 1)) return false;
  return dev_.reg_write8(0x0F, static_cast<uint8_t>(status & ~0x88));
}

// ---------------------------------------------------------------- INA219
// 32 V range is not needed: the pack is 3.0 to 4.2 V. Config:
//   BRNG = 0 (16 V), PGA /8 (+-320 mV = +-3.2 A on 0.1 ohm). The IP5306
//   charges at up to 2.1 A and the boost draws about 0.8 A from the pack at
//   full screen, so /2 (0.8 A) would clip (see hardware/ina219_range),
//   12-bit, 128-sample averaging on both (68 ms), shunt+bus continuous.
// Current is worked out from the shunt voltage directly, so no calibration
// register is needed and a wrong module shunt is a one-line fix.
bool Ina219::ensure() {
  if (!bus_) return false;
  if (!dev_.attached() && !dev_.attach(*bus_, addr_)) return false;
  if (!configured_) {
    const uint16_t cfg = (0 << 13) | (3 << 11) | (0xF << 7) | (0xF << 3) | 0x7;
    uint8_t b[3] = {0x00, static_cast<uint8_t>(cfg >> 8), static_cast<uint8_t>(cfg)};
    configured_ = dev_.write(b, 3);
  }
  return configured_;
}

bool Ina219::read(float& bus_v, float& current_ma) {
  if (!ensure()) return false;
  uint8_t s[2], b[2];
  if (!dev_.reg_read(0x01, s, 2) || !dev_.reg_read(0x02, b, 2)) {
    configured_ = false;  // re-send the config after a glitch or a replug
    return false;
  }
  int16_t shunt_raw = static_cast<int16_t>(s[0] << 8 | s[1]);  // 10 uV per bit
  uint16_t bus_raw = static_cast<uint16_t>(b[0] << 8 | b[1]);
  if (bus_raw & 0x01) return false;  // OVF: maths overflow, reading not valid
  float shunt_v = static_cast<float>(shunt_raw) * 10e-6f;
  bus_v = static_cast<float>(bus_raw >> 3) * 0.004f;  // 4 mV per bit
  // Wiring (docs/WIRING.md): VIN+ on the pack side, VIN- on the load side, so
  // current leaving the pack is positive, as hal::BatterySensor wants.
  current_ma = shunt_v / shunt_ * 1000.0f;
  return true;
}
