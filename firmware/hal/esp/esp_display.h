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

}  // namespace display
