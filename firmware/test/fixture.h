// A hub on fake storage, with a clock the test drives.
#pragma once
#include <string>

#include "fakes.h"
#include "hub.h"

inline WallTime T(const char* iso) {
  WallTime t = 0;
  timeutil::parse_iso(iso, t);
  return t;
}

struct Rig {
  MemFs flash;
  MemFs sd;
  MemKv kv;
  LogStore store{flash, &sd};
  Hub hub{store, kv};
  WallTime wall = 0;
  MonoMs mono = 1000;
  int sounds_high = 0, sounds_med = 0, sounds_low = 0;

  explicit Rig(const char* start = "2026-12-15 06:00:00", bool with_card = true) {
    sd.present = with_card;
    wall = T(start);
    store.begin(0x1234abcd);
    hub.boot(wall, true, mono, "test");
    tick();
  }
  // Restart the hub on the same storage (power cut and back on).
  void reboot() {
    hub.~Hub();
    store.~LogStore();
    new (&store) LogStore(flash, &sd);
    new (&hub) Hub(store, kv);
    store.begin(0x1234abcd);
    mono = 1000;
    hub.boot(wall, true, mono, "test");
    tick();
  }
  void tick() {
    hub.tick(wall, true, mono);
    for (auto& r : hub.take_requests()) {
      if (r.type == Request::PlaySound) {
        if (r.value == 0) ++sounds_high;
        if (r.value == 1) ++sounds_med;
        if (r.value == 2) ++sounds_low;
      }
    }
  }
  // Move both clocks forward, ticking every `step` seconds.
  void advance(int64_t seconds, int64_t step = 1) {
    for (int64_t s = 0; s < seconds; s += step) {
      int64_t d = std::min(step, seconds - s);
      wall += d;
      mono += d * 1000;
      tick();
    }
  }
  void advance_min(int64_t m) { advance(m * 60, 5); }
  // Wall clock jumps, monotonic does not (a clock change).
  void set_clock(const char* iso) {
    WallTime t = T(iso);
    Civil c = timeutil::to_civil(t);
    hub.set_clock(c, "test");
    wall = t;
    tick();
  }
  void temp(float c, int reads = 3) {
    for (int i = 0; i < reads; ++i) {
      hub.on_temperature(true, c, 50);
      advance(10);
    }
  }
  bool glucose(uint16_t seq, int mgdl, bool control = false, WallTime meter_time = 0) {
    if (!meter_time) meter_time = wall;
    auto pkt = build_glucose_measurement(seq, timeutil::to_civil(meter_time), mgdl, control);
    GlucoseMeasurement m;
    parse_glucose_measurement(pkt.data(), pkt.size(), m);
    bool r = hub.on_glucose(m);
    tick();
    return r;
  }
  bool has_alarm(const std::string& prefix) const {
    for (auto& a : hub.alarms().active())
      if (a.c.id.compare(0, prefix.size(), prefix) == 0) return true;
    return false;
  }
  std::string top_id() const { return hub.alarms().top() ? hub.alarms().top()->c.id : ""; }
  std::string top_sounding() const {
    for (auto& a : hub.alarms().active())
      if (a.sounding) return a.c.id;
    return "";
  }
  int log_count(const std::string& needle) const {
    int n = 0;
    auto it = flash.files.find("events.csv");
    if (it == flash.files.end()) return 0;
    size_t p = 0;
    while ((p = it->second.find(needle, p)) != std::string::npos) {
      ++n;
      p += needle.size();
    }
    return n;
  }
};
