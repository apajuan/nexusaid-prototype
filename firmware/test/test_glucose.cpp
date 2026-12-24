// U12, U13: meter sync and packet parsing (R4.4).
#include "doctest.h"
#include "fixture.h"
#include "glucose.h"

#include <cstring>

TEST_CASE("U12 meter sync: records after a gap arrive once each, in order; duplicates ignored") {
  Rig r("2026-12-15 09:00:00");
  CHECK(r.glucose(51, 112));
  // Meter Bluetooth off; three tests taken; then the meter sends 52..54,
  // and resends 53 (as after a dropped link).
  CHECK(r.glucose(52, 120, false, T("2026-12-15 09:10:00")));
  CHECK(r.glucose(53, 130, false, T("2026-12-15 09:20:00")));
  CHECK_FALSE(r.glucose(53, 130, false, T("2026-12-15 09:20:00")));
  CHECK(r.glucose(54, 140, false, T("2026-12-15 09:30:00")));
  CHECK_FALSE(r.glucose(51, 112));
  REQUIRE(r.hub.readings().size() == 4);
  for (size_t i = 0; i < 4; ++i) CHECK(r.hub.readings()[i].seq == 51 + i);
  CHECK(r.hub.last_seq() == 54);
  CHECK(r.log_count(",GLUCOSE,") == 4);
  // The next RACP request asks for 55 and up.
  auto req = racp::request_from(r.hub.last_seq() + 1);
  CHECK(req == std::vector<uint8_t>{0x01, 0x03, 0x01, 55, 0});
  CHECK(racp::request_from(0) == std::vector<uint8_t>{0x01, 0x01});
  // After a power cut, the same records are still known: no doubles.
  r.reboot();
  CHECK(r.hub.last_seq() == 54);
  CHECK_FALSE(r.glucose(54, 140, false, T("2026-12-15 09:30:00")));
  CHECK(r.glucose(55, 150));
  CHECK(r.hub.readings().size() == 5);
}

TEST_CASE("U12b meter memory reset: sequence numbers start again") {
  Rig r("2026-12-15 09:00:00");
  r.glucose(300, 100);
  r.hub.on_meter_reset(1);
  CHECK(r.hub.last_seq() == 0);
  CHECK(r.glucose(1, 110));
  r.reboot();
  CHECK(r.hub.last_seq() == 1);
  CHECK(r.hub.readings().size() == 2);
}

TEST_CASE("U12c a cleared meter memory is fetched from the start; what is new comes in once") {
  Rig r("2026-12-15 09:00:00");
  r.glucose(1, 100, false, T("2026-12-14 08:00:00"));
  r.glucose(300, 105, false, T("2026-12-15 08:00:00"));
  r.hub.on_meter_reset(3);  // three tests since the memory was cleared
  CHECK(r.hub.last_seq() == 0);
  CHECK(r.glucose(1, 110, false, T("2026-12-15 08:20:00")));  // same number, other test
  CHECK(r.glucose(2, 120, false, T("2026-12-15 08:30:00")));
  CHECK(r.glucose(3, 130, false, T("2026-12-15 08:40:00")));
  CHECK(r.hub.last_seq() == 3);
  r.reboot();
  CHECK(r.hub.last_seq() == 3);
  CHECK(r.hub.readings().size() == 5);
  CHECK_FALSE(r.glucose(2, 120, false, T("2026-12-15 08:30:00")));
}

