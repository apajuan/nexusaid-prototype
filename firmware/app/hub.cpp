#include "hub.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "config_defaults.h"
#include "version.h"

const char* meter_state_text(MeterState s) {
  switch (s) {
    case MeterState::NotPaired: return "Not paired";
    case MeterState::Waiting: return "Paired, waiting for a test";
    case MeterState::Scanning: return "Looking for meters";
    case MeterState::Connecting: return "Connecting";
    case MeterState::NeedPasskey: return "Type the PIN shown on the meter";
    case MeterState::Syncing: return "Getting readings";
    case MeterState::Error: return "Bluetooth problem";
    case MeterState::Off: return "Bluetooth off";
  }
  return "";
}

namespace {
std::string f1(float v) {
  char b[16];
  snprintf(b, sizeof b, "%.1f", v);
  return b;
}
std::string f2(float v) {
  char b[16];
  snprintf(b, sizeof b, "%.2f", v);
  return b;
}
}  // namespace

// ------------------------------------------------------------------ logging

bool Hub::log(const std::string& event, std::vector<std::string> fields) {
  LogEntry e{event, std::move(fields)};
  return log_.append(eventlog::format_line(wall_, wall_valid_, e));
}

void Hub::log_note(const std::string& text) { log("LOG_NOTE", {text}); }

void Hub::flush_alarm_output(const AlarmManager::Output& out) {
  for (const auto& e : out.logs) log(e.event, e.fields);
  if (out.wake_screen) {
    screen_on_ = true;
    last_activity_ = mono_;
  }
  if (out.play >= 0) request({Request::PlaySound, out.play});
}

// ------------------------------------------------------------------ boot

void Hub::replay() {
  log_.for_each_line([this](const std::string& line) {
    eventlog::ParsedLine p;
    if (!eventlog::parse_line(line, p)) return;
    if (p.event == "GLUCOSE" && p.fields.size() >= 2) {
      GlucoseReading r;
      r.control = p.fields[0] == "control";
      r.mgdl = atoi(p.fields[1].c_str());
      r.seq = static_cast<uint32_t>(atol(p.get("seq").c_str()));
      timeutil::parse_iso(p.get("meter_time"), r.meter_time);
      r.rx_time = p.time;
      r.rx_time_valid = p.time_valid;
      r.rx_mono = -1;
      r.stale_on_arrival = p.get("stale") == "1";
      r.src = p.get("src");
      if (!seen_.insert({r.seq, r.meter_time}).second) return;
      readings_.push_back(r);
      last_seq_ = r.seq;
      if (p.time_valid) last_meter_data_ = p.time;
    } else if (p.event == "METER" && !p.fields.empty() &&
               (p.fields[0] == "memory_reset" || p.fields[0] == "forgotten")) {
      last_seq_ = 0;  // ask for everything; seen_ drops the repeats
    } else if (p.event == "METER" && !p.fields.empty() && p.fields[0] == "sync_done") {
      const std::string s = p.get("last_seq");
      if (!s.empty()) last_seq_ = static_cast<uint32_t>(atol(s.c_str()));
    } else if (p.event == "INJECTION" && p.time_valid) {
      injections_.insert(std::upper_bound(injections_.begin(), injections_.end(), p.time), p.time);
    } else if (p.event == "INJECTION_UNDO" && !p.fields.empty()) {
      WallTime t;
      if (timeutil::parse_iso(p.fields[0], t)) {
        auto it = std::find(injections_.rbegin(), injections_.rend(), t);
        if (it != injections_.rend()) injections_.erase(std::next(it).base());
      }
    } else if (p.event == "TEMP" && p.time_valid && !p.fields.empty()) {
      temp_.add_history(p.time, static_cast<float>(atof(p.fields[0].c_str())));
    } else if (p.event == "BOOT") {
      ++boot_count_;
    }
  });
  if (readings_.size() > static_cast<size_t>(cfg::kMaxReadingsKept))
    readings_.erase(readings_.begin(), readings_.end() - cfg::kMaxReadingsKept);
  if (injections_.size() > static_cast<size_t>(cfg::kMaxInjectionsKept))
    injections_.erase(injections_.begin(), injections_.end() - cfg::kMaxInjectionsKept);
  // The log alone decides where the next sync starts. Up to v0.2.7 a copy of
  // the number in NVS could run ahead of the log: a power cut between the two
  // writes then lost that reading for good.
}

