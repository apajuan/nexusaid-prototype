// U7 to U11: alarm order, glucose rules, temperature, silence, clock changes.
#include "doctest.h"
#include "fixture.h"
#include "config_defaults.h"
#include "sound_patterns.h"

TEST_CASE("U7 alarm order: low glucose beats everything, including missed dose") {
  Rig r("2026-12-15 07:31:00");  // 7:00 dose is missed
  r.temp(31.0f);                 // too warm (high)
  r.hub.on_battery(true, 3.55f, 300);  // low battery
  r.glucose(10, 300);            // high glucose (medium)
  CHECK(r.has_alarm("MISSED_DOSE"));
  CHECK(r.has_alarm("TEMP_WARM"));
  CHECK(r.has_alarm("GLUCOSE_HIGH"));
  CHECK(r.has_alarm("BATTERY_LOW"));
  CHECK(r.top_id() == "TEMP_WARM");
  r.glucose(11, 55);  // low glucose
  CHECK(r.top_id() == "GLUCOSE_LOW:seq=11");
  // Full order of what is left.
  std::vector<std::string> order;
  for (auto& a : r.hub.alarms().active()) order.push_back(a.c.id.substr(0, a.c.id.find(':')));
  CHECK(order == std::vector<std::string>{"GLUCOSE_LOW", "TEMP_WARM", "MISSED_DOSE", "BATTERY_LOW"});
}

TEST_CASE("U7b order with the 4 C caution (decision 8): below Dose due, above Battery low") {
  Rig r("2026-12-15 07:00:00");
  r.hub.on_battery(true, 3.55f, 300);
  r.temp(3.5f);
  std::vector<std::string> order;
  for (auto& a : r.hub.alarms().active()) order.push_back(a.c.id.substr(0, a.c.id.find(':')));
  CHECK(order == std::vector<std::string>{"DOSE_DUE", "TEMP_COLD", "BATTERY_LOW"});
}

TEST_CASE("U8 glucose alarm ignores control solution and readings 2 h old or more") {
  Rig r("2026-12-15 09:00:00");
  r.glucose(1, 50, true);  // control
  CHECK_FALSE(r.has_alarm("GLUCOSE_LOW"));
  r.glucose(2, 50);  // blood
  CHECK(r.has_alarm("GLUCOSE_LOW:seq=2"));
  r.advance(2 * 3600 - 10, 10);
  CHECK(r.has_alarm("GLUCOSE_LOW:seq=2"));
  r.advance(10);  // exactly 2 h
  CHECK_FALSE(r.has_alarm("GLUCOSE_LOW"));
  // A newer control reading does not let an older blood reading count again.
  r.glucose(3, 120);
  r.glucose(4, 40, true);
  CHECK_FALSE(r.has_alarm("GLUCOSE"));
}

TEST_CASE("U8b decision 2: age is from the hub receive time, so a fast meter clock still alarms") {
  Rig r("2026-12-15 09:00:00");
  r.glucose(5, 60, false, T("2026-12-15 09:01:00"));  // meter clock 1 min ahead
  CHECK(r.has_alarm("GLUCOSE_LOW:seq=5"));
}

TEST_CASE("U8c decision 12: a reading over 2 h old on arrival alarms if it is low, not if it is high") {
  Rig r("2026-12-15 09:00:00");
  r.glucose(6, 300, false, T("2026-12-15 06:30:00"));
  r.hub.on_meter_sync_done(1, true, "");
  r.tick();
  CHECK_FALSE(r.has_alarm("GLUCOSE"));
  CHECK(r.has_alarm("OLD_READING:seq=6"));
  r.glucose(7, 50, false, T("2026-12-15 06:35:00"));
  CHECK_FALSE(r.has_alarm("GLUCOSE_LOW"));  // more records may still be coming
  r.hub.on_meter_sync_done(1, true, "");
  r.tick();
  CHECK(r.has_alarm("GLUCOSE_LOW:seq=7"));
  CHECK(r.hub.alarms().any_sounding());
  CHECK_FALSE(r.has_alarm("OLD_READING"));
  r.glucose(8, 50, false, T("2026-12-15 07:30:00"));  // 1.5 h old: an ordinary low, no waiting
  CHECK(r.has_alarm("GLUCOSE_LOW:seq=8"));
}

