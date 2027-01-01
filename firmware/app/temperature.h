// Insulin pocket temperature (R4.5).
#pragma once
#include <deque>
#include <string>

#include "timeutil.h"

struct TempPoint {
  WallTime t;
  float c;
};

enum class TempLabel : uint8_t { NoData, SensorError, NearFreezing, Cool, Ok, WarmSwap, TooWarm };
const char* temp_label_text(TempLabel l);

class TempMonitor {
 public:
  // Call every 10 s with the sensor result. ok=false means the sensor did not answer.
  void sample(bool ok, float celsius, WallTime now_wall, bool wall_valid);

  bool has_value() const { return has_value_; }
  float value() const { return value_; }
  bool sensor_error() const { return fail_count_ >= fail_limit_; }
  bool too_warm() const { return warm_; }
  bool near_freezing() const { return freeze_; }
  bool getting_cold() const { return caution_; }  // only when enabled and not already near freezing
  TempLabel label() const;

  void set_caution_enabled(bool on) { caution_enabled_ = on; if (!on) caution_ = false; }
  bool caution_enabled() const { return caution_enabled_; }

  // 5-minute points for the chart, last 48 h.
  const std::deque<TempPoint>& history() const { return hist_; }
  void add_history(WallTime t, float c);  // used when reloading the log
  // Returns true once every 5 min of wall time: the caller logs TEMP.
  bool take_log_due(WallTime now_wall);
  void on_clock_changed(WallTime now_wall) { next_log_ = 0; (void)now_wall; }

 private:
  bool has_value_ = false;
  float value_ = 0;
  int fail_count_ = 0;
  int fail_limit_ = 3;
  bool warm_ = false, freeze_ = false, caution_ = false;
  int warm_run_ = 0, freeze_run_ = 0, caution_run_ = 0;
  bool caution_enabled_ = true;
  std::deque<TempPoint> hist_;
  WallTime next_log_ = 0;
  bool log_pending_ = false;
};