// Saved in minutes, because the store holds 32-bit numbers.
void Hub::remember_time() {
  if (!wall_valid_) return;
  remembered_ = wall_;
  kv_.set_int("lastmin", static_cast<int32_t>(wall_ / kMinute));
  next_remember_ = mono_ + cfg::kRememberTimeEveryMin * 60 * 1000;
}

void Hub::boot(WallTime wall, bool wall_valid, MonoMs mono, const std::string& reset_reason) {
  wall_ = wall;
  wall_valid_ = wall_valid && wall >= timeutil::kEarliestValid;
  mono_ = mono;
  set_.load(kv_);
  int32_t last_min = 0;
  if (kv_.get_int("lastmin", last_min) && last_min * kMinute >= timeutil::kEarliestValid) remembered_ = last_min * kMinute;
  next_remember_ = mono;
  temp_.set_caution_enabled(set_.cold_caution);
  replay();
  ++boot_count_;
  last_activity_ = mono;
  next_batt_log_ = mono + 60 * 1000;  // first battery line one minute after boot
  booted_ = true;
  log("BOOT", {std::string("version=") + NEXUSAID_VERSION, std::string("build=") + NEXUSAID_BUILD_DATE,
               std::string("target=") + NEXUSAID_TARGET, "reset=" + reset_reason,
               "readings=" + std::to_string(readings_.size()), "injections=" + std::to_string(injections_.size()),
               std::string("clock=") + (wall_valid_ ? "ok" : "not_set")});
  for (const auto& n : log_.take_notes()) log("LOG_NOTE", {n});
}

// ------------------------------------------------------------------ rules

bool Hub::sync_settled() const {
  return new_since_sync_ == 0 || readings_.empty() || mono_ - readings_.back().rx_mono > cfg::kSyncSettleSec * 1000;
}

