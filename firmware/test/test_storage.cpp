// U14 battery, U15 log writer, U16 storage fallback, and time helpers.
#include "battery.h"
#include "doctest.h"
#include "eventlog.h"
#include "fixture.h"

TEST_CASE("U14 battery % from the voltage table; charging detection") {
  CHECK(percent_from_ocv(3.0f) == 0);
  CHECK(percent_from_ocv(2.8f) == 0);
  CHECK(percent_from_ocv(4.2f) == 100);
  CHECK(percent_from_ocv(4.3f) == 100);
  CHECK(percent_from_ocv(3.79f) == 50);
  CHECK(percent_from_ocv(3.67f) == 20);
  for (float v = 3.0f; v < 4.2f; v += 0.01f) CHECK(percent_from_ocv(v) <= percent_from_ocv(v + 0.01f));

  BatteryMonitor b;
  b.sample(true, 3.75f, 400, 0);  // 400 mA load: rest voltage 3.75 + 0.4 x 0.18 = 3.822
  CHECK_FALSE(b.charging());
  CHECK(b.percent() == percent_from_ocv(3.822f));
  b.sample(true, 4.05f, -1500, 60000);  // charging at 1.5 A
  CHECK(b.charging());
  // Smoothing: one minute later it has moved most of the way, not all of it.
  CHECK(b.percent() < percent_from_ocv(3.822f));
  CHECK(b.percent() > percent_from_ocv(4.05f - 1.5f * 0.18f));

  // Low battery at 20 %, clears at 23 % or when charging (decision 5).
  BatteryMonitor c;
  c.sample(true, 3.66f, 0, 0);
  CHECK(c.low());
  c.sample(true, 3.80f, -800, 1000);
  CHECK_FALSE(c.low());
  BatteryMonitor d;
  d.sample(true, 3.68f, 0, 0);  // 22 %
  CHECK_FALSE(d.low());
}

TEST_CASE("U15 log writer survives a cut-off last line") {
  MemFs flash;
  LogStore s(flash, nullptr);
  REQUIRE(s.begin(1));
  REQUIRE(s.append("2026-12-15 07:00:00,BOOT,version=0.1.0\n"));
  // Power cut in the middle of the next line.
  flash.cut_next_append_at = 15;
  CHECK_FALSE(s.append("2026-12-15 07:05:00,INJECTION,tap,dose=2026-12-15 07:00\n"));
  CHECK(flash.files["events.csv"].back() != '\n');
  // Next boot: the cut line is closed off, new lines start clean.
  LogStore s2(flash, nullptr);
  REQUIRE(s2.begin(1));
  REQUIRE(s2.append("2026-12-15 07:06:00,INJECTION,tap,dose=2026-12-15 07:00\n"));
  std::vector<std::string> lines;
  s2.for_each_line([&](const std::string& l) { lines.push_back(l); });
  int good = 0, bad = 0;
  for (auto& l : lines) {
    eventlog::ParsedLine p;
    if (eventlog::parse_line(l, p))
      ++good;
    else if (l != eventlog::kHeader)
      ++bad;
  }
  CHECK(good == 2);
  CHECK(bad == 1);  // the cut fragment, skipped by every reader
  auto notes = s2.take_notes();
  REQUIRE(notes.size() == 1);
  CHECK(notes[0] == "repaired_cut_line file=events.csv");

  // A cut line in the middle of a buffer never breaks the lines around it.
  eventlog::ParsedLine p;
  CHECK_FALSE(eventlog::parse_line("2026-12-15 07:0", p));
  CHECK_FALSE(eventlog::parse_line("2026-12-15 07:05:00,NOT_AN_EVENT,x", p));
  CHECK(eventlog::parse_line("2026-12-15 07:05:00,TEMP,5.2,C,rh=40.0", p));
  CHECK(p.fields[0] == "5.2");
  CHECK(p.get("rh") == "40.0");
  CHECK(eventlog::complete_lines("a\nb\nc") == std::vector<std::string>{"a", "b"});
}