TEST_CASE("U8c2 a long history with old lows in it sounds only for the newest reading") {
  Rig r("2026-12-15 09:00:00");
  for (int i = 0; i < 40; ++i)
    r.glucose(static_cast<uint16_t>(1 + i), i % 2 ? 50 : 120, false, T("2026-12-10 08:00:00") + i * 3600);
  CHECK(r.log_count("ALARM_ON,GLUCOSE") == 0);
  CHECK(r.log_count("OLD_READING") == 0);
  CHECK(r.sounds_high == 0);
  r.hub.on_meter_sync_done(40, true, "");
  r.tick();
  CHECK(r.log_count("ALARM_ON,GLUCOSE_LOW") == 1);
  CHECK(r.has_alarm("GLUCOSE_LOW:seq=40"));
  // The link drops without a word: the low must still sound.
  Rig q("2026-12-15 09:00:00");
  q.glucose(1, 50, false, T("2026-12-15 05:00:00"));
  q.advance(58);
  CHECK_FALSE(q.has_alarm("GLUCOSE_LOW"));
  q.advance(5);
  CHECK(q.has_alarm("GLUCOSE_LOW:seq=1"));
}

TEST_CASE("U8d decision 1: test mode lets control readings alarm, logged as test mode") {
  Rig r("2026-12-15 09:00:00");
  r.hub.set_test_mode(true);
  r.glucose(8, 40, true);
  CHECK(r.has_alarm("GLUCOSE_LOW:seq=8"));
  CHECK(r.log_count("ALARM_ON,GLUCOSE_LOW:seq=8,level=high,test_mode") == 1);
  // Test mode turns itself off after 60 min.
  r.advance_min(61);
  CHECK_FALSE(r.hub.test_mode());
  CHECK_FALSE(r.has_alarm("GLUCOSE_LOW"));
}

TEST_CASE("U8e a control reading taken before test mode was on never alarms") {
  Rig r("2026-12-15 09:00:00");
  r.glucose(9, 40, true);
  CHECK_FALSE(r.has_alarm("GLUCOSE_LOW"));
  r.hub.set_test_mode(true);
  r.advance_min(1);
  CHECK_FALSE(r.has_alarm("GLUCOSE_LOW"));
  r.glucose(10, 42, true);
  CHECK(r.has_alarm("GLUCOSE_LOW:seq=10"));
  CHECK(r.log_count("GLUCOSE,control,42,mg/dL,seq=10") == 1);
}

TEST_CASE("U9 temperature hysteresis at 30 / 29.5 and 2 / 2.5, and the 4 C caution") {
  Rig r("2026-12-15 09:00:00");
  r.temp(30.0f);
  CHECK_FALSE(r.has_alarm("TEMP_WARM"));  // must be above 30
  r.temp(30.1f);
  CHECK(r.has_alarm("TEMP_WARM"));
  r.temp(29.6f);
  CHECK(r.has_alarm("TEMP_WARM"));  // still on until below 29.5
  r.temp(29.4f, 1);
  CHECK_FALSE(r.has_alarm("TEMP_WARM"));

  r.temp(3.9f);
  CHECK(r.has_alarm("TEMP_COLD"));
  r.temp(1.9f);
  CHECK(r.has_alarm("TEMP_FREEZING"));
  CHECK_FALSE(r.has_alarm("TEMP_COLD"));  // freezing replaces the caution
  r.temp(2.4f);
  CHECK(r.has_alarm("TEMP_FREEZING"));
  r.temp(2.6f, 1);
  CHECK_FALSE(r.has_alarm("TEMP_FREEZING"));
  CHECK(r.has_alarm("TEMP_COLD"));
  r.temp(4.4f);
  CHECK(r.has_alarm("TEMP_COLD"));
  r.temp(4.6f, 1);
  CHECK_FALSE(r.has_alarm("TEMP_COLD"));

  // The caution can be turned off (decision 8).
  r.hub.set_cold_caution(false);
  r.temp(3.0f);
  CHECK_FALSE(r.has_alarm("TEMP_COLD"));

  // One bad read does not start an alarm.
  r.temp(20.0f);
  r.temp(45.0f, 1);
  r.temp(20.0f, 1);
  CHECK_FALSE(r.has_alarm("TEMP_WARM"));
}