std::vector<AlarmCondition> Hub::conditions() const {
  std::vector<AlarmCondition> v;
  // 1. Glucose (R4.6.2, R4.4.6, decisions 1, 2 and 12).
  if (const GlucoseReading* r = alarm_reading(readings_, wall_, wall_valid_, mono_, test_mode_)) {
    const std::string tag = r->control ? " (control, test mode)" : "";
    const bool old = cfg::kRejectStaleOnArrival && r->stale_on_arrival;
    if (r->mgdl < set_.glucose_low && (!old || (cfg::kStaleLowAlarms && sync_settled()))) {
      v.push_back({"GLUCOSE_LOW:seq=" + std::to_string(r->seq), AlarmKind::GlucoseLow, AlarmLevel::High,
                   "Low glucose " + glucose_display(r->mgdl) + " mg/dL" + tag,
                   old ? "The meter dates it " + timeutil::when(r->meter_time, wall_) + ". Test again now."
                       : std::string("Treat the low now, then test again in 15 minutes."),
                   false, r->control});
    } else if (r->mgdl > set_.glucose_high && !old) {
      v.push_back({"GLUCOSE_HIGH:seq=" + std::to_string(r->seq), AlarmKind::GlucoseHigh, AlarmLevel::Medium,
                   "High glucose " + glucose_display(r->mgdl) + " mg/dL" + tag,
                   "Follow the plan from the doctor. Test again later.", false, r->control});
    }
  }
  // 2. Insulin temperature (R4.5).
  if (temp_.too_warm())
    v.push_back({"TEMP_WARM", AlarmKind::TempWarm, AlarmLevel::High, "Insulin too warm: " + f1(temp_.value()) + " C",
                 "Move the kit out of the heat and put in a cold gel pack."});
  if (temp_.near_freezing())
    v.push_back({"TEMP_FREEZING", AlarmKind::TempFreezing, AlarmLevel::High,
                 "Insulin near freezing: " + f1(temp_.value()) + " C",
                 "Check the EVA sheet is in place. Do not use insulin that has frozen."});
  else if (temp_.getting_cold())
    v.push_back({"TEMP_COLD", AlarmKind::TempCaution, AlarmLevel::Low,
                 "Insulin getting cold: " + f1(temp_.value()) + " C",
                 "Check the EVA sheet sits between the pen and the gel pack."});
  if (temp_.sensor_error())
    v.push_back({"TEMP_SENSOR", AlarmKind::TempSensor, AlarmLevel::Info, "Temperature sensor error",
                 "Check the sensor cable through the hinge."});
  // 3. Doses (R4.2.5). Needs a valid clock (R4.8.2).
  if (wall_valid_) {
    for (const auto& o : dose_alarms(set_.schedule, injections_, wall_)) {
      if (o.missed_alarm) {
        v.push_back({"MISSED_DOSE:" + o.key(), AlarmKind::MissedDose, AlarmLevel::Medium,
                     "Missed dose: " + timeutil::when(o.time, wall_), "Already injected? Tap Record injection.", true});
        // Decision 11: the last dose's window runs past midnight, but its
        // 30 min reminders stop at midnight. Banner and missed mark stay.
        if (timeutil::day_start(wall_) > timeutil::day_start(o.time)) v.back().no_bursts = true;
      } else if (o.due_alarm) {
        v.push_back({"DOSE_DUE:" + o.key(), AlarmKind::DoseDue, AlarmLevel::Low,
                     "Dose due: " + timeutil::time12(o.time), "Tap Record injection after you inject.", true});
      }
    }
  } else {
    v.push_back({"CLOCK_NOT_SET", AlarmKind::ClockNotSet, AlarmLevel::Low, "Set the time",
                 "Dose reminders are off until the clock is set."});
  }
  // 4. Battery (decision 5).
  if (batt_.ok() && batt_.low())
    v.push_back({"BATTERY_LOW", AlarmKind::BatteryLow, AlarmLevel::Low,
                 "Battery low: " + std::to_string(batt_.percent()) + "%", "Switch off, then charge by Micro-USB."});
  // 5. Storage (R4.6.1 item 7, R5.3).
  if (!log_.internal_ok())
    v.push_back({"STORAGE_ERROR", AlarmKind::Storage, AlarmLevel::Low, "Memory error",
                 "Records may not be saved. Restart the hub."});
  else if (log_.sd_error())
    v.push_back({"SD_ERROR", AlarmKind::Storage, AlarmLevel::Info, "SD card error",
                 "Records are kept in the hub until a working card is in."});
  else if (!sd_present_cache_)
    v.push_back({"NO_SD", AlarmKind::Storage, AlarmLevel::Info, "No SD card",
                 "Records are kept in the hub and copied when a card is in."});
  // 6. Newest reading was already old when it arrived [gap]. A low has its own alarm.
  if (!readings_.empty() && sync_settled()) {
    const GlucoseReading& r = readings_.back();
    const bool alarms = cfg::kStaleLowAlarms && r.mgdl < set_.glucose_low;
    if (r.stale_on_arrival && !alarms && !r.control && r.rx_mono >= 0 && mono_ - r.rx_mono < 15 * 60 * 1000)
      v.push_back({"OLD_READING:seq=" + std::to_string(r.seq), AlarmKind::MeterNotice, AlarmLevel::Info,
                   "Newest reading is from " + timeutil::when(r.meter_time, wall_),
                   "It was over 2 hours old, so it gives no alarm. Check the meter clock."});
  }
  return v;
}

void Hub::tick(WallTime wall, bool wall_valid, MonoMs mono) {
  wall_ = wall;
  wall_valid_ = wall_valid && wall >= timeutil::kEarliestValid;
  mono_ = mono;
  sd_present_cache_ = log_.sd_present();
  if (test_mode_ && mono_ >= test_mode_until_) {
    test_mode_ = false;
    log("SETTING", {"test_mode=off", "reason=timeout"});
    show_toast("Test mode turned off", false, 4);
  }
  if (undo_until_ && mono_ > undo_until_) undo_until_ = 0;

  AlarmManager::Output out;
  alarms_.update(conditions(), mono_, out);
  flush_alarm_output(out);

  if (mono_ >= next_remember_) remember_time();

  // Periodic logs.
  if (temp_.take_log_due(wall_)) log("TEMP", {f1(temp_.value()), "C", "rh=" + f1(last_rh_)});
  if (mono_ >= next_batt_log_ && batt_.ok()) {
    next_batt_log_ = mono_ + cfg::kBatteryLogEveryMin * 60 * 1000;
    log("BATTERY", {"v=" + f2(batt_.volts()), "ma=" + std::to_string(static_cast<int>(std::lround(batt_.current_ma()))),
                    "pct=" + std::to_string(batt_.percent()), std::string("charging=") + (batt_.charging() ? "1" : "0")});
  }
  for (const auto& n : log_.take_notes()) log("LOG_NOTE", {n});

  // Screen timeout (R4.7.1). Stays on while an alarm sounds or a dialog is open.
  if (screen_on_ && set_.screen_timeout_s > 0 && !modal_open_ && !alarms_.any_sounding() &&
      mono_ - last_activity_ > static_cast<MonoMs>(set_.screen_timeout_s) * 1000)
    screen_on_ = false;
}

