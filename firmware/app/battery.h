// Battery percent from the INA219 (R4.7.4).
#pragma once
#include "timeutil.h"

// Open-circuit voltage to percent for one Li-ion cell (or cells in parallel).
// 3.0 V = 0 %, 4.2 V = 100 % (R4.7.4). The points in between follow a typical
// 18650 discharge curve at low current. [estimate]
int percent_from_ocv(float volts);

class BatteryMonitor {
 public:
  // bus_v: INA219 bus voltage. current_ma: positive = leaving the pack (load),
  // negative = going into the pack (charging).
  void sample(bool ok, float bus_v, float current_ma, MonoMs now);

  bool ok() const { return ok_; }
  int percent() const { return percent_; }
  bool charging() const { return charging_; }
  float volts() const { return bus_v_; }
  float current_ma() const { return current_ma_; }
  float ocv() const { return ocv_; }
  bool low() const { return low_; }  // below 20 % and not charging (decision 5)

 private:
  bool ok_ = false;
  bool have_ = false;
  float bus_v_ = 0, current_ma_ = 0, ocv_ = 0;
  float smooth_ = 0;
  MonoMs last_ = 0;
  int percent_ = 0;
  bool charging_ = false;
  bool low_ = false;
};
