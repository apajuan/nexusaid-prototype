#include "runtime.h"

#include "config_defaults.h"
#include "version.h"

Runtime::Runtime(const Platform& p) : p_(p) {
  store_ = std::make_unique<LogStore>(*p_.flash, p_.sd);
  hub_ = std::make_unique<Hub>(*store_, *p_.kv);
  console_ = std::make_unique<Console>(*hub_, selftest_, *this);
}

void Runtime::read_clock(bool at_boot) {
  Civil c;
  bool lost = true;
  const MonoMs now = p_.board->mono_ms();
  if (p_.rtc && p_.rtc->read(c, lost) && !lost && timeutil::valid_civil(c)) {
    WallTime t = timeutil::from_civil(c);
    if (t >= timeutil::kEarliestValid) {
      if (at_boot || !wall_valid_) {
        wall_base_ = t;
        wall_base_mono_ = now;
        wall_valid_ = true;
      } else {
        // Hourly re-sync: the DS3231 (+-2 ppm) is better than the ESP32 crystal.
        // Small steps only; anything bigger means the RTC was changed elsewhere.
        WallTime mine = wall();
        if (t - mine >= -5 && t - mine <= 5) {
          wall_base_ = t;
          wall_base_mono_ = now;
        }
      }
      return;
    }
  }
  if (at_boot) wall_valid_ = false;  // R4.8.2: lost power or missing -> "Set the time"
}

// While the clock is not valid the DS3231 is asked again every 10 s: one
// failed read at boot must not stop the dose reminders for an hour.
MonoMs Runtime::rtc_wait_ms() const { return wall_valid_ ? 3600 * 1000 : 10 * 1000; }

WallTime Runtime::wall() const {
  if (!wall_valid_) return 946684800 + p_.board->mono_ms() / 1000;  // 2000-01-01 + uptime
  return wall_base_ + (p_.board->mono_ms() - wall_base_mono_) / 1000;
}

void Runtime::begin() {
  store_->begin(p_.random_id);
  read_clock(true);
  const MonoMs now = p_.board->mono_ms();
  hub_->boot(wall(), wall_valid_, now, p_.board->reset_reason());
  print(std::string("NexusAid hub ") + NEXUSAID_VERSION + " (" + NEXUSAID_TARGET + "), built " + NEXUSAID_BUILD_DATE +
        "\nType help for commands.\n");
  if (!wall_valid_) print("Clock not set. Use: time set YYYY-MM-DD HH:MM:SS\n");
  if (p_.meter) {
    hal::MeterLink::Events ev;
    ev.state = [this](MeterState s, const std::string& d) { hub_->on_meter_state(s, d); };
    ev.found = [this](const FoundMeter& m) { hub_->on_meter_found(m); };
    ev.measurement = [this](const GlucoseMeasurement& m) { hub_->on_glucose(m); };
    ev.sync_done = [this](int n, bool ok, const std::string& d) { hub_->on_meter_sync_done(n, ok, d); };
    ev.meter_reset = [this](uint32_t s) { hub_->on_meter_reset(s); };
    ev.bonded = [this](bool b) { hub_->on_meter_bonded(b); };
    p_.meter->set_last_seq(hub_->last_seq());
    told_seq_ = hub_->last_seq();
    if (!p_.meter->begin(ev)) hub_->on_meter_state(MeterState::Off, "Bluetooth did not start");
  }
  next_temp_ = now + 500;  // first reads soon after boot
  next_batt_ = now + 700;
  next_rtc_ = now + rtc_wait_ms();
  next_sd_ = now;
}

void Runtime::step() {
  const MonoMs now = p_.board->mono_ms();
  if (now >= next_rtc_) {
    const bool was_valid = wall_valid_;
    read_clock(false);
    if (!was_valid && wall_valid_) hub_->on_clock_found(wall());
    next_rtc_ = now + rtc_wait_ms();
  }
  Hub& h = *hub_;
  // Requests made by the UI since the last step (a clock change must reach
  // the wall clock before the next tick, or the hub would see the old time).
  handle_requests();
  // Hub time first, so sensor values are stamped with the current time.
  h.tick(wall(), wall_valid_, now);
  if (now >= next_temp_ && p_.temp) {
    float c = 0, rh = 0;
    bool ok = p_.temp->read(c, rh);
    h.on_temperature(ok, c, rh);
    next_temp_ = now + cfg::kTempReadEverySec * 1000;
  }
  if (now >= next_batt_ && p_.battery) {
    float v = 0, ma = 0;
    bool ok = p_.battery->read(v, ma);
    h.on_battery(ok, v, ma);
    next_batt_ = now + 5000;
  }
  if (now >= next_sd_) {
    store_->sync_to_sd();  // also notices a card going in or out
    next_sd_ = now + cfg::kSdRetrySec * 1000;
  }
  if (p_.meter) {
    p_.meter->poll();
    if (h.last_seq() != told_seq_) {
      p_.meter->set_last_seq(h.last_seq());
      told_seq_ = h.last_seq();
    }
  }
  handle_requests();
  if (p_.sound) p_.sound->poll(now);
  int bl = backlight_override_ >= 0 ? backlight_override_ : h.backlight_percent();
  // Sent again every few seconds: one lost I2C write must not leave the
  // screen dark during an alarm.
  if ((bl != last_backlight_ || now >= next_backlight_) && p_.backlight) {
    p_.backlight->set_percent(bl);
    last_backlight_ = bl;
    next_backlight_ = now + 5000;
  }
}

