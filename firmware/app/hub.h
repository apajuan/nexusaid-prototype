// The hub's app core. Holds all state and rules. No hardware, no LVGL.
//
// The platform loop (hal/runtime.cpp) feeds it sensor values and the time,
// runs the requests it hands back (play a sound, set the RTC, pair the meter)
// and the UI reads its state and calls its actions. Everything runs on one
// task, so there are no locks here.
#pragma once
#include <deque>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "alarms.h"
#include "battery.h"
#include "glucose.h"
#include "schedule.h"
#include "settings.h"
#include "storage.h"
#include "temperature.h"

enum class MeterState : uint8_t {
  NotPaired,    // no bond stored
  Waiting,      // bonded, waiting for the meter to advertise
  Scanning,     // looking for a meter to pair
  Connecting,
  NeedPasskey,  // the meter shows a 6-digit PIN; type it on the hub
  Syncing,
  Error,
  Off,          // Bluetooth not running
};
const char* meter_state_text(MeterState s);

struct FoundMeter {
  std::string name;
  std::string addr;
  int rssi = 0;
};

struct Request {
  enum Type : uint8_t {
    PlaySound,       // value = AlarmLevel
    SetClock,        // time
    PairStartScan,   // look for meters
    PairConnect,     // text = address
    PairCancel,
    Passkey,         // value = 6-digit PIN
    ForgetMeter,
    RunSelfTest,     // run self-test steps 1 to 5
    SelfTestBleScan, // self-test step 9
    SaveSelfTest,    // write the report to the card (or flash) and the serial port
    Backlight,       // value = percent, -1 = back to normal
    Reboot,
  } type;
  int64_t value = 0;
  WallTime time = 0;
  std::string text;
  Request(Type t, int64_t v = 0, WallTime tm = 0, std::string s = {})
      : type(t), value(v), time(tm), text(std::move(s)) {}
};

struct Toast {
  std::string msg;
  bool undo = false;
  MonoMs until = 0;
};

class Hub {
 public:
  Hub(LogStore& log, KeyValueStore& kv) : log_(log), kv_(kv) {}

  // ---- lifecycle ----
  // Rebuild state from flash (R5.5) and write BOOT.
  void boot(WallTime wall, bool wall_valid, MonoMs mono, const std::string& reset_reason);
  // Call often (10 Hz is fine). Runs the rules and alarm sound timing.
  void tick(WallTime wall, bool wall_valid, MonoMs mono);

  // ---- inputs from hardware ----
  void on_temperature(bool ok, float c, float rh);
  void on_battery(bool ok, float bus_v, float current_ma);
  // A Glucose Measurement from the meter. Returns true if it was new.
  bool on_glucose(const GlucoseMeasurement& m);
  // The meter's memory was cleared (its newest seq is below ours).
  void on_meter_reset(uint32_t newest_seq);
  void on_meter_state(MeterState s, const std::string& detail = "");
  void on_meter_found(const FoundMeter& m);
  void on_meter_sync_done(int count, bool ok, const std::string& detail);
  void on_meter_bonded(bool bonded);
  // A touch on the panel. Returns false if it only woke the screen (R4.7.1).
  bool on_touch();
  void on_modal(bool open) { modal_open_ = open; }

  // ---- actions from the UI or the serial console ----
  bool can_record_injection(std::string& why) const;
  std::string injection_warning() const;  // R4.3.2, "" if none
  bool record_injection(std::string& msg);
  bool undo_injection();
  void silence_alarms();
  std::string save_schedule(const ScheduleConfig& c);  // "" if saved
  bool set_clock(const Civil& c, const char* source);
  // The clock chip answered late (it did not at boot): time is known again.
  void on_clock_found(WallTime t);
  void set_glucose_limits(int low, int high);
  void set_test_mode(bool on);
  void set_cold_caution(bool on);
  void set_screen_timeout(int seconds);
  void set_alarm_volume(int v);
  void set_keep_alive(bool on);
  void play_test_sound(AlarmLevel l);
  void pair_start();
  void pair_connect(const std::string& addr);
  void pair_cancel();
  void enter_passkey(uint32_t pin);
  void forget_meter();
  bool export_log(std::string& msg);
  void log_selftest(const std::string& step, const std::string& result, const std::string& detail);
  void log_note(const std::string& text);
  // Self-test screen helpers (go through the platform).
  void run_selftest_auto() { request({Request::RunSelfTest}); }
  void selftest_ble_scan() { found_.clear(); request({Request::SelfTestBleScan}); }
  void save_selftest() { request({Request::SaveSelfTest}); }
  void selftest_backlight(int pct) { request({Request::Backlight, pct}); }
  void reboot() { remember_time(); log_note("reboot requested"); request({Request::Reboot}); }

