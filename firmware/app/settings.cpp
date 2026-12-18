#include "settings.h"

#include "config_defaults.h"

Settings Settings::defaults() {
  Settings s;
  s.schedule = ScheduleConfig::defaults(DoseOption::C);
  s.glucose_low = cfg::kGlucoseLowDefault;
  s.glucose_high = cfg::kGlucoseHighDefault;
  s.screen_timeout_s = cfg::kScreenTimeoutSecDefault;
  s.cold_caution = cfg::kTempCautionEnabled;
  s.keep_alive = cfg::kKeepAliveDefault;
  s.allow_sleep = cfg::kAllowSleepDefault;
  return s;
}

int Settings::clamp_low(int v) {
  if (v < cfg::kGlucoseLowMin) v = cfg::kGlucoseLowMin;
  if (v > cfg::kGlucoseLowMax) v = cfg::kGlucoseLowMax;
  return v - (v - cfg::kGlucoseLowMin) % cfg::kGlucoseLowStep;
}

int Settings::clamp_high(int v) {
  if (v < cfg::kGlucoseHighMin) v = cfg::kGlucoseHighMin;
  if (v > cfg::kGlucoseHighMax) v = cfg::kGlucoseHighMax;
  return v - (v - cfg::kGlucoseHighMin) % cfg::kGlucoseHighStep;
}

void Settings::load(KeyValueStore& kv) {
  *this = defaults();
  int32_t v;
  if (kv.get_int("opt", v) && v >= 0 && v <= 2) schedule.option = static_cast<DoseOption>(v);
  if (kv.get_int("t0", v)) schedule.slot_min[0] = v;
  if (kv.get_int("t1", v)) schedule.slot_min[1] = v;
  if (kv.get_int("t2", v)) schedule.slot_min[2] = v;
  if (!validate_schedule(schedule).empty()) schedule = ScheduleConfig::defaults(schedule.option);
  if (!validate_schedule(schedule).empty()) schedule = ScheduleConfig::defaults();
  if (kv.get_int("glo", v)) glucose_low = clamp_low(v);
  if (kv.get_int("ghi", v)) glucose_high = clamp_high(v);
  if (kv.get_int("tout", v)) {
    for (int t : kScreenTimeouts)
      if (t == v) screen_timeout_s = v;
  }
  if (kv.get_int("cold", v)) cold_caution = v != 0;
  if (kv.get_int("vol", v) && v >= 1 && v <= 3) alarm_volume = v;
  if (kv.get_int("kalive", v)) keep_alive = v != 0;
  if (kv.get_int("sleep", v)) allow_sleep = v != 0;
}

bool Settings::save(KeyValueStore& kv) const {
  bool ok = true;
  ok &= kv.set_int("opt", static_cast<int>(schedule.option));
  ok &= kv.set_int("t0", schedule.slot_min[0]);
  ok &= kv.set_int("t1", schedule.slot_min[1]);
  ok &= kv.set_int("t2", schedule.slot_min[2]);
  ok &= kv.set_int("glo", glucose_low);
  ok &= kv.set_int("ghi", glucose_high);
  ok &= kv.set_int("tout", screen_timeout_s);
  ok &= kv.set_int("cold", cold_caution ? 1 : 0);
  ok &= kv.set_int("vol", alarm_volume);
  ok &= kv.set_int("kalive", keep_alive ? 1 : 0);
  ok &= kv.set_int("sleep", allow_sleep ? 1 : 0);
  return ok;
}
