// User settings kept in NVS (R4.2.6). Test mode is never stored: it starts off
// after every power on.
#pragma once
#include "schedule.h"
#include "storage.h"

struct Settings {
  ScheduleConfig schedule = ScheduleConfig::defaults();
  int glucose_low = 70;
  int glucose_high = 250;
  int screen_timeout_s = 60;  // 0 = never
  bool cold_caution = true;
  int alarm_volume = 3;       // 1..3, only used by a speaker; the buzzer has one loudness
  bool keep_alive = false;    // R4.7.3
  bool allow_sleep = false;   // R4.7.2, must stay off unless bench day says otherwise

  static Settings defaults();
  void load(KeyValueStore& kv);
  bool save(KeyValueStore& kv) const;
  // Clamp limits into the allowed range (gap 4).
  static int clamp_low(int v);
  static int clamp_high(int v);
};

// Allowed screen timeouts (seconds); 0 = never.
constexpr int kScreenTimeouts[] = {30, 60, 120, 300, 0};
