#include "esp_ch422g.h"

#include "board_waveshare_lcd7.h"

// The CH422G has no register map: each command has its own I2C address.
// Writing 0x01 to the mode address makes IO0-7 outputs; writing a byte to the
// output address sets them.
bool Ch422g::begin(I2cBus& bus) {
  bus_ = &bus;
  if (!mode_.attached() && !mode_.attach(bus, board::kCh422gModeAddr)) return false;
  if (!out_dev_.attached() && !out_dev_.attach(bus, board::kCh422gOutAddr)) return false;
  const uint8_t mode = 0x01;  // IO_OE: IO0-7 are outputs
  if (!mode_.write(&mode, 1)) return false;
  out_ = static_cast<uint8_t>((1 << board::kExTouchResetBit) | (1 << board::kExLcdResetBit));  // backlight off, SD CS low, USB
  ok_ = write_out();
  return ok_;
}

bool Ch422g::set(int bit, bool high) {
  if (!ok_ && !(bus_ && begin(*bus_))) return false;
  out_ = static_cast<uint8_t>(high ? (out_ | (1 << bit)) : (out_ & ~(1 << bit)));
  return write_out();
}

bool Ch422g::write_out() { return out_dev_.write(&out_, 1); }
