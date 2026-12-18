// Dose schedule (R4.2, teacher request) and dose windows.
//
// Gap 1 and 2 (see docs/GAPS.md): the schedule is treated as a loop that runs
// across midnight. Each dose owns one window:
//   starts 60 min before the dose time,
//   ends 60 min before the NEXT dose time, which may be tomorrow's first dose.
// Windows touch end to end, so every injection belongs to exactly one dose.
// "Dose due" runs from the dose time for 30 min. "Missed dose" runs from
// +30 min until the window ends, or until an injection that counts is recorded.
#pragma once
#include <string>
#include <vector>

#include "timeutil.h"

enum class DoseOption : uint8_t { A = 0, B = 1, C = 2 };

struct ScheduleConfig {
  DoseOption option = DoseOption::C;
  int slot_min[3] = {7 * 60, 12 * 60, 20 * 60};  // Morning, Midday, Evening

  static ScheduleConfig defaults(DoseOption opt = DoseOption::C);
  // Slot indexes in use: A = {0}, B = {0, 2}, C = {0, 1, 2}.
  std::vector<int> active_slots() const;
  // Active times in minutes after midnight, sorted.
  std::vector<int> active_times() const;
  bool operator==(const ScheduleConfig& o) const;
};

const char* option_letter(DoseOption o);
const char* option_name(DoseOption o);  // "1 dose a day" ...
const char* slot_name(int slot);         // Morning / Midday / Evening

// Returns "" if the config can be saved, otherwise the reason in plain words.
std::string validate_schedule(const ScheduleConfig& c);

enum class DoseState : uint8_t { Later, Soon, Due, Missed, Taken };

struct DoseOccurrence {
  int slot = 0;                 // 0..2
  WallTime time = 0;            // dose time
  WallTime window_start = 0;    // time - 60 min
  WallTime window_end = 0;      // next dose time - 60 min (exclusive)
  bool taken = false;
  WallTime taken_at = 0;
  DoseState state = DoseState::Later;
  bool due_alarm = false;       // "Dose due" is active
  bool missed_alarm = false;    // "Missed dose" is active
  std::string key() const;      // "2026-12-15 07:00", stable id for alarms and logs
};

// All dose occurrences whose window overlaps [from, to), in time order.
// injections must be sorted ascending.
std::vector<DoseOccurrence> dose_occurrences(const ScheduleConfig& c, const std::vector<WallTime>& injections,
                                             WallTime now, WallTime from, WallTime to);

// Today's doses for the Home screen (dose time falls on today's date).
std::vector<DoseOccurrence> doses_today(const ScheduleConfig& c, const std::vector<WallTime>& injections,
                                        WallTime now);

// Occurrences that currently have an alarm (due or missed). Includes a dose
// from yesterday whose missed window runs past midnight.
std::vector<DoseOccurrence> dose_alarms(const ScheduleConfig& c, const std::vector<WallTime>& injections,
                                        WallTime now);

// Which dose (if any) an injection at time t counts for.
bool dose_for_injection(const ScheduleConfig& c, WallTime t, DoseOccurrence& out);

// Next dose time strictly after now that is not yet taken.
WallTime next_dose_time(const ScheduleConfig& c, const std::vector<WallTime>& injections, WallTime now);

// Schedule editor steps (-60, -15, +15, +60). Keeps the time inside the day.
int step_slot_time(int minutes, int delta);
