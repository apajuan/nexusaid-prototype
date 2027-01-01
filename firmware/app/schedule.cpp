#include "schedule.h"

#include <algorithm>

#include "config_defaults.h"

ScheduleConfig ScheduleConfig::defaults(DoseOption opt) {
  ScheduleConfig c;
  c.option = opt;
  for (int i = 0; i < 3; ++i) c.slot_min[i] = cfg::kDefaultSlotMin[i];
  return c;
}

std::vector<int> ScheduleConfig::active_slots() const {
  switch (option) {
    case DoseOption::A: return {0};
    case DoseOption::B: return {0, 2};
    default: return {0, 1, 2};
  }
}

std::vector<int> ScheduleConfig::active_times() const {
  std::vector<int> t;
  for (int s : active_slots()) t.push_back(slot_min[s]);
  std::sort(t.begin(), t.end());
  return t;
}

bool ScheduleConfig::operator==(const ScheduleConfig& o) const {
  return option == o.option && slot_min[0] == o.slot_min[0] && slot_min[1] == o.slot_min[1] &&
         slot_min[2] == o.slot_min[2];
}

const char* option_letter(DoseOption o) { return o == DoseOption::A ? "A" : o == DoseOption::B ? "B" : "C"; }
const char* option_name(DoseOption o) {
  return o == DoseOption::A ? "1 dose a day" : o == DoseOption::B ? "2 doses a day" : "3 doses a day";
}
const char* slot_name(int s) { return s == 0 ? "Morning" : s == 1 ? "Midday" : "Evening"; }

std::string validate_schedule(const ScheduleConfig& c) {
  std::vector<int> slots = c.active_slots();
  for (int s : slots) {
    int m = c.slot_min[s];
    if (m < 0 || m >= 1440) return "A dose time is outside the day.";
    if (m % cfg::kTimeStepMin != 0) return "Dose times must be on a 15 minute step.";
  }
  // Slots must stay in their own order (Morning before Midday before Evening).
  for (size_t k = 1; k < slots.size(); ++k) {
    if (c.slot_min[slots[k]] - c.slot_min[slots[k - 1]] < cfg::kMinGapMin)
      return "Keep the doses in order and at least 2 hours apart.";
  }
  // Gap 2: the gap from the last dose to tomorrow's first dose counts too.
  if (slots.size() > 1) {
    int wrap = c.slot_min[slots.front()] + 1440 - c.slot_min[slots.back()];
    if (wrap < cfg::kMinGapMin) return "The last dose must be at least 2 hours before the next day's first dose.";
  }
  return "";
}

std::string DoseOccurrence::key() const { return timeutil::iso(time).substr(0, 16); }

namespace {

struct Occ {
  int slot;
  WallTime t;
};

// Every dose time from day (d0 - 1) to (d1 + 1), sorted. Windows need the
// neighbour on each side, so one extra day is added at both ends.
std::vector<Occ> raw_occurrences(const ScheduleConfig& c, WallTime d0, WallTime d1) {
  std::vector<Occ> v;
  std::vector<int> slots = c.active_slots();
  std::sort(slots.begin(), slots.end(), [&](int a, int b) { return c.slot_min[a] < c.slot_min[b]; });
  for (WallTime d = d0 - kDay; d <= d1 + kDay; d += kDay)
    for (int s : slots) v.push_back({s, d + c.slot_min[s] * kMinute});
  return v;
}

void fill_state(DoseOccurrence& o, const std::vector<WallTime>& inj, WallTime now) {
  auto it = std::lower_bound(inj.begin(), inj.end(), o.window_start);
  if (it != inj.end() && *it < o.window_end) {
    o.taken = true;
    o.taken_at = *it;
  }
  const WallTime due_end = o.time + cfg::kMissedAfterMin * kMinute;
  if (o.taken)
    o.state = DoseState::Taken;
  else if (now < o.window_start)
    o.state = DoseState::Later;
  else if (now < o.time)
    o.state = DoseState::Soon;
  else if (now < due_end)
    o.state = DoseState::Due;
  else
    o.state = DoseState::Missed;
  o.due_alarm = !o.taken && now >= o.time && now < due_end;
  o.missed_alarm = !o.taken && now >= due_end && now < o.window_end;
}

}  // namespace

std::vector<DoseOccurrence> dose_occurrences(const ScheduleConfig& c, const std::vector<WallTime>& inj, WallTime now,
                                             WallTime from, WallTime to) {
  std::vector<DoseOccurrence> out;
  std::vector<Occ> raw = raw_occurrences(c, timeutil::day_start(from), timeutil::day_start(to));
  for (size_t i = 0; i + 1 < raw.size(); ++i) {
    DoseOccurrence o;
    o.slot = raw[i].slot;
    o.time = raw[i].t;
    o.window_start = raw[i].t - cfg::kWindowBeforeMin * kMinute;
    o.window_end = raw[i + 1].t - cfg::kWindowBeforeMin * kMinute;
    if (o.window_end <= from || o.window_start >= to) continue;
    fill_state(o, inj, now);
    out.push_back(o);
  }
  return out;
}

std::vector<DoseOccurrence> doses_today(const ScheduleConfig& c, const std::vector<WallTime>& inj, WallTime now) {
  const WallTime d = timeutil::day_start(now);
  std::vector<DoseOccurrence> all = dose_occurrences(c, inj, now, d - kDay, d + 2 * kDay);
  std::vector<DoseOccurrence> out;
  for (auto& o : all)
    if (o.time >= d && o.time < d + kDay) out.push_back(o);
  return out;
}

std::vector<DoseOccurrence> dose_alarms(const ScheduleConfig& c, const std::vector<WallTime>& inj, WallTime now) {
  std::vector<DoseOccurrence> out;
  for (auto& o : dose_occurrences(c, inj, now, now, now + 1))
    if (o.due_alarm || o.missed_alarm) out.push_back(o);
  return out;
}

bool dose_for_injection(const ScheduleConfig& c, WallTime t, DoseOccurrence& out) {
  std::vector<WallTime> none;
  for (auto& o : dose_occurrences(c, none, t, t, t + 1)) {
    if (t >= o.window_start && t < o.window_end) {
      out = o;
      return true;
    }
  }
  return false;
}

WallTime next_dose_time(const ScheduleConfig& c, const std::vector<WallTime>& inj, WallTime now) {
  for (auto& o : dose_occurrences(c, inj, now, now, now + 2 * kDay))
    if (!o.taken && o.time > now) return o.time;
  return 0;
}

int step_slot_time(int m, int delta) {
  m += delta;
  if (m < 0) m = 0;
  if (m > 1440 - cfg::kTimeStepMin) m = 1440 - cfg::kTimeStepMin;
  return m;
}
