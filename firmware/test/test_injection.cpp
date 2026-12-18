// U5, U6 and R4.3.5: record injection (teacher request, R4.3).
#include "doctest.h"
#include "fixture.h"

TEST_CASE("U5 undo within 10 s removes the injection; after 10 s it cannot") {
  Rig r("2026-12-15 07:05:00");
  std::string msg;
  REQUIRE(r.hub.record_injection(msg));
  CHECK(msg == "Injection recorded: 7:05 AM");
  REQUIRE(r.hub.toast());
  CHECK(r.hub.toast()->undo);
  r.advance(9);
  CHECK(r.hub.undo_injection());
  CHECK(r.hub.injections().empty());
  CHECK(r.log_count("INJECTION_UNDO,2026-12-15 07:05:00") == 1);

  REQUIRE(r.hub.record_injection(msg));
  r.advance(11);
  CHECK_FALSE(r.hub.undo_injection());
  CHECK(r.hub.injections().size() == 1);
}

TEST_CASE("U5b undo uses the monotonic clock, so a clock change cannot extend it") {
  Rig r("2026-12-15 07:05:00");
  std::string msg;
  REQUIRE(r.hub.record_injection(msg));
  r.mono += 11000;  // 11 s pass
  r.set_clock("2026-12-15 07:00:00");  // and the clock is set back 5 min
  CHECK_FALSE(r.hub.undo_injection());
}

TEST_CASE("U6 30 min repeat warning") {
  Rig r("2026-12-15 07:05:00");
  CHECK(r.hub.injection_warning() == "");
  std::string msg;
  r.hub.record_injection(msg);
  r.advance_min(12);
  CHECK(r.hub.injection_warning() ==
        "One was already recorded 12 min ago. Only record again for a second injection.");
  r.advance_min(18);  // 30 min after
  CHECK(r.hub.injection_warning() == "");
}

TEST_CASE("R4.3.5 every confirmed tap is saved once and survives a power cut straight after") {
  Rig r("2026-12-15 07:05:00");
  std::string msg;
  REQUIRE(r.hub.record_injection(msg));
  // Power is cut right after the toast: nothing else runs.
  r.reboot();
  REQUIRE(r.hub.injections().size() == 1);
  CHECK(r.hub.injections()[0] == T("2026-12-15 07:05:00"));
  CHECK(r.log_count("INJECTION,tap") == 1);
  // Undo survives a reboot too.
  REQUIRE(r.hub.record_injection(msg));
  r.advance(3);
  REQUIRE(r.hub.undo_injection());
  r.reboot();
  CHECK(r.hub.injections().size() == 1);
}

TEST_CASE("A failed flash write shows an error and records nothing") {
  Rig r("2026-12-15 07:05:00");
  r.flash.fail_writes = true;
  std::string msg;
  CHECK_FALSE(r.hub.record_injection(msg));
  CHECK(msg == "Could not save. Try again.");
  CHECK(r.hub.injections().empty());
}
