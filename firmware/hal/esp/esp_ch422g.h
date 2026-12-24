// CH422G I/O expander on the Waveshare 7" board: LCD and touch resets,
// backlight on/off, SD chip select and the USB/CAN switch.
#pragma once
#include <cstdint>

#include "esp_i2c.h"
#include "hal.h"

class Ch422g {
 public:
  // Sets EXIO0-7 as push-pull outputs and writes the start state: resets
  // released, backlight off, SD selected, USB (not CAN) on GPIO19/20.
  bool begin(I2cBus& bus);
  bool ok() const { return ok_; }
  // Tries begin() again first if the chip did not answer before, so a bad
  // contact at power-on does not leave the screen dark for good.
  bool set(int bit, bool high);
  uint8_t outputs() const { return out_; }

 private:
  bool write_out();
  I2cDev mode_, out_dev_;
  I2cBus* bus_ = nullptr;
  uint8_t out_ = 0;
  bool ok_ = false;
};

// Backlight through EXIO2. The board can only switch it on or off.
class ExpanderBacklight : public hal::Backlight {
 public:
  void attach(Ch422g& ex, int bit) {
    ex_ = &ex;
    bit_ = bit;
  }
  void set_percent(int pct) override {
    if (ex_) ex_->set(bit_, pct > 0);
  }

 private:
  Ch422g* ex_ = nullptr;
  int bit_ = 2;
};
