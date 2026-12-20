#include "battery.h"

#include <cmath>

#include "config_defaults.h"

namespace {
struct Pt {
  float v;
  float pct;
};
// Typical 18650 rest voltage vs state of charge. [estimate]
const Pt kTable[] = {{3.00f, 0},  {3.30f, 2},  {3.50f, 5},  {3.62f, 10}, {3.67f, 20}, {3.71f, 30}, {3.75f, 40},
                     {3.79f, 50}, {3.85f, 60}, {3.92f, 70}, {4.00f, 80}, {4.10f, 90}, {4.20f, 100}};
}  // namespace

int percent_from_ocv(float v) {
  const int n = sizeof kTable / sizeof kTable[0];
  if (v <= kTable[0].v) return 0;
  if (v >= kTable[n - 1].v) return 100;
  for (int i = 1; i < n; ++i) {
    if (v <= kTable[i].v) {
      const Pt& a = kTable[i - 1];
      const Pt& b = kTable[i];
      float p = a.pct + (v - a.v) * (b.pct - a.pct) / (b.v - a.v);
      return static_cast<int>(std::lround(p));
    }
  }
  return 100;
}

void BatteryMonitor::sample(bool ok, float bus_v, float current_ma, MonoMs now) {
  ok_ = ok;
  if (!ok) return;
  bus_v_ = bus_v;
  current_ma_ = current_ma;
  charging_ = current_ma < cfg::kChargingBelowmA;
  // Undo the drop across cells, fuse and shunt to estimate the rest voltage.
  // While charging the current is negative, so this pulls the reading down.
  ocv_ = bus_v + (current_ma / 1000.0f) * cfg::kPackPathOhms;
  if (!have_) {
    smooth_ = ocv_;
    have_ = true;
  } else {
    float dt = static_cast<float>(now - last_) / 1000.0f;
    if (dt < 0) dt = 0;
    float k = 1.0f - std::exp(-dt / cfg::kBatterySmoothTauSec);
    smooth_ += (ocv_ - smooth_) * k;
  }
  last_ = now;
  percent_ = percent_from_ocv(smooth_);
  if (charging_)
    low_ = false;
  else if (!low_ && percent_ < cfg::kBatteryLowPercent)
    low_ = true;
  else if (low_ && percent_ >= cfg::kBatteryLowClearPercent)
    low_ = false;
}