// ------------------------------------------------------------------ inputs

void Hub::on_temperature(bool ok, float c, float rh) {
  if (ok) last_rh_ = rh;
  temp_.sample(ok, c, wall_, wall_valid_);
}

void Hub::on_battery(bool ok, float v, float ma) { batt_.sample(ok, v, ma, mono_); }

bool Hub::on_glucose(const GlucoseMeasurement& m) {
  if (!m.has_value) {
    if (m.seq <= last_seq_) return false;  // already noted
    log("METER", {"record_without_value", "seq=" + std::to_string(m.seq)});
    last_seq_ = m.seq;
    return false;
  }
  if (seen_.count({m.seq, m.meter_time})) {  // R4.4.4: never doubled
    if (m.seq > last_seq_) last_seq_ = m.seq;
    return false;
  }
  GlucoseReading r = reading_from_measurement(m, wall_, wall_valid_, mono_);
  r.test_mode = r.control && test_mode_;
  seen_.insert({m.seq, m.meter_time});
  ++new_since_sync_;
  readings_.push_back(r);
  if (readings_.size() > static_cast<size_t>(cfg::kMaxReadingsKept)) readings_.erase(readings_.begin());
  if (m.seq > last_seq_) last_seq_ = m.seq;
  if (wall_valid_) last_meter_data_ = wall_;
  // Decision 6: always the raw number, never LO/HI, in the log.
  std::vector<std::string> f = {r.control ? "control" : "blood", std::to_string(r.mgdl), "mg/dL",
                                "seq=" + std::to_string(r.seq), "meter_time=" + timeutil::iso(r.meter_time)};
  if (!r.src.empty()) f.push_back("src=" + r.src);
  if (r.stale_on_arrival) f.push_back("stale=1");
  if (r.test_mode) f.push_back("test_mode");
  if (m.has_status && m.status) {
    char b[16];
    snprintf(b, sizeof b, "status=0x%04x", m.status);
    f.push_back(b);
  }
  log("GLUCOSE", f);
  screen_on_ = true;
  last_activity_ = mono_;
  return true;
}

void Hub::on_meter_reset(uint32_t newest_seq) {
  log("METER", {"memory_reset", "newest_seq=" + std::to_string(newest_seq), "old_last_seq=" + std::to_string(last_seq_)});
  last_seq_ = 0;  // fetch all of the new memory, not only the newest record
}

void Hub::on_meter_state(MeterState s, const std::string& detail) {
  if (s == MeterState::Scanning && meter_state_ != MeterState::Scanning) found_.clear();
  if (s == MeterState::Error && (meter_state_ != s || meter_detail_ != detail)) log("METER", {"error", detail});
  meter_state_ = s;
  meter_detail_ = detail;
}

void Hub::on_meter_found(const FoundMeter& m) {
  for (auto& f : found_)
    if (f.addr == m.addr) {
      f = m;
      return;
    }
  found_.push_back(m);
}

void Hub::on_meter_sync_done(int count, bool ok, const std::string& detail) {
  // Count what was really new: after "Forget meter" and pairing again the meter
  // sends everything once more and the repeats are dropped.
  count = std::min(count, new_since_sync_);
  new_since_sync_ = 0;
  // A meter that stays on is asked again every few seconds. Those empty
  // rounds are not worth a line each.
  if (!ok || count > 0 || last_seq_ != logged_seq_)
    log("METER", {ok ? "sync_done" : "sync_failed", "new=" + std::to_string(count),
                  "last_seq=" + std::to_string(last_seq_), detail});
  if (ok) logged_seq_ = last_seq_;
  if (ok && count > 0)
    show_toast(count == 1 && !readings_.empty()
                   ? "New reading: " + glucose_display(readings_.back().mgdl) + " mg/dL" +
                         (readings_.back().control ? " (control)" : "")
                   : std::to_string(count) + " readings received from the meter",
               false, 4);
}

void Hub::on_meter_bonded(bool bonded) {
  // At boot the link only reports the stored bond; a new pairing happens
  // while the pairing dialog is in use.
  const bool pairing = meter_state_ == MeterState::Scanning || meter_state_ == MeterState::Connecting ||
                       meter_state_ == MeterState::NeedPasskey;
  if (bonded && !meter_bonded_ && pairing) {
    log("METER", {"paired"});
    show_toast("Meter paired", false, 4);
  }
  meter_bonded_ = bonded;
}