TEST_CASE("R4.5.6 sensor error: no stale value, info alert") {
  Rig r("2026-12-15 09:00:00");
  r.temp(31.0f);
  CHECK(r.has_alarm("TEMP_WARM"));
  for (int i = 0; i < 3; ++i) {
    r.hub.on_temperature(false, 0, 0);
    r.advance(10);
  }
  CHECK(r.hub.temp().sensor_error());
  CHECK_FALSE(r.hub.temp().has_value());
  CHECK(r.has_alarm("TEMP_SENSOR"));
  CHECK_FALSE(r.has_alarm("TEMP_WARM"));
}

TEST_CASE("U10 silence: 15 min for high, 30 min for others; comes back if still true") {
  Rig r("2026-12-15 07:31:00");  // missed dose (medium)
  r.glucose(20, 50);              // low glucose (high)
  CHECK(r.hub.alarms().any_sounding());
  r.hub.silence_alarms();  // gap 3: silences every sounding alarm
  r.tick();
  CHECK_FALSE(r.hub.alarms().any_sounding());
  CHECK(r.log_count("ALARM_SILENCED,GLUCOSE_LOW:seq=20,min=15") == 1);
  CHECK(r.log_count("ALARM_SILENCED,MISSED_DOSE:2026-12-15 07:00,min=30") == 1);
  r.advance_min(14);
  CHECK_FALSE(r.hub.alarms().any_sounding());
  r.advance_min(1);
  CHECK(r.top_sounding() == "GLUCOSE_LOW:seq=20");
  r.glucose(21, 110);  // low is over
  r.hub.silence_alarms();
  r.tick();
  CHECK_FALSE(r.has_alarm("GLUCOSE_LOW"));
  // Missed dose: silenced 30 min from its first silence at 7:31. Its next
  // 15 s burst (decision 10) is 30 min after it started, at 8:01.
  r.advance(T("2026-12-15 08:01:05") - r.wall, 1);
  CHECK(r.top_sounding() == "MISSED_DOSE:2026-12-15 07:00");
}

TEST_CASE("U10b gap 3: an alarm that starts during a silence sounds at once") {
  Rig r("2026-12-15 07:31:00");
  r.hub.silence_alarms();
  r.tick();
  int before = r.sounds_high;
  r.glucose(30, 50);
  CHECK(r.top_sounding() == "GLUCOSE_LOW:seq=30");
  CHECK(r.sounds_high == before + 1);
}

TEST_CASE("U10c beep timing: high every 5 s, medium every 10 s") {
  Rig r("2026-12-15 07:31:00");  // missed dose only
  int m0 = r.sounds_med;
  r.advance(30, 1);
  CHECK(r.sounds_med - m0 == 3);
  r.glucose(40, 50);
  int h0 = r.sounds_high;
  r.advance(30, 1);
  CHECK(r.sounds_high - h0 == 6);
}

