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
// Opening animation at power-on (about 2.6 s, on the top layer). The hub keeps
// running under it. A tap or a high/medium alarm ends it early.
void play_splash();
bool splash_playing();
void end_splash();
// Look of setup notices such as "Set the time": 1 = gear + "Set time" button,
// 2 = bell + "SETUP NEEDED" tag, whole banner tappable (the default).
void set_setup_style(int s);
int setup_style();
// Power-on prompt "Set the time first" (Set time / Later), once per boot,
// if the clock is not set. Shown when the opening animation ends.
void maybe_setup_prompt();
// The touch driver can report the last raw (unmapped) point for the
// self-test touch step (R6.2 step 6).
// Where the touch test expects the next tap. False when it is not running.
bool touch_target(int* x, int* y);
void set_touch_raw_source(bool (*fn)(int* x, int* y));

}  // namespace ui