bool Hub::on_touch() {
  last_activity_ = mono_;
  if (!screen_on_) {
    screen_on_ = true;
    return false;  // the first touch on a dark screen only wakes it
  }
  return true;
}

int Hub::backlight_percent() const {
  if (screen_on_) return cfg::kBacklightOnPct;
  return set_.keep_alive ? cfg::kKeepAliveBacklightPct : 0;
}

// ------------------------------------------------------------------ actions

bool Hub::can_record_injection(std::string& why) const {
  if (!wall_valid_) {
    why = "Set the clock first, so the injection time is right.";
    return false;
  }
  return true;
}

std::string Hub::injection_warning() const {
  if (injections_.empty() || !wall_valid_) return "";
  WallTime last = injections_.back();
  WallTime d = wall_ - last;
  if (d >= 0 && d < cfg::kRepeatWarnMin * kMinute) {
    int m = static_cast<int>(d / 60);
    std::string ago = m < 1 ? "less than a minute" : std::to_string(m) + " min";
    return "One was already recorded " + ago + " ago. Only record again for a second injection.";
  }
  return "";
}

bool Hub::record_injection(std::string& msg) {
  if (!can_record_injection(msg)) return false;
  const WallTime t = wall_;
  DoseOccurrence o;
  std::string dose = dose_for_injection(set_.schedule, t, o) ? o.key() : "none";
  // R4.3.5: saved to flash before the toast shows.
  if (!log("INJECTION", {"tap", "dose=" + dose})) {
    msg = "Could not save. Try again.";
    return false;
  }
  injections_.insert(std::upper_bound(injections_.begin(), injections_.end(), t), t);
  if (injections_.size() > static_cast<size_t>(cfg::kMaxInjectionsKept)) injections_.erase(injections_.begin());
  undo_time_ = t;
  undo_until_ = mono_ + cfg::kUndoSeconds * 1000;
  msg = "Injection recorded: " + timeutil::time12(t);
  show_toast(msg, true, cfg::kUndoSeconds);
  return true;
}

bool Hub::undo_injection() {
  if (!undo_until_ || mono_ > undo_until_) return false;
  auto it = std::find(injections_.rbegin(), injections_.rend(), undo_time_);
  if (it == injections_.rend()) return false;
  injections_.erase(std::next(it).base());
  log("INJECTION_UNDO", {timeutil::iso(undo_time_)});
  undo_until_ = 0;
  show_toast("Injection removed", false, 4);
  return true;
}

void Hub::silence_alarms() {
  AlarmManager::Output out;
  alarms_.silence(mono_, out);
  flush_alarm_output(out);
}

std::string Hub::save_schedule(const ScheduleConfig& c) {
  std::string err = validate_schedule(c);
  if (!err.empty()) return err;
  set_.schedule = c;
  set_.save(kv_);
  std::vector<std::string> f = {std::string("option=") + option_letter(c.option)};
  for (int s : c.active_slots()) {
    std::string t = timeutil::hm12(c.slot_min[s]);
    t.erase(std::remove(t.begin(), t.end(), ' '), t.end());
    f.push_back(t);
  }
  log("SCHEDULE_SAVED", f);
  show_toast("Schedule saved", false, 4);
  return "";
}

bool Hub::set_clock(const Civil& c, const char* source) {
  if (!timeutil::valid_civil(c)) return false;
  WallTime nt = timeutil::from_civil(c);
  if (nt < timeutil::kEarliestValid) return false;
  const std::string old = wall_valid_ ? timeutil::iso(wall_) : std::string("not_set");
  const WallTime delta = wall_valid_ ? nt - wall_ : 0;
  // Readings from earlier boots age by wall time: move them with the clock so
  // a clock change neither hides nor revives a glucose alarm (R4.6.7).
  if (wall_valid_)
    for (auto& r : readings_)
      if (r.rx_mono < 0 && r.rx_time_valid) r.rx_time += delta;
  wall_ = nt;
  wall_valid_ = true;
  temp_.on_clock_changed(nt);
  request({Request::SetClock, 0, nt});
  remember_time();
  log("TIME_SET", {"old=" + old, "new=" + timeutil::iso(nt), std::string("source=") + source});
  show_toast("Clock set to " + timeutil::time12(nt) + ", " + timeutil::date_short(nt), false, 4);
  return true;
}

