// U1 to U4: dose schedule (teacher request, R4.2) and gaps 1 and 2.
#include "doctest.h"
#include "fixture.h"
#include "schedule.h"

static std::vector<int> times(DoseOption o) { return ScheduleConfig::defaults(o).active_times(); }

TEST_CASE("U1 options A/B/C give the right default dose times") {
  CHECK(times(DoseOption::A) == std::vector<int>{7 * 60});
  CHECK(times(DoseOption::B) == std::vector<int>{7 * 60, 20 * 60});
  CHECK(times(DoseOption::C) == std::vector<int>{7 * 60, 12 * 60, 20 * 60});
  Settings s = Settings::defaults();
  CHECK(s.schedule.option == DoseOption::C);
  CHECK(validate_schedule(s.schedule) == "");
}

TEST_CASE("U2 time edits: 15 min steps, order kept, 2 h gap enforced") {
  ScheduleConfig c = ScheduleConfig::defaults(DoseOption::C);
  CHECK(step_slot_time(7 * 60, 15) == 7 * 60 + 15);
  CHECK(step_slot_time(7 * 60, -60) == 6 * 60);
  CHECK(step_slot_time(10, -60) == 0);
  CHECK(step_slot_time(23 * 60 + 30, 60) == 23 * 60 + 45);

  c.slot_min[1] = 8 * 60 + 45;  // 1 h 45 min after 7:00
  CHECK(validate_schedule(c) == "Keep the doses in order and at least 2 hours apart.");
  c.slot_min[1] = 9 * 60;  // exactly 2 h: allowed
  CHECK(validate_schedule(c) == "");
  c.slot_min[1] = 6 * 60;  // out of order
  CHECK(validate_schedule(c) != "");
  c = ScheduleConfig::defaults(DoseOption::C);
  c.slot_min[0] = 7 * 60 + 10;  // not on a 15 min step
  CHECK(validate_schedule(c) != "");

  // Gap 2: the gap across midnight counts too.
  ScheduleConfig b = ScheduleConfig::defaults(DoseOption::B);
  b.slot_min[0] = 60;           // 1:00 AM
  b.slot_min[2] = 23 * 60 + 30; // 11:30 PM -> only 1 h 30 min to tomorrow's 1:00 AM
  CHECK(validate_schedule(b) == "The last dose must be at least 2 hours before the next day's first dose.");
  b.slot_min[2] = 23 * 60;  // exactly 2 h
  CHECK(validate_schedule(b) == "");

  // An unused slot (Midday in option B) is not checked.
  b = ScheduleConfig::defaults(DoseOption::B);
  b.slot_min[1] = 7 * 60 + 15;
  CHECK(validate_schedule(b) == "");
}

TEST_CASE("U3 dose window: 61, 60, 59 min before; between doses; last dose of the day") {
  ScheduleConfig c = ScheduleConfig::defaults(DoseOption::C);  // 7:00, 12:00, 20:00
  DoseOccurrence o;
  // 61 min before 7:00 belongs to yesterday's 20:00 dose (gap 2: window runs past midnight).
  REQUIRE(dose_for_injection(c, T("2026-12-15 05:59:00"), o));
  CHECK(o.key() == "2026-12-14 20:00");
  // Exactly 60 min before counts for 7:00.
  REQUIRE(dose_for_injection(c, T("2026-12-15 06:00:00"), o));
  CHECK(o.key() == "2026-12-15 07:00");
  REQUIRE(dose_for_injection(c, T("2026-12-15 06:01:00"), o));
  CHECK(o.key() == "2026-12-15 07:00");
  // Between doses: up to 60 min before the next dose counts for the earlier one.
  REQUIRE(dose_for_injection(c, T("2026-12-15 10:59:00"), o));
  CHECK(o.key() == "2026-12-15 07:00");
  REQUIRE(dose_for_injection(c, T("2026-12-15 11:00:00"), o));
  CHECK(o.key() == "2026-12-15 12:00");
  // Last dose: a late tap after midnight still counts for it (gap 2).
  REQUIRE(dose_for_injection(c, T("2026-12-15 23:45:00"), o));
  CHECK(o.key() == "2026-12-15 20:00");
  REQUIRE(dose_for_injection(c, T("2026-12-16 00:30:00"), o));
  CHECK(o.key() == "2026-12-15 20:00");

  // Every minute of a day belongs to exactly one window (windows tile the day).
  for (WallTime t = T("2026-12-15 00:00:00"); t < T("2026-12-16 00:00:00"); t += 60) {
    int hits = 0;
    for (auto& d : dose_occurrences(c, {}, t, t - kDay, t + kDay))
      if (t >= d.window_start && t < d.window_end) ++hits;
    REQUIRE(hits == 1);
  }

  // Option A: one window of a full day.
  ScheduleConfig a = ScheduleConfig::defaults(DoseOption::A);
  REQUIRE(dose_for_injection(a, T("2026-12-16 05:59:00"), o));
  CHECK(o.key() == "2026-12-15 07:00");
}

