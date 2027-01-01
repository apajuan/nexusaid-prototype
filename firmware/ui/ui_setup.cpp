// Schedule page, and the Settings menu with the pages behind it (R4.1.6, R4.1.7).
#include <algorithm>
#include <cstdio>

#include "config_defaults.h"
#include "version.h"
#include "ui_internal.h"

namespace ui {

namespace {

#define NX_MINUS "\xE2\x88\x92"  // a real minus sign, as wide as the plus

// ------------------------------------------------------------------ Schedule

struct ScheduleScreen : ScreenView {
  ScheduleConfig ed;
  std::string err;
  Segment opt[3];
  lv_obj_t *row[3], *r_ic[3], *r_name[3], *r_time[3];
  Strip steps[3];
  lv_obj_t *msg, *def, *save;
  int banner_ = -1;

  void build(lv_obj_t* parent) override {
    root = box(parent, 0, 0, kPanelW, kH);
    const char* on[3] = {"Option A", "Option B", "Option C"};
    const Segment::Pos pos[3] = {Segment::Pos::First, Segment::Pos::Middle, Segment::Pos::Last};
    for (int i = 0; i < 3; ++i) {
      opt[i].create(root, 24 + i * 218, 64, 216, 72, pos[i], {0xDDE5F4, 0x12304F}, on[i],
                    option_name(static_cast<DoseOption>(i)));
      lv_obj_set_user_data(opt[i].btn, this);
      lv_obj_add_event_cb(opt[i].btn, opt_cb, LV_EVENT_CLICKED, reinterpret_cast<void*>(static_cast<intptr_t>(i)));
      name(opt[i].btn, std::string("sched.opt.") + "ABC"[i]);
    }
    const char* id[4] = {"-1h", "-15", "+15", "+1h"};
    const int dv[4] = {-60, -15, 15, 60};
    const char* ic[3] = {icon::dusk, icon::sun, icon::moon};
    for (int r = 0; r < 3; ++r) {
      row[r] = tile(root, 24, 148 + r * 76, 652, 68, pal::kGrey.bg);
      r_ic[r] = icon_at(row[r], &nx_i24, col::kText, 20, 22, ic[r]);
      r_name[r] = text(row[r], &nx_s20, col::kText, 54, 41, slot_name(r));
      r_time[r] = text(row[r], &nx_s26, col::kText, 156, 43);
      steps[r].create(row[r], 310, 6, 84, 56, {NX_MINUS "1 h", NX_MINUS "15", "+15", "+1 h"});
      for (int k = 0; k < 4; ++k) {
        lv_obj_t* b = steps[r].btn[k];
        lv_obj_set_user_data(b, this);
        lv_obj_add_event_cb(b, step_cb, LV_EVENT_CLICKED,
                            reinterpret_cast<void*>(static_cast<intptr_t>(r * 1000 + dv[k] + 500)));
        name(b, "sched." + std::to_string(r) + "." + id[k]);
      }
    }
    msg = label(root, &nx_r18, col::kMuted, "");
    lv_obj_set_width(msg, 360);
    lv_label_set_long_mode(msg, LV_LABEL_LONG_MODE_WRAP);
    def = button(root, "Defaults", 404, 392, 130, 60);
    lv_obj_add_event_cb(def, [](lv_event_t* e) {
      auto* s = static_cast<ScheduleScreen*>(lv_event_get_user_data(e));
      s->ed = ScheduleConfig::defaults(s->ed.option);
      s->err.clear();
      s->refresh();
    }, LV_EVENT_CLICKED, this);
    save = button(root, "Save", 546, 392, 130, 60, Kind::Primary);
    lv_obj_add_event_cb(save, [](lv_event_t* e) {
      auto* s = static_cast<ScheduleScreen*>(lv_event_get_user_data(e));
      s->err = ctx().hub->save_schedule(s->ed);
      s->refresh();
    }, LV_EVENT_CLICKED, this);
    name(def, "sched.defaults");
    name(save, "sched.save");
    name(msg, "sched.msg");
    for (int r = 0; r < 3; ++r) name(r_time[r], "sched." + std::to_string(r) + ".time");
  }