TEST_CASE("U12d forget the meter, pair it again: old records are not doubled, also after a restart") {
  Rig r("2026-12-15 09:00:00");
  for (int i = 0; i < 5; ++i) r.glucose(static_cast<uint16_t>(51 + i), 100 + i, false, T("2026-12-15 08:00:00") + i * 60);
  r.hub.on_meter_sync_done(5, true, "");
  r.hub.forget_meter();
  CHECK(r.hub.last_seq() == 0);
  r.reboot();
  CHECK(r.hub.last_seq() == 0);
  for (int i = 0; i < 5; ++i)
    CHECK_FALSE(r.glucose(static_cast<uint16_t>(51 + i), 100 + i, false, T("2026-12-15 08:00:00") + i * 60));
  r.hub.on_meter_sync_done(5, true, "");
  CHECK(r.log_count(",GLUCOSE,") == 5);
  CHECK(r.log_count("sync_done,new=5") == 1);
  CHECK(r.log_count("sync_done,new=0,last_seq=55") == 1);
  // The meter stays on and is asked again: nothing to tell, no new line.
  r.hub.on_meter_sync_done(0, true, "");
  CHECK(r.log_count("sync_done") == 2);
  // The place to continue from is known after a restart, so not everything is sent again.
  r.reboot();
  CHECK(r.hub.last_seq() == 55);
  CHECK(r.hub.readings().size() == 5);
}

TEST_CASE("U12e power cut while a reading is being saved: the meter is asked for it again") {
  Rig r("2026-12-15 09:00:00");
  r.glucose(51, 112);
  r.flash.cut_next_append_at = 20;  // power goes in the middle of the line for 52
  r.glucose(52, 48, false, T("2026-12-15 08:58:00"));
  r.reboot();
  CHECK(r.hub.readings().size() == 1);
  CHECK(r.hub.last_seq() == 51);  // so the next request is ">= 52"
  CHECK(r.glucose(52, 48, false, T("2026-12-15 08:58:00")));
  CHECK(r.has_alarm("GLUCOSE_LOW:seq=52"));
}

TEST_CASE("U12f a record without a value is noted once, then skipped") {
  Rig r("2026-12-15 09:00:00");
  GlucoseMeasurement m;
  m.seq = 60;
  m.has_value = false;
  CHECK_FALSE(r.hub.on_glucose(m));
  CHECK_FALSE(r.hub.on_glucose(m));
  CHECK(r.hub.last_seq() == 60);
  CHECK(r.log_count("record_without_value") == 1);
}

TEST_CASE("U13 SFLOAT parsing and unit conversion") {
  double v;
  REQUIRE(sfloat_to_double(0xB076, v));  // mantissa 0x076 = 118, exponent 0xB = -5
  CHECK(v == doctest::Approx(118e-5));
  REQUIRE(sfloat_to_double(0xC041, v));  // 65 x 10^-4 = 6.5 mmol/L as mol/L
  CHECK(v == doctest::Approx(6.5e-3));
  REQUIRE(sfloat_to_double(0x0FFF, v));  // mantissa -1, exponent 0
  CHECK(v == doctest::Approx(-1));
  CHECK_FALSE(sfloat_to_double(0x07FF, v));  // NaN
  CHECK_FALSE(sfloat_to_double(0x0800, v));  // NRes
  CHECK_FALSE(sfloat_to_double(0x07FE, v));  // +INF
  CHECK_FALSE(sfloat_to_double(0x0802, v));  // -INF
  CHECK(mgdl_to_sfloat_kgl(118) == 0xB076);
  CHECK(mgdl_to_sfloat_kgl(600) == 0xB258);

  // Full packet, kg/L, with time offset, capillary blood from finger.
  Civil t{2026, 12, 15, 7, 4, 12};
  auto p = build_glucose_measurement(52, t, 118, false, 60);
  GlucoseMeasurement m;
  REQUIRE(parse_glucose_measurement(p.data(), p.size(), m));
  CHECK(m.seq == 52);
  CHECK(m.mgdl == doctest::Approx(118));
  CHECK_FALSE(m.unit_mol);
  CHECK(m.type == 0x01);
  CHECK_FALSE(m.is_control());
  CHECK(m.time_offset_min == 60);
  CHECK(timeutil::iso(m.meter_time) == "2026-12-15 08:04:12");

  // mol/L packet: 6.5 mmol/L -> 117.1 mg/dL -> 117.
  auto q = build_glucose_measurement(53, t, 117, false, 0, true);
  REQUIRE(parse_glucose_measurement(q.data(), q.size(), m));
  CHECK(m.unit_mol);
  CHECK(m.mgdl == doctest::Approx(6.5 * 18.0156));
  GlucoseReading rd = reading_from_measurement(m, T("2026-12-15 07:05:00"), true, 0);
  CHECK(rd.mgdl == 117);
  CHECK(rd.src == "6.5 mmol/L");

  // Control solution type 0x0A.
  auto c = build_glucose_measurement(54, t, 105, true);
  REQUIRE(parse_glucose_measurement(c.data(), c.size(), m));
  CHECK(m.is_control());

  // Control marked only by sample location 0x4 ("control solution"), type left as blood.
  auto c2 = build_glucose_measurement(55, t, 105, false);
  c2[c2.size() - 1] = static_cast<uint8_t>((0x4 << 4) | 0x1);
  REQUIRE(parse_glucose_measurement(c2.data(), c2.size(), m));
  CHECK(m.type == 0x01);
  CHECK(m.is_control());

  // A real-world style packet with status annunciation and context flag.
  const uint8_t raw[] = {0x1B, 0x37, 0x00, 0xEA, 0x07, 12, 15, 7, 4, 12, 0x00, 0x00,
                         0x76, 0xB0, 0x11, 0x00, 0x00};
  REQUIRE(parse_glucose_measurement(raw, sizeof raw, m));
  CHECK(m.seq == 0x37);
  CHECK(m.has_status);
  CHECK(m.context_follows);
  CHECK(m.mgdl == doctest::Approx(118));

  // Broken packets are refused.
  CHECK_FALSE(parse_glucose_measurement(raw, 5, m));
  uint8_t bad[sizeof raw];
  memcpy(bad, raw, sizeof raw);
  bad[5] = 13;  // month 13
  CHECK_FALSE(parse_glucose_measurement(bad, sizeof bad, m));
}