TEST_CASE("U4 due at dose time, missed at +30 min, cleared by a counted tap") {
  Rig r("2026-12-15 06:50:00");
  CHECK_FALSE(r.has_alarm("DOSE_DUE"));
  r.advance_min(10);  // 7:00
  CHECK(r.has_alarm("DOSE_DUE:2026-12-15 07:00"));
  CHECK(r.sounds_low == 1);  // low level beeps once
  r.advance_min(29);
  CHECK(r.has_alarm("DOSE_DUE"));
  CHECK_FALSE(r.has_alarm("MISSED_DOSE"));
  r.advance_min(1);  // 7:30
  CHECK_FALSE(r.has_alarm("DOSE_DUE"));
  CHECK(r.has_alarm("MISSED_DOSE:2026-12-15 07:00"));
  CHECK(r.sounds_med >= 1);
  std::string msg;
  REQUIRE(r.hub.record_injection(msg));
  r.tick();
  CHECK_FALSE(r.has_alarm("MISSED_DOSE"));
  CHECK(r.log_count("ALARM_CLEAR,MISSED_DOSE:2026-12-15 07:00") == 1);
  auto today = r.hub.doses_today();
  REQUIRE(today.size() == 3);
  CHECK(today[0].state == DoseState::Taken);
  CHECK(today[1].state == DoseState::Later);
}

TEST_CASE("Gap 1: a missed dose alarm ends when the next dose window opens") {
  Rig r("2026-12-15 07:29:00");
  r.advance_min(1);
  CHECK(r.has_alarm("MISSED_DOSE:2026-12-15 07:00"));
  r.advance(T("2026-12-15 10:59:00") - r.wall, 30);
  CHECK(r.has_alarm("MISSED_DOSE:2026-12-15 07:00"));
  r.advance_min(1);  // 11:00 = 60 min before 12:00
  CHECK_FALSE(r.has_alarm("MISSED_DOSE:2026-12-15 07:00"));
  auto today = r.hub.doses_today();
  CHECK(today[0].state == DoseState::Missed);  // still shown as missed on Home
}

TEST_CASE("Gap 1 sound (decision 10): 5 min of beeps, then a 15 s alarm every 30 min") {
  Rig r("2026-12-15 07:29:00");
  r.advance(60, 1);  // 7:30: missed
  REQUIRE(r.has_alarm("MISSED_DOSE:2026-12-15 07:00"));
  CHECK(r.hub.alarms().any_sounding());
  int m0 = r.sounds_med;
  r.advance(5 * 60 - 1, 1);  // 7:30 to 7:35: a beep every 10 s
  CHECK(r.sounds_med - m0 >= 29);
  CHECK(r.sounds_med - m0 <= 31);
  r.advance(2, 1);  // 7:35:01
  CHECK_FALSE(r.hub.alarms().any_sounding());
  CHECK(r.has_alarm("MISSED_DOSE"));  // banner and missed mark stay
  int m1 = r.sounds_med;
  r.advance(T("2026-12-15 07:59:59") - r.wall, 1);
  CHECK(r.sounds_med == m1);  // quiet until 30 min after it started
  r.advance(1, 1);  // 8:00:00 burst starts
  CHECK(r.hub.alarms().any_sounding());
  r.advance(15, 1);  // 8:00:15 burst over
  CHECK_FALSE(r.hub.alarms().any_sounding());
  int burst = r.sounds_med - m1;
  CHECK(burst >= 14);
  CHECK(burst <= 16);
  int m2 = r.sounds_med;
  r.advance(T("2026-12-15 08:30:20") - r.wall, 1);  // second burst at 8:30
  CHECK(r.sounds_med - m2 >= 14);
  CHECK(r.sounds_med - m2 <= 16);
  // A counted tap clears it at any time.
  std::string msg;
  REQUIRE(r.hub.record_injection(msg));
  r.tick();
  CHECK_FALSE(r.has_alarm("MISSED_DOSE"));
}

TEST_CASE("Gap 1 sound: Silence during a burst keeps it quiet for 30 min, then bursts go on") {
  Rig r("2026-12-15 07:30:00");
  r.tick();
  r.advance(T("2026-12-15 08:00:05") - r.wall, 1);  // in the first burst
  REQUIRE(r.hub.alarms().any_sounding());
  r.hub.silence_alarms();
  r.tick();
  CHECK_FALSE(r.hub.alarms().any_sounding());
  int m0 = r.sounds_med;
  r.advance(T("2026-12-15 08:30:04") - r.wall, 1);  // 8:30 burst falls inside the silence
  CHECK(r.sounds_med == m0);
  r.advance(T("2026-12-15 08:30:10") - r.wall, 1);  // silence ended 8:30:05, burst still running
  CHECK(r.hub.alarms().any_sounding());
}

