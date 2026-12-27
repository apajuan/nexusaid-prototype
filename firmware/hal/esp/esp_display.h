// RGB panel + LVGL display, GT911 touch, resets through the CH422G expander.
#pragma once
#include <functional>
#include <string>

#include "esp_ch422g.h"
#include "esp_i2c.h"
#include "lvgl.h"

namespace display {

// Reset the LCD and touch chip through the CH422G, then bring up the RGB
// panel and register it with LVGL. Call after lv_init().
bool begin(I2cBus& touch_bus, Ch422g& ex, std::string& detail);

// Touch: the gate decides what LVGL sees (a press that wakes the screen is
// swallowed). Set before the first lv_timer_handler().
void set_touch_gate(std::function<bool(bool)> gate);

// Raw touch point for the self-test (true if a finger is down).
bool raw_touch(int* x, int* y);
// True while a finger is on the glass (no gate), for the boot-hold check.
bool touched_now();

// Drawing numbers since the last call, for the perf line in the log.
struct Perf {
  uint32_t frames = 0;      // frames sent to the panel
  uint32_t render_us = 0;   // total LVGL render time
  uint32_t render_max_us = 0;
  uint32_t touch_us = 0;    // total time reading the GT911
  uint32_t slips = 0;        // frames that lost step with the panel (seen as flicker)
  uint32_t copy_max_us = 0;  // longest copy to the panel
};
Perf take_perf();

}  // namespace display