TEST_CASE("U13b LO/HI on screen, raw number in the log (decision 6)") {
  CHECK(glucose_display(19) == "LO");
  CHECK(glucose_display(20) == "20");
  CHECK(glucose_display(600) == "600");
  CHECK(glucose_display(601) == "HI");
  Rig r("2026-12-15 09:00:00");
  r.glucose(90, 15);
  CHECK(r.log_count("GLUCOSE,blood,15,mg/dL,seq=90") == 1);
  CHECK(r.hub.alarms().top()->c.title == "Low glucose LO mg/dL");
}

TEST_CASE("RACP responses") {
  racp::Response rs;
  const uint8_t ok[] = {0x06, 0x00, 0x01, 0x01};
  REQUIRE(racp::parse_response(ok, 4, rs));
  CHECK(rs.req_opcode == 0x01);
  CHECK(rs.code == racp::kSuccess);
  const uint8_t none[] = {0x06, 0x00, 0x01, 0x06};
  REQUIRE(racp::parse_response(none, 4, rs));
  CHECK(rs.code == racp::kNoRecords);
  const uint8_t num[] = {0x05, 0x00, 0x2A, 0x00};
  REQUIRE(racp::parse_response(num, 4, rs));
  CHECK(rs.count == 42);
}

TEST_CASE("Glucose status labels and limits (gap 4)") {
  CHECK(glucose_status(69, 70, 250) == GlucoseStatus::Low);
  CHECK(glucose_status(70, 70, 250) == GlucoseStatus::InTarget);
  CHECK(glucose_status(181, 70, 250) == GlucoseStatus::AboveTarget);
  CHECK(glucose_status(251, 70, 250) == GlucoseStatus::High);
  CHECK(Settings::clamp_low(40) == 55);
  CHECK(Settings::clamp_low(120) == 100);
  CHECK(Settings::clamp_low(67) == 65);
  CHECK(Settings::clamp_high(100) == 180);
  CHECK(Settings::clamp_high(500) == 400);
  Rig r("2026-12-15 09:00:00");
  r.hub.set_glucose_limits(50, 170);
  CHECK(r.hub.settings().glucose_low == 55);
  CHECK(r.hub.settings().glucose_high == 180);
  r.reboot();
  CHECK(r.hub.settings().glucose_low == 55);
}