  // Everything still fits without scrolling under an alarm bar, and every
  // button stays at least 56 px high (R4.1.9).
  void layout(bool ban) {
    for (auto& o : opt) o.resize(ban ? 156 : 64, ban ? 56 : 72, true);
    const int rh = ban ? 60 : 68;
    for (int r = 0; r < 3; ++r) {
      lv_obj_set_y(row[r], ban ? 218 + r * 66 : 148 + r * 76);
      lv_obj_set_height(row[r], rh);
      place(r_ic[r], 20, rh / 2 + 12);
      place(r_name[r], 54, rh / 2 + 7);
      place(r_time[r], 156, rh / 2 + 9);
      lv_obj_set_y(steps[r].root, (rh - 56) / 2);
    }
    for (lv_obj_t* b : {def, save}) {
      lv_obj_set_y(b, ban ? 418 : 392);
      lv_obj_set_height(b, ban ? 56 : 60);
    }
    lv_obj_set_style_align(msg, LV_ALIGN_LEFT_MID, 0);
    lv_obj_set_pos(msg, 32, (ban ? 446 : 422) - kH / 2);
  }

  static void opt_cb(lv_event_t* e) {
    auto* s = static_cast<ScheduleScreen*>(lv_obj_get_user_data(static_cast<lv_obj_t*>(lv_event_get_current_target(e))));
    s->ed.option = static_cast<DoseOption>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
    s->err.clear();
    s->refresh();
  }

  static void step_cb(lv_event_t* e) {
    auto* s = static_cast<ScheduleScreen*>(lv_obj_get_user_data(static_cast<lv_obj_t*>(lv_event_get_current_target(e))));
    const int code = static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
    const int r = code / 1000, d = code % 1000 - 500;
    s->ed.slot_min[r] = step_slot_time(s->ed.slot_min[r], d);
    s->err.clear();
    s->refresh();
  }

  void on_show() override {
    ed = ctx().hub->settings().schedule;
    err.clear();
  }

  void refresh() override {
    if (banner_ != static_cast<int>(banner_on())) {
      banner_ = banner_on();
      layout(banner_);
    }
    const ScheduleConfig& saved = ctx().hub->settings().schedule;
    const std::vector<int> act = ed.active_slots();
    for (int i = 0; i < 3; ++i) opt[i].set(static_cast<int>(ed.option) == i);
    for (int r = 0; r < 3; ++r) {
      const bool on = std::find(act.begin(), act.end(), r) != act.end();
      set_text(r_time[r], on ? timeutil::hm12(ed.slot_min[r]) : "Off");
      for (lv_obj_t* o : {r_ic[r], r_name[r], r_time[r]}) set_color(o, on ? col::kText : col::kDim);
      set_hidden(steps[r].root, !on);
    }
    const bool changed = !(ed == saved);
    set_text(msg, !err.empty() ? err : changed ? "Not saved yet" : "Saved. These times are in use.");
    set_color(msg, !err.empty() || changed ? col::kWarn : col::kMuted);
  }
};

// ------------------------------------------------------------------ Settings

const char* timeout_text(int s) {
  switch (s) {
    case 30: return "30 s";
    case 60: return "1 min";
    case 120: return "2 min";
    case 300: return "5 min";
    default: return "Never";
  }
}

struct SettingsScreen : ScreenView {
  static SettingsScreen* me;
  SettingsPage page = SettingsPage::Menu;
  int banner_ = -1;

