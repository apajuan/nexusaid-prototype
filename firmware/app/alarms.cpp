#include "alarms.h"

#include <algorithm>

#include "config_defaults.h"

const char* level_name(AlarmLevel l) {
  switch (l) {
    case AlarmLevel::High: return "high";
    case AlarmLevel::Medium: return "medium";
    case AlarmLevel::Low: return "low";
    default: return "info";
  }
}

int AlarmManager::silence_minutes(AlarmLevel l) {
  return l == AlarmLevel::High ? cfg::kSilenceHighMin : cfg::kSilenceOtherMin;
}

bool AlarmManager::missed_dose_in_burst(MonoMs age) {
  const MonoMs every = static_cast<MonoMs>(cfg::kMissedBurstEveryMin) * 60000;
  if (age < every) return false;
  return age % every < static_cast<MonoMs>(cfg::kMissedBurstSec) * 1000;
}

bool AlarmManager::missed_dose_audible(MonoMs age) {
  return age < static_cast<MonoMs>(cfg::kMissedLoudMin) * 60000 || missed_dose_in_burst(age);
}

static bool before(const ActiveAlarm& a, const ActiveAlarm& b) {
  if (a.c.kind != b.c.kind) return static_cast<int>(a.c.kind) < static_cast<int>(b.c.kind);
  return a.since < b.since;
}

void AlarmManager::update(std::vector<AlarmCondition> conds, MonoMs now, Output& out) {
  // 1. Clear alarms that are no longer true.
  for (auto it = active_.begin(); it != active_.end();) {
    bool still = std::any_of(conds.begin(), conds.end(), [&](const AlarmCondition& c) { return c.id == it->c.id; });
    if (!still) {
      out.logs.push_back({"ALARM_CLEAR", {it->c.id}});
      it = active_.erase(it);
    } else {
      ++it;
    }
  }
  // 2. Add new ones, refresh text of existing ones.
  for (auto& c : conds) {
    auto it = std::find_if(active_.begin(), active_.end(), [&](const ActiveAlarm& a) { return a.c.id == c.id; });
    if (it == active_.end()) {
      ActiveAlarm a;
      a.c = c;
      a.since = now;
      LogEntry e{"ALARM_ON", {c.id, std::string("level=") + level_name(c.level)}};
      if (c.test_mode) e.fields.push_back("test_mode");
      out.logs.push_back(e);
      active_.push_back(a);
    } else {
      it->c.title = c.title;
      it->c.detail = c.detail;
      it->c.offer_record = c.offer_record;
      it->c.no_bursts = c.no_bursts;
    }
  }
  std::stable_sort(active_.begin(), active_.end(), before);

  // 3. Which ones make sound now.
  for (auto& a : active_) {
    bool was = a.sounding;
    if (a.c.level == AlarmLevel::Info)
      a.sounding = false;
    else if (a.c.level == AlarmLevel::Low)
      a.sounding = !a.beeped_once && now >= a.silenced_until;
    else if (a.c.kind == AlarmKind::MissedDose)
      a.sounding = now >= a.silenced_until && (a.c.no_bursts ? now - a.since < static_cast<MonoMs>(cfg::kMissedLoudMin) * 60000
                                                               : missed_dose_audible(now - a.since));
    else
      a.sounding = now >= a.silenced_until;
    if (a.sounding && !was) out.wake_screen = true;  // R4.6.5
  }

  // 4. The top sounding alarm sets the pattern (R4.6.3).
  ActiveAlarm* top = nullptr;
  for (auto& a : active_)
    if (a.sounding) {
      top = &a;
      break;
    }
  if (!top) {
    last_top_sounding_.clear();
    return;
  }
  bool play = false;
  if (top->c.id != last_top_sounding_) {
    play = true;  // a new top alarm sounds at once
  } else if (top->c.level == AlarmLevel::High) {
    play = now - last_beep_ >= cfg::kRepeatHighSec * 1000;
  } else if (top->c.kind == AlarmKind::MissedDose && !top->c.no_bursts && missed_dose_in_burst(now - top->since)) {
    play = now - last_beep_ >= cfg::kMissedBurstRepeatMs;
  } else if (top->c.level == AlarmLevel::Medium) {
    play = now - last_beep_ >= cfg::kRepeatMediumSec * 1000;
  }
  last_top_sounding_ = top->c.id;
  if (play) {
    out.play = static_cast<int>(top->c.level);
    last_beep_ = now;
    if (top->c.level == AlarmLevel::Low) {
      top->beeped_once = true;
      top->sounding = false;
    }
  }
}

void AlarmManager::silence(MonoMs now, Output& out) {
  for (auto& a : active_) {
    if (!a.sounding) continue;
    int min = silence_minutes(a.c.level);
    a.silenced_until = now + static_cast<MonoMs>(min) * 60000;
    a.sounding = false;
    if (a.c.level == AlarmLevel::Low) a.beeped_once = true;
    out.logs.push_back({"ALARM_SILENCED", {a.c.id, "min=" + std::to_string(min)}});
  }
  last_top_sounding_.clear();
}

bool AlarmManager::any_sounding() const {
  return std::any_of(active_.begin(), active_.end(), [](const ActiveAlarm& a) { return a.sounding; });
}

const ActiveAlarm* AlarmManager::find(const std::string& id) const {
  for (auto& a : active_)
    if (a.c.id == id) return &a;
  return nullptr;
}