  // ---- outputs for the platform ----
  std::vector<Request> take_requests();
  bool screen_on() const { return screen_on_; }
  int backlight_percent() const;

  // ---- state for the screens ----
  WallTime now() const { return wall_; }
  bool clock_valid() const { return wall_valid_; }
  // The last time this hub knew before it was switched off, 0 if none. Only a
  // starting point for the Set time page: it is never used as the clock.
  WallTime remembered_time() const { return remembered_; }
  MonoMs mono() const { return mono_; }
  const Settings& settings() const { return set_; }
  const AlarmManager& alarms() const { return alarms_; }
  const TempMonitor& temp() const { return temp_; }
  const BatteryMonitor& battery() const { return batt_; }
  const std::vector<GlucoseReading>& readings() const { return readings_; }  // arrival order
  const GlucoseReading* latest_blood() const;
  const GlucoseReading* previous_blood() const;
  const std::vector<WallTime>& injections() const { return injections_; }
  std::vector<DoseOccurrence> doses_today() const;
  MeterState meter_state() const { return meter_state_; }
  const std::string& meter_detail() const { return meter_detail_; }
  bool meter_bonded() const { return meter_bonded_; }
  const std::vector<FoundMeter>& found_meters() const { return found_; }
  WallTime last_meter_data() const { return last_meter_data_; }
  uint32_t last_seq() const { return last_seq_; }
  bool test_mode() const { return test_mode_; }
  int test_mode_minutes_left() const;
  bool sd_present() { return log_.sd_present(); }
  bool sd_ok() const { return log_.sd_ok(); }
  bool storage_ok() const { return log_.internal_ok(); }
  const Toast* toast() const { return toast_.until > mono_ ? &toast_ : nullptr; }
  std::vector<std::string> log_tail(int n) { return log_.tail(n); }
  int boot_count() const { return boot_count_; }

  // For tests and the simulator.
  LogStore& log_store() { return log_; }

 private:
  bool log(const std::string& event, std::vector<std::string> fields);
  void flush_alarm_output(const AlarmManager::Output& out);
  std::vector<AlarmCondition> conditions() const;
  void replay();
  void remember_time();
  bool sync_settled() const;  // no meter history is still coming in
  void show_toast(const std::string& msg, bool undo, int seconds);
  void request(Request r) { requests_.push_back(std::move(r)); }

  LogStore& log_;
  KeyValueStore& kv_;
  Settings set_;
  AlarmManager alarms_;
  TempMonitor temp_;
  BatteryMonitor batt_;
  float last_rh_ = 0;

  std::vector<GlucoseReading> readings_;
  // Records already in the log, as (sequence number, meter time). Both are
  // needed: after the meter's memory is cleared the numbers start again, and
  // after "Forget meter" and pairing again the same records come a second time.
  std::set<std::pair<uint32_t, WallTime>> seen_;
  uint32_t last_seq_ = 0;     // the next sync asks for records after this one
  uint32_t logged_seq_ = 0;   // last_seq_ in the newest "sync_done" line of this boot
  int new_since_sync_ = 0;
  std::vector<WallTime> injections_;  // sorted
  WallTime undo_time_ = 0;
  MonoMs undo_until_ = 0;

  WallTime wall_ = 0;
  bool wall_valid_ = false;
  WallTime remembered_ = 0;
  MonoMs next_remember_ = 0;
  MonoMs mono_ = 0;
  bool booted_ = false;
  int boot_count_ = 0;

  bool test_mode_ = false;
  MonoMs test_mode_until_ = 0;

  bool screen_on_ = true;
  MonoMs last_activity_ = 0;
  bool modal_open_ = false;
  bool sd_present_cache_ = true;

  MeterState meter_state_ = MeterState::Off;
  std::string meter_detail_;
  bool meter_bonded_ = false;
  std::vector<FoundMeter> found_;
  WallTime last_meter_data_ = 0;

  MonoMs next_batt_log_ = 0;
  Toast toast_;
  std::vector<Request> requests_;
};