TEST_CASE("Gap 2 (decision 11): the last dose's 30 min reminders stop at midnight; the banner stays") {
  Rig r("2026-12-15 20:29:00");  // option C: last dose 8:00 PM, next window opens 6:00 AM
  r.advance(60, 1);              // 20:30 missed
  REQUIRE(r.has_alarm("MISSED_DOSE:2026-12-15 20:00"));
  r.advance(T("2026-12-15 23:30:05") - r.wall, 1);  // a burst before midnight still sounds
  CHECK(r.hub.alarms().any_sounding());
  int m0 = r.sounds_med;
  r.advance(T("2026-12-16 05:59:00") - r.wall, 5);  // the night: bursts due at 00:00, 00:30, ... stay quiet
  CHECK(r.sounds_med - m0 <= 10);  // only what was left of the 23:30 burst
  CHECK(r.has_alarm("MISSED_DOSE:2026-12-15 20:00"));  // banner stays all night
  r.advance(120, 5);  // 06:01: the next window opened at 06:00, the alarm ends
  CHECK_FALSE(r.has_alarm("MISSED_DOSE:2026-12-15 20:00"));
}

TEST_CASE("Gap 2: last dose of the day keeps its missed alarm past midnight") {
  Rig r("2026-12-15 23:00:00");
  ScheduleConfig c = ScheduleConfig::defaults(DoseOption::B);
  c.slot_min[2] = 23 * 60 + 45;  // 11:45 PM
  REQUIRE(r.hub.save_schedule(c) == "");
  r.advance_min(45);  // 23:45 due
  CHECK(r.has_alarm("DOSE_DUE:2026-12-15 23:45"));
  r.advance_min(30);  // 00:15 next day: missed, not lost at midnight
  CHECK(r.has_alarm("MISSED_DOSE:2026-12-15 23:45"));
  std::string msg;
  r.hub.record_injection(msg);  // 00:15, counts for the 23:45 dose
  r.tick();
  CHECK_FALSE(r.has_alarm("MISSED_DOSE"));
  CHECK(r.log_count("dose=2026-12-15 23:45") == 1);
}

TEST_CASE("No dose logic while the clock is not set (R4.8.2)") {
  MemFs flash, sd;
  MemKv kv;
  LogStore st(flash, &sd);
  st.begin(1);
  Hub h(st, kv);
  h.boot(946684800 /* 2000-01-01 */, true, 0, "test");
  h.tick(946684800 + 7 * 3600, true, 1000);
  bool clock_alarm = false, dose_alarm = false;
  for (auto& a : h.alarms().active()) {
    if (a.c.id == "CLOCK_NOT_SET") clock_alarm = true;
    if (a.c.id.find("DOSE") != std::string::npos) dose_alarm = true;
  }
  CHECK(clock_alarm);
  CHECK_FALSE(dose_alarm);
  std::string why;
  CHECK_FALSE(h.can_record_injection(why));
}

TEST_CASE("After a power cut without a clock chip the last time is only a suggestion") {
  Rig r("2026-12-15 06:00:00");
  CHECK(r.hub.remembered_time() == T("2026-12-15 06:00:00"));
  r.advance_min(65);  // 7:05, the 7:00 dose is due
  CHECK(r.has_alarm("DOSE_DUE"));

  // Back on, and the clock is not known.
  Hub h(r.store, r.kv);
  h.boot(946684800 /* 2000-01-01 */, false, 0, "test");
  for (int s = 1; s < 3600; ++s) h.tick(946684800 + s, false, s * 1000);
  const WallTime last = h.remembered_time();
  CHECK(last <= T("2026-12-15 07:05:00"));
  CHECK(last >= T("2026-12-15 06:55:00"));  // at most 10 minutes behind
  CHECK_FALSE(h.clock_valid());
  bool clock_alarm = false, dose_alarm = false;
  for (auto& a : h.alarms().active()) {
    if (a.c.id == "CLOCK_NOT_SET") clock_alarm = true;
    if (a.c.id.find("DOSE") != std::string::npos) dose_alarm = true;
  }
  CHECK(clock_alarm);
  CHECK_FALSE(dose_alarm);
  std::string why;
  CHECK_FALSE(h.can_record_injection(why));

  // Setting the clock back is remembered at once.
  CHECK(h.set_clock(timeutil::to_civil(T("2026-12-14 20:30:00")), "test"));
  CHECK(h.remembered_time() == T("2026-12-14 20:30:00"));
}
