// LVGL screens (R4.1). The UI talks to the app only (Hub, SelfTest).
#pragma once
#include <string>

#include "hub.h"
#include "selftest.h"

namespace ui {

enum class Screen { Home, Glucose, Insulin, Schedule, Settings, SelfTest };

// Build every screen on the active LVGL display. Call once.
void init(Hub& hub, SelfTest& st);
// Update text and charts from the hub. Call 2 to 5 times a second.
void refresh();
void show(Screen s);
Screen current();
const char* screen_name(Screen s);
// Close any dialog.
void close_dialogs();
// The touch driver can report the last raw (unmapped) point for the
// self-test touch step (R6.2 step 6).
void set_touch_raw_source(bool (*fn)(int* x, int* y));

}  // namespace ui
