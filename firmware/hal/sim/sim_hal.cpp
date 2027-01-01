#include "sim_hal.h"

#include "config_defaults.h"

#include <sys/stat.h>

#include <cmath>
#include <cstdio>
#include <fstream>

namespace sim {

World& world() {
  static World w;
  return w;
}

void World::advance(MonoMs ms) {
  mono += ms;
  // The pocket sensor follows the air around it with about a 2 minute lag.
  float k = 1.0f - std::exp(-static_cast<float>(ms) / 120000.0f);
  sensor_c += (env_c - sensor_c) * k;
  // Battery: about 2.5 % an hour on, 30 % an hour charging (as in the browser simulator).
  float h = static_cast<float>(ms) / 3600000.0f;
  battery_pct += charger ? 30.0f * h : -2.5f * h;
  if (battery_pct > 100) battery_pct = 100;
  if (battery_pct < 0) battery_pct = 0;
}

bool Rtc::read(Civil& c, bool& lost) {
  World& w = world();
  if (!w.rtc_present) return false;
  c = timeutil::to_civil(w.rtc_now());
  lost = w.rtc_lost_power;
  return true;
}

bool Rtc::write(const Civil& c) {
  World& w = world();
  if (!w.rtc_present) return false;
  w.rtc_base = timeutil::from_civil(c);
  w.rtc_base_mono = w.mono;
  w.rtc_lost_power = false;
  return true;
}

bool Temp::read(float& c, float& rh) {
  World& w = world();
  if (!w.sht_present) return false;
  c = std::round(w.sensor_c * 100.0f) / 100.0f;
  rh = 45.0f;
  return true;
}

bool Battery::read(float& v, float& ma) {
  World& w = world();
  // Inverse of the hub's table, plus the drop under a 450 mA load.
  static const float pv[][2] = {{0, 3.00f},  {2, 3.30f},  {5, 3.50f},  {10, 3.62f}, {20, 3.67f},
                                {30, 3.71f}, {40, 3.75f}, {50, 3.79f}, {60, 3.85f}, {70, 3.92f},
                                {80, 4.00f}, {90, 4.10f}, {100, 4.20f}};
  float p = w.battery_pct, ocv = 4.2f;
  for (int i = 1; i < 13; ++i)
    if (p <= pv[i][0]) {
      ocv = pv[i - 1][1] + (p - pv[i - 1][0]) * (pv[i][1] - pv[i - 1][1]) / (pv[i][0] - pv[i - 1][0]);
      break;
    }
  ma = w.charger ? -1500.0f : 450.0f;
  v = ocv - ma / 1000.0f * cfg::kPackPathOhms;
  return true;
}

void Sound::play(AlarmLevel l) {
  world().sounds.push_back(level_name(l));
  if (!quiet) printf("[sound] %s\n", level_name(l));
}

// ---------------- Meter ----------------

void Meter::set_state(MeterState s, const std::string& d) {
  shown_ = s;
  if (ev_.state) ev_.state(s, d);
}

bool Meter::begin(const Events& ev) {
  ev_ = ev;
  if (ev_.bonded) ev_.bonded(world().meter_bonded);
  set_state(world().meter_bonded ? MeterState::Waiting : MeterState::NotPaired);
  return true;
}

void Meter::pair_scan() {
  st_ = Scanning;
  scan_until_ = world().mono + 30000;
  step_at_ = world().mono + 800;
  set_state(MeterState::Scanning);
}

void Meter::pair_connect(const std::string&) {
  st_ = Connecting;
  step_at_ = world().mono + 1000;
  set_state(MeterState::Connecting);
}

void Meter::pair_cancel() {
  st_ = Idle;
  set_state(world().meter_bonded ? MeterState::Waiting : MeterState::NotPaired);
}

void Meter::passkey(uint32_t pin) {
  pin_ = pin;
  st_ = PinCheck;
  step_at_ = world().mono + 800;
  set_state(MeterState::Connecting);
}

void Meter::forget() {
  world().meter_bonded = false;
  st_ = Idle;
  if (ev_.bonded) ev_.bonded(false);
  set_state(MeterState::NotPaired);
}

void Meter::selftest_scan(int seconds) {
  scan_until_ = world().mono + seconds * 1000;
  step_at_ = world().mono + 1200;
  st_ = Scanning;
}

void Meter::poll() {
  World& w = world();
  if (st_ == Scanning && w.mono >= step_at_ && w.meter_on) {
    if (ev_.found) ev_.found({"Accu-Chek, serial 06123456", "C8:2E:47:12:34:56", -58});
    step_at_ = w.mono + 2000;
  }
  if (st_ == Scanning && w.mono >= scan_until_) {
    st_ = Idle;
    set_state(w.meter_bonded ? MeterState::Waiting : MeterState::NotPaired);
  }
  if (st_ == Connecting && w.mono >= step_at_) {
    printf("[meter] the meter shows PIN %06u\n", static_cast<unsigned>(kPin));
    st_ = WaitPin;
    set_state(MeterState::NeedPasskey);
  }
  if (st_ == PinCheck && w.mono >= step_at_) {
    st_ = Idle;
    if (pin_ == kPin) {
      w.meter_bonded = true;
      if (ev_.bonded) ev_.bonded(true);
      set_state(MeterState::Waiting);
      sync_at_ = w.mono + 500;
    } else {
      set_state(MeterState::Error, "wrong PIN, try again");
    }
  }
  // Like the real meter: after a test it advertises, the hub connects and
  // asks for records newer than its last one.
  if (!w.meter_bonded || !w.meter_on || st_ != Idle) {
    sync_at_ = 0;
    return;
  }
  std::vector<World::Rec> pend;
  for (const auto& r : w.meter_mem)
    if (r.seq > last_seq_) pend.push_back(r);
  if (pend.empty()) {
    sync_at_ = 0;
    if (shown_ != MeterState::Waiting) set_state(MeterState::Waiting);
    return;
  }
  if (!sync_at_) {
    sync_at_ = w.mono + 1500;
    set_state(MeterState::Syncing);
    return;
  }
  if (w.mono < sync_at_) return;
  int n = 0;
  for (const auto& r : pend) {
    auto pkt = build_glucose_measurement(r.seq, timeutil::to_civil(r.t), r.mgdl, r.control);
    GlucoseMeasurement m;
    if (parse_glucose_measurement(pkt.data(), pkt.size(), m) && ev_.measurement) {
      ev_.measurement(m);
      ++n;
    }
    last_seq_ = r.seq;
  }
  if (ev_.sync_done) ev_.sync_done(n, true, "");
  sync_at_ = 0;
  set_state(MeterState::Waiting);
}

// ---------------- Board ----------------

std::vector<uint8_t> Board::i2c_scan_sensors() {
  World& w = world();
  std::vector<uint8_t> v;
  v.push_back(0x40);
  if (w.sht_present) v.push_back(0x44);
  if (w.rtc_present) {
    v.push_back(0x57);
    v.push_back(0x68);
  }
  return v;
}

bool Board::sd_selftest(std::string& d) {
  if (!world().sd_present) {
    d = "No card found.";
    return false;
  }
  std::string p = sd_root + "/selftest.tmp";
  FILE* f = fopen(p.c_str(), "wb");
  if (!f) {
    d = "Could not write a test file.";
    return false;
  }
  fputs("nexusaid", f);
  fclose(f);
  char b[16] = {};
  f = fopen(p.c_str(), "rb");
  size_t n = f ? fread(b, 1, 8, f) : 0;
  if (f) fclose(f);
  remove(p.c_str());
  bool ok = n == 8 && std::string(b) == "nexusaid";
  d = ok ? "Mounted, wrote, read back and deleted a test file (simulated card)." : "Read back did not match.";
  return ok;
}

// ---------------- FileKv ----------------

FileKv::FileKv(std::string path) : path_(std::move(path)) {
  std::ifstream in(path_);
  std::string k;
  int32_t v;
  while (in >> k >> v) v_[k] = v;
}

bool FileKv::get_int(const char* k, int32_t& o) {
  auto it = v_.find(k);
  if (it == v_.end()) return false;
  o = it->second;
  return true;
}

bool FileKv::set_int(const char* k, int32_t v) {
  v_[k] = v;
  save();
  return true;
}

bool FileKv::erase(const char* k) {
  bool r = v_.erase(k) > 0;
  save();
  return r;
}

void FileKv::save() {
  std::ofstream out(path_, std::ios::trunc);
  for (auto& kv : v_) out << kv.first << " " << kv.second << "\n";
}

}  // namespace sim
