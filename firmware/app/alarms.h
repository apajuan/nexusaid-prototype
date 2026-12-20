// Alarm list, order, sound and silence (R4.6, decisions 7 and 8, gap 3).
#pragma once
#include <string>
#include <vector>

#include "eventlog.h"
#include "timeutil.h"

enum class AlarmLevel : uint8_t { High = 0, Medium = 1, Low = 2, Info = 3 };
const char* level_name(AlarmLevel l);  // high / medium / low / info

// Rank: lower number wins (R4.6.1 with decision 8 added).
enum class AlarmKind : uint8_t {
  GlucoseLow = 1,     // high
  TempWarm = 2,       // high
  TempFreezing = 3,   // high
  MissedDose = 4,     // medium
  GlucoseHigh = 5,    // medium
  DoseDue = 6,        // low
  TempCaution = 7,    // low, decision 8: below Dose due, above Battery low
  BatteryLow = 8,     // low
  ClockNotSet = 9,    // low [gap]: dose reminders cannot run without the time
  TempSensor = 10,    // info (R4.5.6)
  Storage = 11,       // info (R4.6.1 item 7)
  MeterNotice = 12,   // info [gap]: e.g. newest reading was already old
};

struct AlarmCondition {
  std::string id;      // unique per instance, e.g. GLUCOSE_LOW:seq=52
  AlarmKind kind = AlarmKind::Storage;
  AlarmLevel level = AlarmLevel::Info;
  std::string title;   // short, shown in the banner
  std::string detail;  // one line of advice
  bool offer_record = false;  // show the Record injection button
  bool test_mode = false;     // raised from a control reading in test mode (decision 1)
  bool no_bursts = false;     // missed dose past midnight: no more 30 min reminders (decision 11)
};

struct ActiveAlarm {
  AlarmCondition c;
  MonoMs since = 0;
  MonoMs silenced_until = 0;  // monotonic, so a clock change cannot shorten or stretch it (R4.6.7)
  bool beeped_once = false;   // low level alarms beep once
  bool sounding = false;
};

class AlarmManager {
 public:
  struct Output {
    bool wake_screen = false;
    int play = -1;  // AlarmLevel to play now, or -1
    std::vector<LogEntry> logs;
  };

  // Give the full list of conditions that are true right now.
  void update(std::vector<AlarmCondition> conds, MonoMs now, Output& out);
  // Silence button. Gap 3: pauses every alarm that is sounding now, each for
  // its own time (15 min high, 30 min others). An alarm that turns on later
  // still sounds at once.
  void silence(MonoMs now, Output& out);

  const std::vector<ActiveAlarm>& active() const { return active_; }  // sorted, top first
  const ActiveAlarm* top() const { return active_.empty() ? nullptr : &active_.front(); }
  bool any_sounding() const;
  const ActiveAlarm* find(const std::string& id) const;
  // For the alarm test in Settings and the self-test: play without an alarm.
  static int silence_minutes(AlarmLevel l);
  // Decision 10: is a missed dose alarm in a sounding part of its cycle,
  // `age` ms after it started? (first 5 min, then 15 s every 30 min)
  static bool missed_dose_audible(MonoMs age);
  static bool missed_dose_in_burst(MonoMs age);

 private:
  std::vector<ActiveAlarm> active_;
  std::string last_top_sounding_;
  MonoMs last_beep_ = 0;
  bool beeped_ever_ = false;
};