void Hub::on_clock_found(WallTime t) {
  wall_ = t;
  wall_valid_ = true;
  temp_.on_clock_changed(t);
  log("TIME_SET", {"old=not_set", "new=" + timeutil::iso(t), "source=rtc_retry"});
}

void Hub::set_glucose_limits(int low, int high) {
  low = Settings::clamp_low(low);
  high = Settings::clamp_high(high);
  if (low == set_.glucose_low && high == set_.glucose_high) return;
  set_.glucose_low = low;
  set_.glucose_high = high;
  set_.save(kv_);
  log("SETTING", {"glucose_low=" + std::to_string(low), "glucose_high=" + std::to_string(high)});
}

void Hub::set_test_mode(bool on) {
  if (on == test_mode_) return;
  test_mode_ = on;
  test_mode_until_ = on ? mono_ + cfg::kTestModeAutoOffMin * 60 * 1000 : 0;
  log("SETTING", {std::string("test_mode=") + (on ? "on" : "off")});
}

int Hub::test_mode_minutes_left() const {
  if (!test_mode_) return 0;
  return static_cast<int>((test_mode_until_ - mono_ + 59999) / 60000);
}

void Hub::set_cold_caution(bool on) {
  set_.cold_caution = on;
  temp_.set_caution_enabled(on);
  set_.save(kv_);
  log("SETTING", {std::string("cold_caution=") + (on ? "on" : "off")});
}

void Hub::set_screen_timeout(int s) {
  set_.screen_timeout_s = s;
  set_.save(kv_);
  log("SETTING", {"screen_timeout_s=" + std::to_string(s)});
}

void Hub::set_alarm_volume(int v) {
  if (v < 1 || v > 3) return;
  set_.alarm_volume = v;
  set_.save(kv_);
}

void Hub::set_keep_alive(bool on) {
  set_.keep_alive = on;
  set_.save(kv_);
  log("SETTING", {std::string("keep_alive=") + (on ? "on" : "off")});
}

void Hub::play_test_sound(AlarmLevel l) { request({Request::PlaySound, static_cast<int>(l)}); }
void Hub::pair_start() { request({Request::PairStartScan}); }
void Hub::pair_connect(const std::string& addr) { request({Request::PairConnect, 0, 0, addr}); }
void Hub::pair_cancel() {
  request({Request::PairCancel});
  if (meter_state_ == MeterState::Scanning || meter_state_ == MeterState::NeedPasskey ||
      meter_state_ == MeterState::Connecting)
    meter_state_ = meter_bonded_ ? MeterState::Waiting : MeterState::NotPaired;
}
void Hub::enter_passkey(uint32_t pin) {
  request({Request::Passkey, pin});
  if (meter_state_ == MeterState::NeedPasskey) meter_state_ = MeterState::Connecting;
}

void Hub::forget_meter() {
  request({Request::ForgetMeter});
  log("METER", {"forgotten", "last_seq=" + std::to_string(last_seq_)});
  last_seq_ = 0;  // seen_ stays: pairing the same meter again must not double its records
  meter_bonded_ = false;
}

bool Hub::export_log(std::string& msg) {
  std::string name = "nexusaid_log_" + (wall_valid_ ? timeutil::date_ymd(wall_) : std::string("undated")) + ".csv";
  bool ok = log_.export_to_sd(name, msg);
  log("LOG_NOTE", {ok ? "exported file=" + name : "export_failed"});
  return ok;
}

void Hub::log_selftest(const std::string& step, const std::string& result, const std::string& detail) {
  log("SELFTEST", {step, result, detail});
}

std::vector<Request> Hub::take_requests() {
  std::vector<Request> r;
  r.swap(requests_);
  return r;
}

const GlucoseReading* Hub::latest_blood() const {
  for (auto it = readings_.rbegin(); it != readings_.rend(); ++it)
    if (!it->control) return &*it;
  return nullptr;
}

const GlucoseReading* Hub::previous_blood() const {
  bool first = true;
  for (auto it = readings_.rbegin(); it != readings_.rend(); ++it) {
    if (it->control) continue;
    if (first) {
      first = false;
      continue;
    }
    return &*it;
  }
  return nullptr;
}

std::vector<DoseOccurrence> Hub::doses_today() const {
  if (!wall_valid_) return {};
  return ::doses_today(set_.schedule, injections_, wall_);
}

void Hub::show_toast(const std::string& msg, bool undo, int seconds) {
  toast_.msg = msg;
  toast_.undo = undo;
  toast_.until = mono_ + static_cast<MonoMs>(seconds) * 1000;
}