  // menu
  lv_obj_t* menu = nullptr;
  lv_obj_t *m_tile[8], *m_ic[8], *m_title[8], *m_sub[8], *m_chev[8];
  lv_obj_t* cold_sw;
  // pages, in the order of SettingsPage (0, the menu, is not used)
  SubPage pages[8];
  WallTime clk = 0;
  lv_obj_t *clk_date, *clk_time, *clk_tile[2], *clk_note, *clk_set;
  Strip clk_strip[4];
  lv_obj_t *glo, *ghi;
  lv_obj_t *mt_state, *mt_last;
  Segment tout[5];
  lv_obj_t* keep_sw;
  lv_obj_t *ts_tile, *ts_title, *ts_sub, *ts_sw;
  lv_obj_t *sd_title, *sd_sub, *ab_sub;

  SubPage& sub(SettingsPage p) { return pages[static_cast<int>(p)]; }

  lv_obj_t* make(SettingsPage p, const char* title) {
    SubPage& s = sub(p);
    s.create(root, title, [](lv_event_t*) { settings_open(SettingsPage::Menu); }, "settings.back");
    return s.body;
  }

  static void add(lv_obj_t* o, lv_event_cb_t cb, const char* id) {
    lv_obj_add_event_cb(o, cb, LV_EVENT_CLICKED, nullptr);
    name(o, id);
  }

  template <int D>
  static void clk_cb(lv_event_t*) {
    me->clk += D;
    me->refresh();
  }

  void build_menu() {
    menu = box(root, 0, 0, kPanelW, kH);
    struct Item {
      const char *ic, *title, *id;
      SettingsPage page;
    };
    static const Item items[8] = {
        {icon::clock, "Date and time", "settings.date", SettingsPage::Date},
        {icon::drop, "Glucose alarms", "settings.limits", SettingsPage::Limits},
        {icon::bt, "Glucose meter", "settings.meter", SettingsPage::Meter},
        {icon::vol, "Alarm sound", "settings.sound", SettingsPage::Sound},
        {icon::scr, "Screen", "settings.screen", SettingsPage::Display},
        {icon::cold, "Cold caution", "opt.cold", SettingsPage::Menu},
        {icon::sci, "Test mode", "settings.test", SettingsPage::Test},
        {icon::info, "Records and about", "settings.about", SettingsPage::About},
    };
    for (int i = 0; i < 8; ++i) {
      lv_obj_t* t = tile(menu, 24 + (i % 2) * 332, 0, 320, 89, pal::kGrey.bg);
      lv_obj_add_flag(t, LV_OBJ_FLAG_CLICKABLE);
      lv_obj_set_style_bg_color(t, lv_color_hex(0xDDE3EE), LV_STATE_PRESSED);
      lv_obj_t* c = tile(t, 16, 0, 48, 48, col::kSelBg, LV_RADIUS_CIRCLE);
      lv_obj_set_style_align(c, LV_ALIGN_LEFT_MID, 0);
      icon_at(c, &nx_i28, col::kSelText, 10, 10, items[i].ic);
      m_tile[i] = t;
      m_ic[i] = c;
      m_title[i] = text(t, &nx_s20, col::kText, 78, 39, items[i].title);
      m_sub[i] = text(t, &nx_r18, col::kMuted, 78, 62);
      m_chev[i] = nullptr;
      if (items[i].page != SettingsPage::Menu) {
        m_chev[i] = icon_at(t, &nx_i28, col::kMuted, 276, 31, icon::chev);
        lv_obj_add_event_cb(t, [](lv_event_t* e) {
          settings_open(static_cast<SettingsPage>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e))));
        }, LV_EVENT_CLICKED, reinterpret_cast<void*>(static_cast<intptr_t>(items[i].page)));
      } else {
        // The whole tile is the switch.
        cold_sw = toggle(t, 240, 0);
        lv_obj_set_style_align(cold_sw, LV_ALIGN_TOP_LEFT, 0);
        lv_obj_remove_flag(cold_sw, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(t, [](lv_event_t*) {
          ctx().hub->set_cold_caution(!ctx().hub->settings().cold_caution);
          me->refresh();
        }, LV_EVENT_CLICKED, nullptr);
      }
      name(t, items[i].id);
    }
  }