TEST_CASE("U16 storage fallback: no card -> internal flash -> copied to the card later") {
  Rig r("2026-12-15 06:05:00", false);
  CHECK(r.has_alarm("NO_SD"));
  std::string msg;
  r.advance_min(60);
  REQUIRE(r.hub.record_injection(msg));
  r.glucose(1, 120);
  CHECK(r.sd.files.empty());
  CHECK(r.store.pending_bytes() > 0);
  // Card goes in.
  r.sd.present = true;
  r.advance(1);
  CHECK_FALSE(r.has_alarm("NO_SD"));
  REQUIRE(r.sd.files.count("events.csv"));
  const std::string& card = r.sd.files["events.csv"];
  CHECK(card.find("INJECTION,tap") != std::string::npos);
  CHECK(card.find("GLUCOSE,blood,120") != std::string::npos);
  CHECK(card.find("BOOT,") != std::string::npos);
  CHECK(r.store.pending_bytes() == 0);
  // Exactly one header on the card.
  CHECK(card.find(eventlog::kHeader) == 0);
  CHECK(card.find(eventlog::kHeader, 1) == std::string::npos);
  // Card pulled, more events, card back: only the new lines are added.
  r.sd.present = false;
  r.advance(1);
  r.glucose(2, 130);
  r.sd.present = true;
  r.advance(1);
  const std::string& card2 = r.sd.files["events.csv"];
  size_t n120 = 0, pos = 0;
  while ((pos = card2.find("GLUCOSE,blood,120", pos)) != std::string::npos) ++n120, ++pos;
  CHECK(n120 == 1);
  CHECK(card2.find("GLUCOSE,blood,130") != std::string::npos);
  // The app kept working with no card the whole time; the flash copy is complete.
  CHECK(r.log_count("GLUCOSE,blood") == 2);
}

TEST_CASE("U16b a different card gets the full history; the old file on it is kept") {
  Rig r("2026-12-15 06:05:00");
  r.glucose(1, 120);
  MemFs other;
  other.files["events.csv"] = "someone else's log\n";
  r.sd.files.swap(other.files);  // swap in another card
  r.sd.files["events.csv"] = "someone else's log\n";
  r.sd.files.erase("nexusaid_id.txt");
  r.advance(1);
  r.store.sync_to_sd();
  // The store notices on the next mount; simulate the card being re-inserted.
  r.sd.present = false;
  r.advance(1);
  r.sd.present = true;
  r.advance(1);
  CHECK(r.sd.files.count("events_old_1.csv") == 1);
  CHECK(r.sd.files["events.csv"].find("GLUCOSE,blood,120") != std::string::npos);
}

TEST_CASE("U16c rotation keeps the card copy whole") {
  MemFs flash, sd;
  LogStore s(flash, &sd);
  REQUIRE(s.begin(7));
  std::string line(100, 'x');
  int n = 0;
  // About 3.5 MB: three rotations at 1 MB.
  for (; n < 36000; ++n) {
    char b[160];
    snprintf(b, sizeof b, "2026-12-15 07:00:00,LOG_NOTE,n=%06d,%s\n", n, line.c_str());
    REQUIRE(s.append(b));
  }
  CHECK(s.rotations() >= 3);
  const std::string& card = sd.files["events.csv"];
  // Every line exactly once, in order.
  size_t pos = 0;
  int expect = 0, ok = 1;
  while ((pos = card.find("n=", pos)) != std::string::npos) {
    if (atoi(card.c_str() + pos + 2) != expect++) ok = 0;
    pos += 2;
  }
  CHECK(ok == 1);
  CHECK(expect == n);
}