void Runtime::handle_requests() {
  for (auto& r : hub_->take_requests()) {
    switch (r.type) {
      case Request::PlaySound:
        if (p_.sound) {
          p_.sound->set_volume(hub_->settings().alarm_volume);
          p_.sound->play(static_cast<AlarmLevel>(r.value));
        }
        break;
      case Request::SetClock: {
        Civil c = timeutil::to_civil(r.time);
        bool ok = p_.rtc && p_.rtc->write(c);
        wall_base_ = r.time;
        wall_base_mono_ = p_.board->mono_ms();
        wall_valid_ = true;
        if (!ok) hub_->log_note("rtc_write_failed: time kept until power off");
        break;
      }
      case Request::PairStartScan:
        if (p_.meter) p_.meter->pair_scan();
        break;
      case Request::PairConnect:
        if (p_.meter) p_.meter->pair_connect(r.text);
        break;
      case Request::PairCancel:
        if (p_.meter) p_.meter->pair_cancel();
        break;
      case Request::Passkey:
        if (p_.meter) p_.meter->passkey(static_cast<uint32_t>(r.value));
        break;
      case Request::ForgetMeter:
        if (p_.meter) p_.meter->forget();
        break;
      case Request::RunSelfTest:
        selftest_.run_all_auto(*this);
        for (int i = 0; i <= SelfTest::SD; ++i) {
          auto& s = selftest_.steps()[i];
          hub_->log_selftest(s.id, step_result_text(s.result), s.detail);
        }
        break;
      case Request::SelfTestBleScan:
        if (p_.meter) p_.meter->selftest_scan(cfg::kSelfTestBleScanSec);
        break;
      case Request::SaveSelfTest: {
        std::string head = std::string("NexusAid self-test, firmware ") + NEXUSAID_VERSION + ", " +
                           (wall_valid_ ? timeutil::iso(wall()) : std::string("clock not set")) + ", " +
                           (p_.board ? p_.board->chip_info() : std::string(""));
        std::string rep = selftest_.report(head);
        print(rep);
        for (int i = SelfTest::TOUCH; i < SelfTest::kCount; ++i) {
          auto& s = selftest_.steps()[i];
          hub_->log_selftest(s.id, step_result_text(s.result), s.detail);
        }
        bool on_card = false;
        std::string name = "selftest_" + (wall_valid_ ? timeutil::date_ymd(wall()) : std::string("undated")) + ".txt";
        store_->write_report(name, rep, on_card);
        hub_->log_note(std::string("selftest_saved file=") + name + (on_card ? " on=card" : " on=flash"));
        break;
      }
      case Request::Backlight:
        backlight_override_ = static_cast<int>(r.value);
        break;
      case Request::Reboot:
        reboot_ = true;
        break;
    }
  }
}

bool Runtime::touch_gate(bool pressed) {
  if (pressed && !touch_was_) {
    // New press: if the screen was dark, this press only wakes it.
    touch_swallow_ = !hub_->on_touch();
  } else if (pressed) {
    hub_->on_touch();  // keep the screen awake while a finger is down
  }
  touch_was_ = pressed;
  if (!pressed) {
    bool was = touch_swallow_;
    touch_swallow_ = false;
    (void)was;
    return false;
  }
  return !touch_swallow_;
}

void Runtime::console_line(const std::string& line) {
  std::string out = console_->handle(line);
  if (out == "REBOOT\n") {
    reboot_ = true;
    print("Rebooting.\n");
    return;
  }
  print(out);
  handle_requests();
}

void Runtime::simulate_power_cut() { reboot_ = true; }

// ---------------- SelfTestHw ----------------

std::vector<uint8_t> Runtime::scan_sensor_bus() { return p_.board ? p_.board->i2c_scan_sensors() : std::vector<uint8_t>{}; }
std::vector<uint8_t> Runtime::scan_touch_bus() { return p_.board ? p_.board->i2c_scan_touch() : std::vector<uint8_t>{}; }
bool Runtime::shared_bus() { return p_.board && p_.board->sensors_share_touch_bus(); }
bool Runtime::read_temp(float& c, float& rh) { return p_.temp && p_.temp->read(c, rh); }
std::string Runtime::temp_chip() { return p_.temp ? p_.temp->chip() : ""; }
bool Runtime::read_rtc(Civil& c, bool& lost) { return p_.rtc && p_.rtc->read(c, lost); }
bool Runtime::read_ina219(float& v, float& ma) { return p_.battery && p_.battery->read(v, ma); }
bool Runtime::sd_test(std::string& d) {
  if (!p_.board) return false;
  return p_.board->sd_selftest(d);
}
