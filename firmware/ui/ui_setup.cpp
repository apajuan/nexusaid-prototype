// Schedule and Settings screens (R4.1.6, R4.1.7).
#include <algorithm>
#include <cstdio>

#include "config_defaults.h"
#include "version.h"
#include "ui_internal.h"

namespace ui {

namespace {

lv_obj_t* plain(lv_obj_t* parent) {
  lv_obj_t* o = lv_obj_create(parent);
  lv_obj_set_style_bg_opa(o, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(o, 0, 0);
  lv_obj_set_style_pad_all(o, 0, 0);
  lv_obj_set_style_radius(o, 0, 0);
  return o;
}

// ------------------------------------------------------------------ Schedule

struct ScheduleScreen : ScreenView {
  ScheduleConfig ed;
  std::string err;
  lv_obj_t* opt[3];
  lv_obj_t* lamps[3];
  lv_obj_t* names[3];
  lv_obj_t* times[3];
  lv_obj_t* steps[3][4];
  lv_obj_t* msg;

  static void opt_cb(lv_event_t* e);
  static void step_cb(lv_event_t* e);

  void build(lv_obj_t* parent) override {
    root = plain(parent);
    lv_obj_set_size(root, kW, LV_PCT(100));
    lv_obj_set_scroll_dir(root, LV_DIR_VER);
    const char* on[3] = {"Option A", "Option B", "Option C"};
    for (int i = 0; i < 3; ++i) {
      opt[i] = lv_button_create(root);
      lv_obj_set_pos(opt[i], 10 + i * 262, 8);
      lv_obj_set_size(opt[i], 254, 72);
      lv_obj_set_style_radius(opt[i], 14, 0);
      lv_obj_set_style_shadow_width(opt[i], 0, 0);
      lv_obj_set_style_border_color(opt[i], lv_color_hex(col::kAccent), 0);
      lv_obj_set_style_border_width(opt[i], 3, 0);  // always 3 so the text does not jump
      lv_obj_t* a = label(opt[i], f_b30(), col::kText, on[i]);
      lv_obj_set_pos(a, 4, -6);
      lv_obj_t* b = label(opt[i], f_20(), col::kMuted, option_name(static_cast<DoseOption>(i)));
      lv_obj_set_pos(b, 4, 28);
      lv_obj_add_event_cb(opt[i], opt_cb, LV_EVENT_CLICKED, reinterpret_cast<void*>(static_cast<intptr_t>(i)));
      name(opt[i], std::string("sched.opt.") + "ABC"[i]);
    }
    const char* st[4] = {"-1h", "-15", "+15", "+1h"};
    const int dv[4] = {-60, -15, 15, 60};
    for (int r = 0; r < 3; ++r) {
      int y = 92 + r * 62;
      lamps[r] = lamp(root, 24);
      lv_obj_set_pos(lamps[r], 14, y + 16);
      names[r] = label(root, f_b22(), col::kText, slot_name(r));
      lv_obj_set_pos(names[r], 50, y + 14);
      times[r] = label(root, f_b30(), col::kText, "");
      lv_obj_set_pos(times[r], 160, y + 10);
      for (int k = 0; k < 4; ++k) {
        steps[r][k] = button(root, st[k], 88, 56, false);
        lv_obj_set_pos(steps[r][k], 340 + k * 96, y);
        lv_obj_add_event_cb(steps[r][k], step_cb, LV_EVENT_CLICKED,
                            reinterpret_cast<void*>(static_cast<intptr_t>(r * 1000 + dv[k] + 500)));
        name(steps[r][k], "sched." + std::to_string(r) + "." + st[k]);
      }
    }
    msg = label(root, f_20(), col::kText, "");
    lv_obj_set_pos(msg, 14, 300);
    lv_obj_set_width(msg, 430);
    lv_label_set_long_mode(msg, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_t* def = button(root, "Defaults", 160, 60, false, f_24());
    lv_obj_set_pos(def, 470, 284);
    lv_obj_add_event_cb(def, [](lv_event_t* e) {
      auto* s = static_cast<ScheduleScreen*>(lv_event_get_user_data(e));
      s->ed = ScheduleConfig::defaults(s->ed.option);
      s->err.clear();
      s->refresh();
    }, LV_EVENT_CLICKED, this);
    lv_obj_t* save = button(root, "Save", 140, 60, true, f_24());
    lv_obj_set_pos(save, 642, 284);
    lv_obj_add_event_cb(save, [](lv_event_t* e) {
      auto* s = static_cast<ScheduleScreen*>(lv_event_get_user_data(e));
      s->err = ctx().hub->save_schedule(s->ed);
      s->refresh();
    }, LV_EVENT_CLICKED, this);
    name(def, "sched.defaults");
    name(save, "sched.save");
    name(msg, "sched.msg");
    for (auto* o : opt) lv_obj_set_user_data(o, this);
    for (auto& row : steps)
      for (auto* b : row) lv_obj_set_user_data(b, this);
  }

  void on_show() override {
    ed = ctx().hub->settings().schedule;
    err.clear();
  }

  void refresh() override {
    const ScheduleConfig& saved = ctx().hub->settings().schedule;
    std::vector<int> act = ed.active_slots();
    for (int i = 0; i < 3; ++i) {
      bool sel = static_cast<int>(ed.option) == i;
      set_bg(opt[i], sel ? 0x113A28 : col::kCard);
      const lv_opa_t edge = sel ? LV_OPA_COVER : LV_OPA_TRANSP;
      if (lv_obj_get_style_border_opa(opt[i], LV_PART_MAIN) != edge) lv_obj_set_style_border_opa(opt[i], edge, 0);
    }
    for (int r = 0; r < 3; ++r) {
      bool on = std::find(act.begin(), act.end(), r) != act.end();
      lamp_set(lamps[r], on ? col::kOk : col::kDim, on);
      set_text(times[r], timeutil::hm12(ed.slot_min[r]));
      set_color(times[r], on ? col::kText : col::kDim);
      set_color(names[r], on ? col::kText : col::kDim);
    }
    if (!err.empty()) {
      set_text(msg, err);
      set_color(msg, col::kWarn);
    } else if (!(ed == saved)) {
      set_text(msg, "Not saved yet");
      set_color(msg, col::kWarn);
    } else {
      set_text(msg, "Saved. Lit times are in use.");
      set_color(msg, col::kText);
    }
  }
};

void ScheduleScreen::opt_cb(lv_event_t* e) {
  auto* s = static_cast<ScheduleScreen*>(lv_obj_get_user_data(static_cast<lv_obj_t*>(lv_event_get_current_target(e))));
  s->ed.option = static_cast<DoseOption>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
  s->err.clear();
  s->refresh();
}

void ScheduleScreen::step_cb(lv_event_t* e) {
  auto* s = static_cast<ScheduleScreen*>(lv_obj_get_user_data(static_cast<lv_obj_t*>(lv_event_get_current_target(e))));
  int code = static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
  int row = code / 1000;
  int d = code % 1000 - 500;
  s->ed.slot_min[row] = step_slot_time(s->ed.slot_min[row], d);
  s->err.clear();
  s->refresh();
}

// ------------------------------------------------------------------ Settings

struct SettingsScreen : ScreenView {
  WallTime clk = 0;
  lv_obj_t *clk_date, *clk_time, *glo, *ghi, *meter_state, *meter_last, *pair_btn, *forget_btn;
  lv_obj_t *tout_btn[5], *test_sw, *cold_sw, *keep_sw, *about, *sd_state, *test_note;

  lv_obj_t* section(lv_obj_t* parent, const char* title, int h) {
    lv_obj_t* c = lv_obj_create(parent);
    lv_obj_set_size(c, 770, h);
    lv_obj_set_style_bg_color(c, lv_color_hex(col::kCard), 0);
    lv_obj_set_style_border_width(c, 0, 0);
    lv_obj_set_style_radius(c, 14, 0);
    lv_obj_set_style_pad_all(c, 12, 0);
    no_scroll(c);
    label(c, f_20(), col::kMuted, title);
    return c;
  }

  lv_obj_t* small_btn(lv_obj_t* p, const char* t, int x, int y, int w, lv_event_cb_t cb, const char* id) {
    lv_obj_t* b = button(p, t, w, 56, false);
    lv_obj_set_pos(b, x, y);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, this);
    if (id) name(b, id);
    return b;
  }

  lv_obj_t* toggle(lv_obj_t* p, int x, int y, lv_event_cb_t cb, const char* id) {
    lv_obj_t* s = lv_switch_create(p);
    lv_obj_set_pos(s, x, y);
    lv_obj_set_size(s, 90, 48);
    lv_obj_set_style_bg_color(s, lv_color_hex(col::kAccent), static_cast<lv_style_selector_t>(LV_PART_INDICATOR) | LV_STATE_CHECKED);
    lv_obj_add_event_cb(s, cb, LV_EVENT_VALUE_CHANGED, this);
    name(s, id);
    return s;
  }

  static SettingsScreen* self(lv_event_t* e) { return static_cast<SettingsScreen*>(lv_event_get_user_data(e)); }

  void build(lv_obj_t* parent) override {
    root = plain(parent);
    lv_obj_set_size(root, kW, LV_PCT(100));
    lv_obj_set_flex_flow(root, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(root, 10, 0);
    lv_obj_set_style_pad_row(root, 10, 0);
    lv_obj_set_scroll_dir(root, LV_DIR_VER);
    name(root, "settings.scroll");

    // Clock (R4.8.3)
    lv_obj_t* c = section(root, "Date and time", 172);
    small_btn(c, "-day", 0, 30, 90, [](lv_event_t* e) { self(e)->clk -= kDay; self(e)->refresh(); }, "clock.-day");
    clk_date = label(c, f_b22(), col::kText, "");
    lv_obj_set_pos(clk_date, 104, 46);
    small_btn(c, "+day", 300, 30, 90, [](lv_event_t* e) { self(e)->clk += kDay; self(e)->refresh(); }, "clock.+day");
    small_btn(c, "-1h", 0, 92, 80, [](lv_event_t* e) { self(e)->clk -= kHour; self(e)->refresh(); }, "clock.-1h");
    small_btn(c, "-5", 88, 92, 70, [](lv_event_t* e) { self(e)->clk -= 5 * kMinute; self(e)->refresh(); }, "clock.-5");
    small_btn(c, "-1", 166, 92, 60, [](lv_event_t* e) { self(e)->clk -= kMinute; self(e)->refresh(); }, "clock.-1");
    clk_time = label(c, f_b30(), col::kText, "");
    lv_obj_set_pos(clk_time, 240, 102);
    small_btn(c, "+1", 400, 92, 60, [](lv_event_t* e) { self(e)->clk += kMinute; self(e)->refresh(); }, "clock.+1");
    small_btn(c, "+5", 468, 92, 70, [](lv_event_t* e) { self(e)->clk += 5 * kMinute; self(e)->refresh(); }, "clock.+5");
    small_btn(c, "+1h", 546, 92, 80, [](lv_event_t* e) { self(e)->clk += kHour; self(e)->refresh(); }, "clock.+1h");
    lv_obj_t* set = button(c, "Set", 110, 56, true);
    lv_obj_set_pos(set, 636, 92);
    lv_obj_add_event_cb(set, [](lv_event_t* e) {
      Civil cv = timeutil::to_civil(self(e)->clk);
      cv.second = 0;
      ctx().hub->set_clock(cv, "touch");
    }, LV_EVENT_CLICKED, this);
    name(set, "clock.set");

    // Glucose alarm limits (gap 4)
    c = section(root, "Glucose alarms (mg/dL)", 112);
    label(c, f_20(), col::kText, "Low below");
    lv_obj_set_pos(lv_obj_get_child(c, -1), 0, 46);
    small_btn(c, "-", 120, 30, 64, [](lv_event_t*) {
      const Settings& s = ctx().hub->settings();
      ctx().hub->set_glucose_limits(s.glucose_low - cfg::kGlucoseLowStep, s.glucose_high);
    }, "glow.-");
    glo = label(c, f_b30(), col::kText, "");
    name(glo, "glow.value");
    lv_obj_set_pos(glo, 196, 42);
    small_btn(c, "+", 260, 30, 64, [](lv_event_t*) {
      const Settings& s = ctx().hub->settings();
      ctx().hub->set_glucose_limits(s.glucose_low + cfg::kGlucoseLowStep, s.glucose_high);
    }, "glow.+");
    label(c, f_20(), col::kText, "High above");
    lv_obj_set_pos(lv_obj_get_child(c, -1), 380, 46);
    small_btn(c, "-", 510, 30, 64, [](lv_event_t*) {
      const Settings& s = ctx().hub->settings();
      ctx().hub->set_glucose_limits(s.glucose_low, s.glucose_high - cfg::kGlucoseHighStep);
    }, "ghigh.-");
    ghi = label(c, f_b30(), col::kText, "");
    name(ghi, "ghigh.value");
    lv_obj_set_pos(ghi, 586, 42);
    small_btn(c, "+", 666, 30, 64, [](lv_event_t*) {
      const Settings& s = ctx().hub->settings();
      ctx().hub->set_glucose_limits(s.glucose_low, s.glucose_high + cfg::kGlucoseHighStep);
    }, "ghigh.+");

    // Alarm sound test (R4.1.7)
    c = section(root, "Alarm sound (piezo: one loudness)", 112);
    small_btn(c, "Test high", 0, 30, 170, [](lv_event_t*) { ctx().hub->play_test_sound(AlarmLevel::High); }, "sound.high");
    small_btn(c, "Test medium", 180, 30, 190, [](lv_event_t*) { ctx().hub->play_test_sound(AlarmLevel::Medium); },
              "sound.medium");
    small_btn(c, "Test low", 380, 30, 160, [](lv_event_t*) { ctx().hub->play_test_sound(AlarmLevel::Low); }, "sound.low");

    // Screen timeout (R4.7.1)
    c = section(root, "Screen turns off after", 112);
    const char* tl[5] = {"30 s", "1 min", "2 min", "5 min", "Never"};
    for (int i = 0; i < 5; ++i) {
      tout_btn[i] = button(c, tl[i], 130, 56, false);
      lv_obj_set_pos(tout_btn[i], i * 140, 30);
      lv_obj_add_event_cb(tout_btn[i], [](lv_event_t* e) {
        int k = static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
        ctx().hub->set_screen_timeout(kScreenTimeouts[k]);
      }, LV_EVENT_CLICKED, reinterpret_cast<void*>(static_cast<intptr_t>(i)));
      name(tout_btn[i], std::string("timeout.") + std::to_string(kScreenTimeouts[i]));
    }

    // Meter (R4.4.3)
    c = section(root, "Glucose meter (Accu-Chek Instant)", 124);
    meter_state = label(c, f_b22(), col::kText, "");
    lv_obj_set_pos(meter_state, 0, 34);
    lv_obj_set_size(meter_state, 456, 28);
    lv_label_set_long_mode(meter_state, LV_LABEL_LONG_MODE_DOTS);
    meter_last = label(c, f_20(), col::kMuted, "");
    lv_obj_set_pos(meter_last, 0, 66);
    lv_obj_set_size(meter_last, 456, 26);
    lv_label_set_long_mode(meter_last, LV_LABEL_LONG_MODE_DOTS);
    pair_btn = small_btn(c, "Pair meter", 470, 30, 140, [](lv_event_t*) {
      ctx().hub->pair_start();
      open_pair_list();
    }, "meter.pair");
    forget_btn = small_btn(c, "Forget", 620, 30, 126, [](lv_event_t*) {
      ctx().hub->forget_meter();
      open_message("Meter forgotten", "Pair it again to get readings.");
    }, "meter.forget");

    // Switches
    c = section(root, "Options", 250);
    label(c, f_b22(), col::kText, "Test mode");
    lv_obj_set_pos(lv_obj_get_child(c, -1), 0, 40);
    test_note = label(c, f_16(), col::kMuted,
                      "Control solution readings can set off glucose alarms, for alarm test AS1.\n"
                      "Turns itself off after 60 minutes. Alarms are marked test mode in the log.");
    lv_obj_set_pos(test_note, 0, 70);
    test_sw = toggle(c, 650, 34, [](lv_event_t* e) {
      ctx().hub->set_test_mode(lv_obj_has_state(static_cast<lv_obj_t*>(lv_event_get_target(e)), LV_STATE_CHECKED));
    }, "opt.testmode");
    label(c, f_b22(), col::kText, "Getting-cold caution at 4 \xC2\xB0" "C");
    lv_obj_set_pos(lv_obj_get_child(c, -1), 0, 128);
    cold_sw = toggle(c, 650, 120, [](lv_event_t* e) {
      ctx().hub->set_cold_caution(lv_obj_has_state(static_cast<lv_obj_t*>(lv_event_get_target(e)), LV_STATE_CHECKED));
    }, "opt.cold");
    label(c, f_b22(), col::kText, "Keep screen lit (battery keep-alive)");
    lv_obj_set_pos(lv_obj_get_child(c, -1), 0, 190);
    keep_sw = toggle(c, 650, 182, [](lv_event_t* e) {
      ctx().hub->set_keep_alive(lv_obj_has_state(static_cast<lv_obj_t*>(lv_event_get_target(e)), LV_STATE_CHECKED));
    }, "opt.keepalive");

    // Records (R5.6)
    c = section(root, "Records", 112);
    sd_state = label(c, f_20(), col::kText, "");
    lv_obj_set_pos(sd_state, 0, 46);
    small_btn(c, "Export log", 560, 30, 186, [](lv_event_t*) {
      std::string m;
      bool ok = ctx().hub->export_log(m);
      open_message(ok ? "Log exported" : "Could not export", m);
    }, "records.export");

    // About + self-test (R4.1.7, R6.1)
    c = section(root, "About", 130);
    about = label(c, f_20(), col::kText, "");
    lv_obj_set_pos(about, 0, 34);
    lv_obj_set_width(about, 520);
    lv_label_set_long_mode(about, LV_LABEL_LONG_MODE_WRAP);
    small_btn(c, "Run self-test", 540, 30, 206, [](lv_event_t*) { show(Screen::SelfTest); }, "about.selftest");
  }

  void on_show() override {
    Hub& h = *ctx().hub;
    clk = h.clock_valid() ? (h.now() / 60) * 60 : timeutil::kEarliestValid + 351 * kDay + 7 * kHour;
    lv_obj_scroll_to_y(root, 0, LV_ANIM_OFF);
  }

  void refresh() override {
    Hub& h = *ctx().hub;
    const Settings& s = h.settings();
    set_text(clk_date, timeutil::date_long(clk));
    set_text(clk_time, timeutil::time12(clk));
    set_text(glo, std::to_string(s.glucose_low));
    set_text(ghi, std::to_string(s.glucose_high));
    for (int i = 0; i < 5; ++i) button_set_primary(tout_btn[i], s.screen_timeout_s == kScreenTimeouts[i]);
    MeterState ms = h.meter_state();
    std::string mst = meter_state_text(ms);
    if (h.meter_bonded() && ms != MeterState::Waiting && ms != MeterState::NotPaired) mst = "Paired. " + mst;
    set_text(meter_state, mst);
    std::string last = "Last data: ";
    last += h.last_meter_data() ? timeutil::when(h.last_meter_data(), h.now()) : std::string("none");
    last += ". Record no. " + std::to_string(h.last_seq()) + ".";
    set_text(meter_last, last);
    auto sw = [](lv_obj_t* o, bool on) {
      if (lv_obj_has_state(o, LV_STATE_CHECKED) != on) {
        if (on)
          lv_obj_add_state(o, LV_STATE_CHECKED);
        else
          lv_obj_remove_state(o, LV_STATE_CHECKED);
      }
    };
    sw(test_sw, h.test_mode());
    sw(cold_sw, s.cold_caution);
    sw(keep_sw, s.keep_alive);
    std::string sd = h.sd_ok() ? "SD card in. Every record is copied to it."
                               : "No SD card. Records are kept in the hub and copied when a card is in.";
    set_text(sd_state, sd);
    set_text(about, std::string("NexusAid hub ") + NEXUSAID_VERSION + ", built " + NEXUSAID_BUILD_DATE + ".\n" +
                        std::to_string(h.readings().size()) + " readings, " + std::to_string(h.injections().size()) +
                        " injections kept.");
  }
};

}  // namespace

ScreenView* make_schedule() { return new ScheduleScreen(); }
ScreenView* make_settings() { return new SettingsScreen(); }

}  // namespace ui