  void layout_menu(bool ban) {
    const int h = ban ? 70 : 89, step = ban ? 78 : 101, y0 = ban ? 156 : 64;
    for (int i = 0; i < 8; ++i) {
      lv_obj_set_y(m_tile[i], y0 + (i / 2) * step);
      lv_obj_set_height(m_tile[i], h);
      place(m_title[i], 78, h / 2 - 5);
      place(m_sub[i], 78, h / 2 + 18);
      if (m_chev[i]) place(m_chev[i], 276, h / 2 + 14);
    }
    lv_obj_set_y(cold_sw, (h - 36) / 2);
  }

  // Positions on a page count from the top of its body (120 px down).
  void build_date() {
    lv_obj_t* b = make(SettingsPage::Date, "Date and time");
    lv_obj_t* t = clk_tile[0] = tile(b, 24, 8, 652, 100, pal::kGrey.bg);
    clk_strip[0].create(t, 16, 0, 110, 64, {NX_MINUS "1 day"});
    clk_strip[1].create(t, 526, 0, 110, 64, {"+1 day"});
    clk_date = text(t, &nx_s26, col::kText, 0, 0, "", At::Center);
    t = clk_tile[1] = tile(b, 24, 120, 652, 128, pal::kGrey.bg);
    clk_strip[2].create(t, 14, 0, 70, 64, {NX_MINUS "1 h", NX_MINUS "5", NX_MINUS "1"});
    clk_strip[3].create(t, 428, 0, 70, 64, {"+1", "+5", "+1 h"});
    clk_time = text(t, &nx_m40, col::kText, 0, 0, "", At::Center);
    add(clk_strip[0].btn[0], clk_cb<-kDay>, "clock.-day");
    add(clk_strip[1].btn[0], clk_cb<kDay>, "clock.+day");
    add(clk_strip[2].btn[0], clk_cb<-kHour>, "clock.-1h");
    add(clk_strip[2].btn[1], clk_cb<-5 * kMinute>, "clock.-5");
    add(clk_strip[2].btn[2], clk_cb<-kMinute>, "clock.-1");
    add(clk_strip[3].btn[0], clk_cb<kMinute>, "clock.+1");
    add(clk_strip[3].btn[1], clk_cb<5 * kMinute>, "clock.+5");
    add(clk_strip[3].btn[2], clk_cb<kHour>, "clock.+1h");
    clk_note = text(b, &nx_r18, col::kMuted, 32, 0, "Dose reminders use this clock.");
    clk_set = button(b, "Set clock", 476, 0, 200, 64, Kind::Primary);
    add(clk_set, [](lv_event_t*) {
      Civil cv = timeutil::to_civil(me->clk);
      cv.second = 0;
      ctx().hub->set_clock(cv, "touch");
    }, "clock.set");
    name(clk_date, "clock.date");
    name(clk_time, "clock.time");
    name(clk_note, "clock.note");
  }

  // Under an alarm bar the tiles get shorter, so Set clock stays in view.
  void layout_date(bool ban) {
    const int h[2] = {ban ? 76 : 100, ban ? 84 : 128};
    const int y[2] = {ban ? 4 : 8, ban ? 88 : 120};
    for (int i = 0; i < 2; ++i) {
      lv_obj_set_y(clk_tile[i], y[i]);
      lv_obj_set_height(clk_tile[i], h[i]);
      for (int k = 0; k < 2; ++k) lv_obj_set_y(clk_strip[i * 2 + k].root, (h[i] - 64) / 2);
    }
    place(clk_date, 0, h[0] / 2 + 9);
    place(clk_time, 0, h[1] / 2 + 14);
    lv_obj_set_y(clk_set, ban ? 184 : 266);
    place(clk_note, 32, ban ? 222 : 304);
  }