TEST_CASE("U11 clock set forward and back during a silence and a dose window") {
  Rig r("2026-12-15 07:31:00");
  r.glucose(50, 50);
  r.hub.silence_alarms();
  r.tick();
  // Clock set forward 3 h: the silence still lasts 15 real minutes.
  r.set_clock("2026-12-15 10:31:00");
  CHECK(r.has_alarm("MISSED_DOSE:2026-12-15 07:00"));
  CHECK_FALSE(r.hub.alarms().any_sounding());
  r.advance_min(10);
  CHECK_FALSE(r.hub.alarms().find("GLUCOSE_LOW:seq=50")->sounding);
  r.advance_min(5);
  CHECK(r.hub.alarms().find("GLUCOSE_LOW:seq=50")->sounding);
  // The glucose reading's age follows real time, not the clock jump: 15 min old.
  CHECK(r.has_alarm("GLUCOSE_LOW:seq=50"));
  // Clock set back to before the dose window: the missed alarm goes, and comes back on time.
  r.set_clock("2026-12-15 05:00:00");
  CHECK_FALSE(r.has_alarm("MISSED_DOSE:2026-12-15 07:00"));
  r.advance(T("2026-12-15 07:30:00") - r.wall, 30);
  CHECK(r.has_alarm("MISSED_DOSE:2026-12-15 07:00"));
  CHECK(r.log_count("TIME_SET") == 2);
}

TEST_CASE("U11b a glucose reading from before a reboot keeps its age across a clock change") {
  Rig r("2026-12-15 09:00:00");
  r.glucose(60, 50);
  r.advance_min(30);
  r.reboot();
  CHECK(r.has_alarm("GLUCOSE_LOW:seq=60"));  // 30 min old by wall time
  r.set_clock("2026-12-15 08:00:00");        // clock set back 1.5 h
  CHECK(r.has_alarm("GLUCOSE_LOW:seq=60"));
  r.advance_min(89);
  CHECK(r.has_alarm("GLUCOSE_LOW:seq=60"));
  r.advance_min(2);
  CHECK_FALSE(r.has_alarm("GLUCOSE_LOW:seq=60"));
}

TEST_CASE("R4.6.5 a sounding alarm wakes the screen; R4.7.1 first touch only wakes") {
  Rig r("2026-12-15 06:05:00");  // between dose windows: no alarms
  r.advance(61);
  CHECK_FALSE(r.hub.screen_on());
  CHECK_FALSE(r.hub.on_touch());  // wake only
  CHECK(r.hub.screen_on());
  CHECK(r.hub.on_touch());
  r.advance(61);
  CHECK_FALSE(r.hub.screen_on());
  r.glucose(70, 50);
  CHECK(r.hub.screen_on());
}

TEST_CASE("R4.6.6 every alarm on, silence and clear is logged") {
  Rig r("2026-12-15 09:00:00");
  r.glucose(80, 50);
  r.hub.silence_alarms();
  r.glucose(81, 100);
  CHECK(r.log_count("ALARM_ON,GLUCOSE_LOW:seq=80") == 1);
  CHECK(r.log_count("ALARM_SILENCED,GLUCOSE_LOW:seq=80") == 1);
  CHECK(r.log_count("ALARM_CLEAR,GLUCOSE_LOW:seq=80") == 1);
}

TEST_CASE("No SD card is an info alert with no sound") {
  Rig r("2026-12-15 06:05:00", false);
  CHECK(r.has_alarm("NO_SD"));
  CHECK_FALSE(r.hub.alarms().any_sounding());
}

TEST_CASE("Beep patterns: the levels differ by rhythm alone (active buzzer, decision 9)") {
  auto beeps = [](AlarmLevel l) {
    int n = 0, on = 0;
    const BeepStep* p = sound::pattern(l, n);
    REQUIRE(n > 0);
    CHECK(p[0].on);
    CHECK(p[n - 1].on);
    for (int i = 0; i < n; ++i) {
      on += p[i].on;
      if (i) CHECK(p[i].on != p[i - 1].on);  // a gap between every two beeps
    }
    return on;
  };
  CHECK(beeps(AlarmLevel::High) == 5);
  CHECK(beeps(AlarmLevel::Medium) == 3);
  CHECK(beeps(AlarmLevel::Low) == 1);
  // A pattern must end before its next repeat, or it would be cut short.
  CHECK(sound::pattern_ms(AlarmLevel::High) < cfg::kRepeatHighSec * 1000);
  CHECK(sound::pattern_ms(AlarmLevel::Medium) < cfg::kMissedBurstRepeatMs);
}