TEST_CASE("U16d a full log (4 MB) is read in small pieces: boot, tail and export") {
  Rig r("2026-12-15 06:05:00");
  r.glucose(1, 120);
  // Three months of lines, as three old files and a nearly full current one.
  std::string file = std::string(eventlog::kHeader) + "\n";
  int per_file = 0;
  while (file.size() < 1000 * 1000) {
    file += "2026-12-01 00:00:00,TEMP,20.0,C,rh=50.0\n";
    ++per_file;
  }
  const std::string first = r.flash.files["events.csv"];
  r.flash.files["events.3.csv"] = first;
  r.flash.files["events.2.csv"] = file;
  r.flash.files["events.1.csv"] = file;
  r.flash.files["events.csv"] = file + "2026-12-15 06:04:00,GLUCOSE,blood,131,mg/dL,seq=2,meter_time=2026-12-15 06:03:00\n";
  r.flash.biggest_read = 0;
  r.reboot();
  CHECK(r.hub.readings().size() == 2);
  CHECK(r.hub.last_seq() == 2);
  // Tail: newest last, across a file edge when asked for more than one file holds.
  auto t = r.store.tail(3);
  REQUIRE(t.size() == 3);
  CHECK(t[2].find("2026-12-15") == 0);  // written after the reboot
  auto all = r.store.tail(per_file + 10);
  CHECK(all.size() == static_cast<size_t>(per_file + 10));
  int beats = 0;
  r.store.set_busy_hook([&] { ++beats; });
  std::string msg;
  REQUIRE(r.hub.export_log(msg));
  CHECK(beats > 100);  // the watchdog is fed all along
  const std::string& out = r.sd.files["nexusaid_log_2026-12-15.csv"];
  size_t n = 0;
  for (size_t p = out.find(",TEMP,20.0"); p != std::string::npos; p = out.find(",TEMP,20.0", p + 1)) ++n;
  CHECK(n == static_cast<size_t>(3 * per_file));
  CHECK(out.find(eventlog::kHeader, 1) == std::string::npos);  // one header only
  CHECK(r.flash.biggest_read <= 16 * 1024);
}

TEST_CASE("Export log copies everything to a dated file (R5.6)") {
  Rig r("2026-12-15 06:05:00");
  r.glucose(1, 120);
  std::string msg;
  REQUIRE(r.hub.export_log(msg));
  CHECK(msg == "Saved nexusaid_log_2026-12-15.csv to the SD card.");
  CHECK(r.sd.files["nexusaid_log_2026-12-15.csv"].find("GLUCOSE,blood,120") != std::string::npos);
  r.sd.present = false;
  r.advance(1);
  CHECK_FALSE(r.hub.export_log(msg));
  CHECK(msg == "No SD card. Put a card in and try again.");
}

TEST_CASE("Settings and schedule survive power off (R4.2.6)") {
  Rig r("2026-12-15 06:05:00");
  ScheduleConfig c = ScheduleConfig::defaults(DoseOption::B);
  c.slot_min[0] = 6 * 60 + 30;
  REQUIRE(r.hub.save_schedule(c) == "");
  r.hub.set_screen_timeout(120);
  r.hub.set_cold_caution(false);
  r.reboot();
  CHECK(r.hub.settings().schedule == c);
  CHECK(r.hub.settings().screen_timeout_s == 120);
  CHECK_FALSE(r.hub.settings().cold_caution);
  CHECK(r.log_count("SCHEDULE_SAVED,option=B,6:30AM,8:00PM") == 1);
  // Test mode is never kept across a restart.
  r.hub.set_test_mode(true);
  r.reboot();
  CHECK_FALSE(r.hub.test_mode());
}

TEST_CASE("Time helpers") {
  WallTime t = T("2026-12-15 07:05:09");
  CHECK(timeutil::iso(t) == "2026-12-15 07:05:09");
  CHECK(timeutil::time12(t) == "7:05 AM");
  CHECK(timeutil::hm12(0) == "12:00 AM");
  CHECK(timeutil::hm12(12 * 60) == "12:00 PM");
  CHECK(timeutil::date_short(t) == "Tue 15 Dec");
  CHECK(timeutil::when(t, t + 3600) == "Today 7:05 AM");
  CHECK(timeutil::when(t, t + kDay) == "Yesterday 7:05 AM");
  CHECK(timeutil::ago(t, t + 30) == "just now");
  CHECK(timeutil::ago(t, t + 125 * 60) == "2 h 5 min ago");
  CHECK(timeutil::ago(t, t + 3 * kDay) == "3 days ago");
  CHECK(timeutil::ago(t, t - 10) == "later than the hub clock");
  WallTime x;
  CHECK(timeutil::parse_iso("2026-02-29 00:00:00", x) == false);  // not a leap year
  CHECK(timeutil::parse_iso("2028-02-29 23:59", x));
  CHECK(timeutil::iso(x) == "2028-02-29 23:59:00");
  for (WallTime d = T("2000-01-01 00:00:00"); d < T("2099-12-31 00:00:00"); d += 37 * kDay + 3601) {
    Civil c = timeutil::to_civil(d);
    REQUIRE(timeutil::from_civil(c) == d);
  }
}