  void build_limits() {
    lv_obj_t* b = make(SettingsPage::Limits, "Glucose alarms");
    struct Lim {
      int x;
      Pal p;
      const char* title;
      int lo, hi;
    };
    const Lim lim[2] = {{24, pal::kLightRed, "Low alarm below", cfg::kGlucoseLowMin, cfg::kGlucoseLowMax},
                        {356, pal::kAmber, "High alarm above", cfg::kGlucoseHighMin, cfg::kGlucoseHighMax}};
    lv_obj_t* v[2];
    lv_obj_t* btn[2][2];
    for (int i = 0; i < 2; ++i) {
      lv_obj_t* t = tile(b, lim[i].x, 8, 320, 204, lim[i].p.bg);
      text(t, &nx_s20, lim[i].p.fg, 22, 39, lim[i].title);
      btn[i][0] = button(t, icon::minus, 22, 61, 68, 68, Kind::White, &nx_i28);
      btn[i][1] = button(t, icon::plus, 230, 61, 68, 68, Kind::White, &nx_i28);
      for (lv_obj_t* k : btn[i]) set_color(lv_obj_get_child(k, 0), lim[i].p.fg);
      v[i] = text(t, &nx_m64, lim[i].p.fg, 0, 117, "", At::Center);
      lv_obj_set_style_text_letter_space(v[i], -2, 0);
      text(t, &nx_r18, lim[i].p.fg, 22, 161,
           ("mg/dL. You can set " + std::to_string(lim[i].lo) + " to " + std::to_string(lim[i].hi) + ".").c_str());
    }
    glo = v[0];
    ghi = v[1];
    name(glo, "glow.value");
    name(ghi, "ghigh.value");
    add(btn[0][0], [](lv_event_t*) { step_limits(-cfg::kGlucoseLowStep, 0); }, "glow.-");
    add(btn[0][1], [](lv_event_t*) { step_limits(cfg::kGlucoseLowStep, 0); }, "glow.+");
    add(btn[1][0], [](lv_event_t*) { step_limits(0, -cfg::kGlucoseHighStep); }, "ghigh.-");
    add(btn[1][1], [](lv_event_t*) { step_limits(0, cfg::kGlucoseHighStep); }, "ghigh.+");
    text(b, &nx_r18, col::kMuted, 32, 250, "Changes are saved right away. Ask your doctor which limits fit you.");
  }

  static void step_limits(int lo, int hi) {
    const Settings& s = ctx().hub->settings();
    ctx().hub->set_glucose_limits(s.glucose_low + lo, s.glucose_high + hi);
    me->refresh();
  }

  void build_meter() {
    lv_obj_t* b = make(SettingsPage::Meter, "Glucose meter");
    lv_obj_t* t = tile(b, 24, 8, 652, 176, pal::kBlue.bg);
    lv_obj_t* c = tile(t, 28, 44, 88, 88, 0xFFFFFF, LV_RADIUS_CIRCLE);
    icon_at(c, &nx_i48, pal::kBlue.fg, 20, 20, icon::bt);
    text(t, &nx_s26, pal::kBlue.fg, 140, 69, "Accu-Chek Instant");
    mt_state = text(t, &nx_r20, pal::kBlue.fg, 140, 97);
    mt_last = text(t, &nx_r20, pal::kBlue.fg, 140, 125);
    for (lv_obj_t* l : {mt_state, mt_last}) {
      lv_obj_set_size(l, 492, nx_r20.line_height);
      lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
    }
    add(button(b, "Pair meter", 24, 194, 320, 68, Kind::Primary), [](lv_event_t*) {
      ctx().hub->pair_start();
      open_pair_list();
    }, "meter.pair");
    add(button(b, "Forget this meter", 356, 194, 320, 68), [](lv_event_t*) {
      ctx().hub->forget_meter();
      open_message("Meter forgotten", "Pair it again to get readings.");
    }, "meter.forget");
    name(mt_state, "meter.state");
  }

