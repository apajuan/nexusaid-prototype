#include "temperature.h"

#include "config_defaults.h"

const char* temp_label_text(TempLabel l) {
  switch (l) {
    case TempLabel::NoData: return "Waiting for sensor";
    case TempLabel::SensorError: return "Sensor error";
    case TempLabel::NearFreezing: return "Too cold";
    case TempLabel::Cool: return "Cool";
    case TempLabel::Ok: return "OK for in-use pen";
    case TempLabel::WarmSwap: return "Warm: swap pack";
    case TempLabel::TooWarm: return "Too warm";
  }
  return "";
}

void TempMonitor::sample(bool ok, float c, WallTime now, bool wall_valid) {
  fail_limit_ = cfg::kTempFailReads;
  if (!ok) {
    if (fail_count_ < 1000) ++fail_count_;
    if (sensor_error()) {
      // R4.5.6: never show an old value as current. Alarms based on it end.
      has_value_ = false;
      warm_ = freeze_ = caution_ = false;
      warm_run_ = freeze_run_ = caution_run_ = 0;
    }
    return;
  }
  fail_count_ = 0;
  has_value_ = true;
  value_ = c;

  // Hysteresis (R4.5.2, R4.5.3, decision 8) with a short confirm count so one
  // bad read cannot start an alarm. Clearing is immediate.
  const int need = cfg::kTempConfirmReads;
  if (!warm_) {
    warm_run_ = c > cfg::kTempWarmOn ? warm_run_ + 1 : 0;
    if (warm_run_ >= need) warm_ = true;
  } else if (c < cfg::kTempWarmOff) {
    warm_ = false;
    warm_run_ = 0;
  }
  if (!freeze_) {
    freeze_run_ = c < cfg::kTempFreezeOn ? freeze_run_ + 1 : 0;
    if (freeze_run_ >= need) freeze_ = true;
  } else if (c > cfg::kTempFreezeOff) {
    freeze_ = false;
    freeze_run_ = 0;
  }
  if (!caution_) {
    caution_run_ = c < cfg::kTempCautionOn ? caution_run_ + 1 : 0;
    if (caution_run_ >= need) caution_ = true;
  } else if (c > cfg::kTempCautionOff) {
    caution_ = false;
    caution_run_ = 0;
  }
  if (!caution_enabled_) caution_ = false;

  if (wall_valid) {
    if (next_log_ == 0 || now >= next_log_ || now < next_log_ - cfg::kTempLogEveryMin * kMinute) {
      // Log on the 5-minute grid: 07:00, 07:05, ...
      const WallTime step = cfg::kTempLogEveryMin * kMinute;
      next_log_ = (now / step + 1) * step;
      add_history(now, c);
      log_pending_ = true;
    }
  }
}

TempLabel TempMonitor::label() const {
  if (sensor_error()) return TempLabel::SensorError;
  if (!has_value_) return TempLabel::NoData;
  if (warm_ || value_ > cfg::kTempWarmOn) return TempLabel::TooWarm;
  if (freeze_ || value_ < cfg::kTempFreezeOn) return TempLabel::NearFreezing;
  if (value_ > cfg::kTempWarmLabelAbove) return TempLabel::WarmSwap;
  if (value_ < cfg::kTempCoolBelow) return TempLabel::Cool;
  return TempLabel::Ok;
}

void TempMonitor::add_history(WallTime t, float c) {
  hist_.push_back({t, c});
  const WallTime keep = cfg::kTempChartHours * kHour;
  while (!hist_.empty() && hist_.front().t < t - keep) hist_.pop_front();
  while (hist_.size() > 48 * 12 + 16) hist_.pop_front();
}

bool TempMonitor::take_log_due(WallTime) {
  bool p = log_pending_;
  log_pending_ = false;
  return p;
}
