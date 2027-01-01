// Active buzzer (on and off) and backlight PWM.
#pragma once
#include <mutex>

#include "esp_timer.h"
#include "hal.h"
#include "sound_patterns.h"

// The buzzer makes its own tone, so the pin is only switched on and off. A
// timer does the switching, not the main loop: drawing a whole screen takes
// about 135 ms, which would swallow the 80 ms gaps and run the beeps together.
// It also means a beep always ends, even if the main loop hangs.
class BuzzerSound : public hal::AlarmSound {
 public:
  bool begin(int gpio);
  void play(AlarmLevel level) override;
  void stop() override;
  bool playing() override;
  void set_volume(int) override {}  // the buzzer has one loudness (R4.1.7 note)
  bool has_volume() override { return false; }
  void poll(MonoMs) override {}  // the timer does the work

 private:
  void step();                // timer callback: on to the next step
  void start_step(int64_t at_us);  // call with mu_ held
  void off();                      // call with mu_ held
  std::mutex mu_;             // the timer callback runs in its own task
  esp_timer_handle_t timer_ = nullptr;
  int gpio_ = -1;
  const BeepStep* steps_ = nullptr;
  int n_ = 0, i_ = 0;
  int64_t step_end_us_ = 0;
};

class PwmBacklight : public hal::Backlight {
 public:
  bool begin(int gpio, uint32_t hz, bool active_high);
  void set_percent(int pct) override;

 private:
  bool ok_ = false;
  bool active_high_ = true;
};