  void build_sound() {
    lv_obj_t* b = make(SettingsPage::Sound, "Alarm sound");
    struct Snd {
      Pal p;
      const char *title, *what, *id;
      AlarmLevel l;
    };
    static const Snd snd[3] = {
        {pal::kLightRed, "High", "Low glucose, insulin too warm or near freezing", "sound.high", AlarmLevel::High},
        {pal::kLightOrange, "Medium", "High glucose, missed dose", "sound.medium", AlarmLevel::Medium},
        {pal::kAmber, "Low", "Dose due, battery low, getting cold", "sound.low", AlarmLevel::Low}};
    for (int i = 0; i < 3; ++i) {
      lv_obj_t* t = tile(b, 24 + i * 221, 8, 210, 240, snd[i].p.bg);
      text(t, &nx_s26, snd[i].p.fg, 20, 43, snd[i].title);
      para(t, &nx_r18, snd[i].p.fg, 20, 76, 176, snd[i].what, 25);
      lv_obj_t* p = button(t, "Play", 20, 156, 170, 64, Kind::White);
      lv_obj_add_event_cb(p, [](lv_event_t* e) {
        ctx().hub->play_test_sound(static_cast<AlarmLevel>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e))));
      }, LV_EVENT_CLICKED, reinterpret_cast<void*>(static_cast<intptr_t>(snd[i].l)));
      name(p, snd[i].id);
    }
    text(b, &nx_r18, col::kMuted, 32, 290, "The buzzer has one loudness. It cannot be turned up or down.");
  }

  void build_screen() {
    lv_obj_t* b = make(SettingsPage::Display, "Screen");
    lv_obj_t* t = tile(b, 24, 8, 652, 144, pal::kGrey.bg);
    text(t, &nx_s20, col::kText, 20, 37, "Turn off after");
    for (int i = 0; i < 5; ++i) {
      tout[i].create(t, 20 + i * 123, 55, 120, 68,
                     i == 0 ? Segment::Pos::First : i == 4 ? Segment::Pos::Last : Segment::Pos::Middle,
                     {0xFFFFFF, col::kText}, timeout_text(kScreenTimeouts[i]));
      lv_obj_add_event_cb(tout[i].btn, [](lv_event_t* e) {
        ctx().hub->set_screen_timeout(kScreenTimeouts[reinterpret_cast<intptr_t>(lv_event_get_user_data(e))]);
        me->refresh();
      }, LV_EVENT_CLICKED, reinterpret_cast<void*>(static_cast<intptr_t>(i)));
      name(tout[i].btn, std::string("timeout.") + std::to_string(kScreenTimeouts[i]));
    }
    t = tile(b, 24, 164, 652, 100, pal::kGrey.bg);
    text(t, &nx_s20, col::kText, 22, 44, "Keep screen lit");
    text(t, &nx_r18, col::kMuted, 22, 69, "Stops the battery board from switching itself off.");
    keep_sw = toggle(t, 566, 32);
    lv_obj_add_event_cb(keep_sw, [](lv_event_t* e) {
      ctx().hub->set_keep_alive(lv_obj_has_state(static_cast<lv_obj_t*>(lv_event_get_target(e)), LV_STATE_CHECKED));
    }, LV_EVENT_VALUE_CHANGED, nullptr);
    name(keep_sw, "opt.keepalive");
  }

  void build_test() {
    lv_obj_t* b = make(SettingsPage::Test, "Test mode");
    ts_tile = tile(b, 24, 8, 652, 100, pal::kGrey.bg);
    ts_title = text(ts_tile, &nx_s22, col::kText, 22, 44);
    ts_sub = text(ts_tile, &nx_r18, col::kText, 22, 69);
    ts_sw = toggle(ts_tile, 566, 32);
    lv_obj_add_event_cb(ts_sw, [](lv_event_t* e) {
      ctx().hub->set_test_mode(lv_obj_has_state(static_cast<lv_obj_t*>(lv_event_get_target(e)), LV_STATE_CHECKED));
      me->refresh();
    }, LV_EVENT_VALUE_CHANGED, nullptr);
    name(ts_sw, "opt.testmode");
    para(b, &nx_r20, col::kText, 32, 153, 630,
         "Control solution readings can set off glucose alarms while this is on. Use it only to check that the alarms "
         "work.", 30);
    text(b, &nx_r20, col::kMuted, 32, 213, "Those alarms are marked as test mode in the log.");
  }

  void build_about() {
    lv_obj_t* b = make(SettingsPage::About, "Records and about");
    lv_obj_t* t = tile(b, 24, 8, 652, 120, pal::kGrey.bg);
    sd_title = text(t, &nx_s20, col::kText, 22, 54);
    sd_sub = para(t, &nx_r18, col::kMuted, 22, 79, 400, "", 25);
    add(button(t, "Export log", 440, 28, 190, 64, Kind::Primary), [](lv_event_t*) {
      std::string m;
      const bool ok = ctx().hub->export_log(m);
      open_message(ok ? "Log exported" : "Could not export", m);
    }, "records.export");
    t = tile(b, 24, 140, 652, 120, pal::kGrey.bg);
    text(t, &nx_s20, col::kText, 22, 54, "NexusAid hub " NEXUSAID_VERSION);
    ab_sub = text(t, &nx_r18, col::kMuted, 22, 79);
    add(button(t, "Run self-test", 440, 28, 190, 64), [](lv_event_t*) { show(Screen::SelfTest); }, "about.selftest");
  }

  void build(lv_obj_t* parent) override {
    me = this;
    root = box(parent, 0, 0, kPanelW, kH);
    build_menu();
    build_date();
    build_limits();
    build_meter();
    build_sound();
    build_screen();
    build_test();
    build_about();
    open(SettingsPage::Menu);
  }

  void open(SettingsPage p) {
    page = p;
    set_hidden(menu, p != SettingsPage::Menu);
    for (int i = 1; i < 8; ++i) {
      set_hidden(pages[i].root, i != static_cast<int>(p));
      if (i == static_cast<int>(p)) {
        // The back button on show answers to this name.
        name(lv_obj_get_child(pages[i].head, 0), "settings.back");
        lv_obj_scroll_to_y(pages[i].body, 0, LV_ANIM_OFF);
      }
    }
    if (p == SettingsPage::Date) {
      const Hub& h = *ctx().hub;
      const WallTime last = h.remembered_time();
      clk = h.clock_valid() ? h.now() / kMinute * kMinute
            : last          ? last
                            : timeutil::kEarliestValid + 351 * kDay + 7 * kHour;
    }
  }

  void on_show() override { open(SettingsPage::Menu); }

  void refresh_menu(const Hub& h) {
    const Settings& s = h.settings();
    set_text(m_sub[0], h.clock_valid() ? timeutil::date_short(h.now()) + ", " + timeutil::time12(h.now()) : "Not set");
    set_color(m_sub[0], h.clock_valid() ? col::kMuted : col::kWarn);
    set_text(m_sub[1], "Below " + std::to_string(s.glucose_low) + ", above " + std::to_string(s.glucose_high));
    set_text(m_sub[2], h.meter_bonded() ? "Paired" : "Not paired");
    set_text(m_sub[3], "Try the three sounds");
    set_text(m_sub[4], s.screen_timeout_s ? std::string("Turns off after ") + timeout_text(s.screen_timeout_s) : "Stays on");
    set_text(m_sub[5], s.cold_caution ? "Warns at 4 \xC2\xB0" "C" : "Off");
    set_text(m_sub[6], h.test_mode() ? "On, " + std::to_string(h.test_mode_minutes_left()) + " min left" : "Off");
    set_text(m_sub[7], h.sd_ok() ? "SD card in" : "No SD card");
    toggle_set(cold_sw, s.cold_caution);
  }

  static std::string weekday_long(WallTime t) {
    static const char* d[7] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
    static const char* m[12] = {"January", "February", "March",     "April",   "May",      "June",
                                "July",    "August",   "September", "October", "November", "December"};
    const Civil c = timeutil::to_civil(t);
    return std::string(d[timeutil::weekday(t)]) + " " + std::to_string(c.day) + " " + m[c.month - 1] + " " +
           std::to_string(c.year);
  }

  void refresh() override {
    Hub& h = *ctx().hub;
    const Settings& s = h.settings();
    if (banner_ != static_cast<int>(banner_on())) {
      banner_ = banner_on();
      layout_menu(banner_);
      layout_date(banner_);
      for (int i = 1; i < 8; ++i) pages[i].layout(banner_);
    }
    switch (page) {
      case SettingsPage::Menu: refresh_menu(h); break;
      case SettingsPage::Date:
        set_text(clk_date, weekday_long(clk));
        set_text(clk_time, timeutil::time12(clk));
        set_text(clk_note, h.clock_valid() || !h.remembered_time() ? "Dose reminders use this clock."
                                                                   : "This is the last saved time. Check it first.");
        break;
      case SettingsPage::Limits:
        set_text(glo, std::to_string(s.glucose_low));
        set_text(ghi, std::to_string(s.glucose_high));
        break;
      case SettingsPage::Meter: {
        const MeterState ms = h.meter_state();
        std::string st = meter_state_text(ms);
        if (h.meter_bonded() && ms != MeterState::Waiting && ms != MeterState::NotPaired) st = "Paired. " + st;
        set_text(mt_state, st);
        set_text(mt_last, h.last_meter_data() ? "Last data: " + timeutil::when(h.last_meter_data(), h.now()) +
                                                    ". Record no. " + std::to_string(h.last_seq()) + "."
                                              : std::string("No data yet."));
        break;
      }
      case SettingsPage::Display:
        for (int i = 0; i < 5; ++i) tout[i].set(s.screen_timeout_s == kScreenTimeouts[i]);
        toggle_set(keep_sw, s.keep_alive);
        break;
      case SettingsPage::Test: {
        const bool on = h.test_mode();
        const Pal p = on ? pal::kAmber : pal::kGrey;
        set_bg(ts_tile, p.bg);
        set_text(ts_title, on ? "Test mode is on" : "Test mode is off");
        set_text(ts_sub, on ? "Turns itself off in " + std::to_string(h.test_mode_minutes_left()) + " minutes"
                            : "Turns itself off after " + std::to_string(cfg::kTestModeAutoOffMin) + " minutes");
        for (lv_obj_t* o : {ts_title, ts_sub}) set_color(o, p.fg);
        toggle_set(ts_sw, on);
        break;
      }
      case SettingsPage::About: {
        const bool sd = h.sd_ok();
        set_text(sd_title, sd ? "SD card in" : "No SD card");
        set_text(sd_sub, sd ? "Every record is copied to it." : "Records are kept in the hub and copied when a card is in.");
        place(sd_title, 22, sd ? 54 : 42);
        place(sd_sub, 22, sd ? 79 : 67);
        set_text(ab_sub, std::to_string(h.readings().size()) + " readings and " + std::to_string(h.injections().size()) +
                             " injections kept");
        break;
      }
      default: break;
    }
  }
};

SettingsScreen* SettingsScreen::me = nullptr;

}  // namespace

void settings_open(SettingsPage p) {
  SettingsScreen::me->open(p);
  SettingsScreen::me->refresh();
}

ScreenView* make_schedule() { return new ScheduleScreen(); }
ScreenView* make_settings() { return new SettingsScreen(); }

}  // namespace ui
