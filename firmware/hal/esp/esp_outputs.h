// Piezo buzzer (LEDC tones) and backlight PWM.
#pragma once
#include "hal.h"
#include "sound_patterns.h"

class PiezoSound : public hal::AlarmSound {
 public:
  bool begin(int gpio);
  void play(AlarmLevel level) override;
  void stop() override;
  bool playing() override { return steps_ != nullptr; }
  void set_volume(int) override {}  // a piezo has one loudness (R4.1.7 note)
  bool has_volume() override { return false; }
  void poll(MonoMs now) override;

 private:
  void tone(uint16_t hz);
  bool ok_ = false;
  const ToneStep* steps_ = nullptr;
  int n_ = 0, i_ = 0;
  MonoMs step_end_ = 0;
  bool start_ = false;
};

class PwmBacklight : public hal::Backlight {
 public:
  bool begin(int gpio, uint32_t hz, bool active_high);
  void set_percent(int pct) override;

 private:
  bool ok_ = false;
  bool active_high_ = true;
};
