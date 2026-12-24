// Frame around every screen: status bar, alarm banner, toast, bottom bar.
#include <cstdio>
#include <memory>

#include "ui_internal.h"

namespace ui {

namespace {

struct Frame {
  lv_obj_t* scr = nullptr;
  // status bar
  lv_obj_t* time = nullptr;
  lv_obj_t* date = nullptr;
  lv_obj_t* testmode = nullptr;
  lv_obj_t* bt = nullptr;
  lv_obj_t* sd = nullptr;
  lv_obj_t* batt = nullptr;
  lv_obj_t* batt_pct = nullptr;
  // content
  lv_obj_t* body = nullptr;  // flex column: screen area + banner
  lv_obj_t* area = nullptr;
  // banner
  lv_obj_t* banner = nullptr;
  lv_obj_t* ban_stripe = nullptr;
  lv_obj_t* ban_title = nullptr;
  lv_obj_t* ban_detail = nullptr;
  lv_obj_t* ban_record = nullptr;
  lv_obj_t* ban_silence = nullptr;
  lv_obj_t* ban_quiet = nullptr;
  lv_obj_t* ban_more = nullptr;
  // setup notices (e.g. "Set the time")
  lv_obj_t* ban_icon = nullptr;
  lv_obj_t* ban_tag = nullptr;
  lv_obj_t* ban_action = nullptr;
  lv_obj_t* ban_chev = nullptr;
  // toast
  lv_obj_t* toast = nullptr;
  lv_obj_t* toast_text = nullptr;
  lv_obj_t* toast_undo = nullptr;
  // nav
  lv_obj_t* nav = nullptr;
  lv_obj_t* nav_btn[5] = {};
  lv_obj_t* nav_mark[5] = {};
  std::unique_ptr<ScreenView> views[6];
  Screen cur = Screen::Home;
  bool banner_on = false;
};

Frame& F() {
  static Frame f;
  return f;
}

Ctx g_ctx;

const char* kNavIcon[5] = {LV_SYMBOL_HOME, LV_SYMBOL_TINT, LV_SYMBOL_EDIT, LV_SYMBOL_BELL, LV_SYMBOL_SETTINGS};
const char* kNavText[5] = {"Home", "Glucose", "Insulin", "Schedule", "Settings"};
const char* kNavId[5] = {"nav.home", "nav.glucose", "nav.insulin", "nav.schedule", "nav.settings"};

void nav_cb(lv_event_t* e) {
  int i = static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
  show(static_cast<Screen>(i));
}

void record_cb(lv_event_t*) { open_record_dialog(); }
void silence_cb(lv_event_t*) {
  ctx().hub->silence_alarms();
  refresh();
}
void more_cb(lv_event_t*) { open_alarm_list(); }
void setup_cb(lv_event_t*) { show(Screen::Settings); }

// How a "you need to set something up" notice looks (see set_setup_style).
int g_setup_style = 2;  // Apa chose 21 Dec 2026: power-on prompt + tagged banner

bool is_setup(const ActiveAlarm& a) { return a.c.kind == AlarmKind::ClockNotSet; }
void undo_cb(lv_event_t*) {
  ctx().hub->undo_injection();
  refresh();
}

uint32_t level_color(AlarmLevel l) {
  switch (l) {
    case AlarmLevel::High: return col::kBad;
    case AlarmLevel::Medium: return col::kWarn;
    case AlarmLevel::Low: return col::kInfo;
    default: return col::kMuted;
  }
}

void build_status(lv_obj_t* scr) {
  Frame& f = F();
  lv_obj_t* bar = lv_obj_create(scr);
  lv_obj_set_pos(bar, 0, 0);
  lv_obj_set_size(bar, kW, kStatusH);
  lv_obj_set_style_bg_color(bar, lv_color_hex(col::kBar), 0);
  lv_obj_set_style_border_width(bar, 0, 0);
  lv_obj_set_style_radius(bar, 0, 0);
  lv_obj_set_style_pad_hor(bar, 16, 0);
  lv_obj_set_style_pad_ver(bar, 0, 0);
  no_scroll(bar);
  f.time = label(bar, f_b30(), col::kText, "--:--");
  lv_obj_align(f.time, LV_ALIGN_LEFT_MID, 0, 0);
  f.date = label(bar, f_24(), col::kMuted, "");
  lv_obj_align_to(f.date, f.time, LV_ALIGN_OUT_RIGHT_MID, 16, 2);
  f.batt_pct = label(bar, f_b22(), col::kText, "");
  lv_obj_align(f.batt_pct, LV_ALIGN_RIGHT_MID, 0, 0);
  f.batt = label(bar, f_28(), col::kOk, LV_SYMBOL_BATTERY_FULL);
  f.sd = label(bar, f_24(), col::kMuted, LV_SYMBOL_SD_CARD);
  f.bt = label(bar, f_24(), col::kMuted, LV_SYMBOL_BLUETOOTH);
  f.testmode = label(bar, f_b22(), col::kWarn, "");
  name(f.time, "status.time");
  name(f.batt_pct, "status.battery");
}

void layout_status() {
  Frame& f = F();
  align(f.batt_pct, LV_ALIGN_RIGHT_MID, 0, 0);
  align_beside(f.batt, f.batt_pct, LV_ALIGN_OUT_LEFT_MID, -8, 0);
  align_beside(f.sd, f.batt, LV_ALIGN_OUT_LEFT_MID, -22, 0);
  align_beside(f.bt, f.sd, LV_ALIGN_OUT_LEFT_MID, -22, 0);
  align_beside(f.testmode, f.bt, LV_ALIGN_OUT_LEFT_MID, -22, 0);
  align_beside(f.date, f.time, LV_ALIGN_OUT_RIGHT_MID, 16, 2);
}

void build_banner(lv_obj_t* parent) {
  Frame& f = F();
  f.banner = lv_obj_create(parent);
  lv_obj_set_size(f.banner, kW, kBannerH);
  lv_obj_set_style_radius(f.banner, 0, 0);
  lv_obj_set_style_border_width(f.banner, 0, 0);
  lv_obj_set_style_bg_color(f.banner, lv_color_hex(0x2A1416), 0);
  lv_obj_set_style_pad_all(f.banner, 0, 0);
  no_scroll(f.banner);
  f.ban_stripe = lv_obj_create(f.banner);
  lv_obj_set_size(f.ban_stripe, 10, kBannerH);
  lv_obj_set_pos(f.ban_stripe, 0, 0);
  lv_obj_set_style_radius(f.ban_stripe, 0, 0);
  lv_obj_set_style_border_width(f.ban_stripe, 0, 0);
  f.ban_title = label(f.banner, f_b22(), col::kText, "");
  lv_obj_set_pos(f.ban_title, 24, 10);
  lv_obj_set_width(f.ban_title, 420);
  lv_label_set_long_mode(f.ban_title, LV_LABEL_LONG_MODE_DOTS);
  f.ban_detail = label(f.banner, f_16(), col::kMuted, "");
  lv_obj_set_pos(f.ban_detail, 24, 44);
  lv_obj_set_width(f.ban_detail, 420);
  lv_label_set_long_mode(f.ban_detail, LV_LABEL_LONG_MODE_DOTS);
  f.ban_more = button(f.banner, "+1", 64, 58, false);
  lv_obj_align(f.ban_more, LV_ALIGN_RIGHT_MID, -10, 0);
  lv_obj_add_event_cb(f.ban_more, more_cb, LV_EVENT_CLICKED, nullptr);
  f.ban_silence = button(f.banner, "Silence", 130, 58, false);
  lv_obj_add_event_cb(f.ban_silence, silence_cb, LV_EVENT_CLICKED, nullptr);
  f.ban_quiet = label(f.banner, f_16(), col::kMuted, "");
  lv_obj_set_style_text_align(f.ban_quiet, LV_TEXT_ALIGN_CENTER, 0);
  f.ban_record = button(f.banner, "Record", 120, 58, true);
  lv_obj_add_event_cb(f.ban_record, record_cb, LV_EVENT_CLICKED, nullptr);
  // Setup notice parts, hidden for ordinary alarms.
  f.ban_icon = label(f.banner, f_28(), col::kInfo, LV_SYMBOL_SETTINGS);
  f.ban_tag = label(f.banner, f_16(), col::kInfo, "SETUP NEEDED");
  lv_obj_set_style_text_letter_space(f.ban_tag, 2, 0);
  f.ban_action = button(f.banner, "Set time", 150, 58, true);
  lv_obj_align(f.ban_action, LV_ALIGN_RIGHT_MID, -12, 0);
  lv_obj_add_event_cb(f.ban_action, setup_cb, LV_EVENT_CLICKED, nullptr);
  f.ban_chev = label(f.banner, f_28(), col::kInfo, LV_SYMBOL_RIGHT);
  // Only a setup notice can be pressed, so this colour shows for nothing else.
  lv_obj_set_style_bg_color(f.banner, lv_color_hex(0x16344E), LV_STATE_PRESSED);
  lv_obj_add_event_cb(f.banner, [](lv_event_t*) {
    const auto& act = ctx().hub->alarms().active();
    if (g_setup_style == 2 && !act.empty() && is_setup(act.front())) show(Screen::Settings);
  }, LV_EVENT_CLICKED, nullptr);
  for (lv_obj_t* o : {f.ban_icon, f.ban_tag, f.ban_action, f.ban_chev}) lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
  name(f.ban_action, "banner.setup");
  name(f.ban_silence, "banner.silence");
  name(f.ban_record, "banner.record");
  name(f.ban_more, "banner.more");
  name(f.ban_title, "banner.title");
  lv_obj_add_flag(f.banner, LV_OBJ_FLAG_HIDDEN);
}

void build_nav(lv_obj_t* scr) {
  Frame& f = F();
  f.nav = lv_obj_create(scr);
  lv_obj_set_pos(f.nav, 0, kH - kNavH);
  lv_obj_set_size(f.nav, kW, kNavH);
  lv_obj_set_style_bg_color(f.nav, lv_color_hex(col::kBar), 0);
  lv_obj_set_style_radius(f.nav, 0, 0);
  lv_obj_set_style_border_width(f.nav, 0, 0);
  lv_obj_set_style_pad_all(f.nav, 0, 0);
  no_scroll(f.nav);
  const int w = kW / 5;
  for (int i = 0; i < 5; ++i) {
    lv_obj_t* b = lv_button_create(f.nav);
    lv_obj_set_pos(b, i * w, 0);
    lv_obj_set_size(b, w, kNavH);
    lv_obj_set_style_bg_opa(b, LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_20, LV_STATE_PRESSED);
    lv_obj_set_style_bg_color(b, lv_color_hex(col::kAccent), LV_STATE_PRESSED);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_radius(b, 0, 0);
    lv_obj_set_style_pad_all(b, 0, 0);
    lv_obj_t* ic = label(b, f_24(), col::kText, kNavIcon[i]);
    lv_obj_align(ic, LV_ALIGN_TOP_MID, 0, 8);
    lv_obj_t* tx = label(b, f_20(), col::kText, kNavText[i]);
    lv_obj_align(tx, LV_ALIGN_BOTTOM_MID, 0, -5);
    lv_obj_add_event_cb(b, nav_cb, LV_EVENT_CLICKED, reinterpret_cast<void*>(static_cast<intptr_t>(i)));
    f.nav_btn[i] = b;
    name(b, kNavId[i]);
    lv_obj_t* m = lv_obj_create(f.nav);
    lv_obj_set_pos(m, i * w + 12, 0);
    lv_obj_set_size(m, w - 24, 4);
    lv_obj_set_style_bg_color(m, lv_color_hex(col::kAccent), 0);
    lv_obj_set_style_border_width(m, 0, 0);
    lv_obj_set_style_radius(m, 2, 0);
    lv_obj_remove_flag(m, LV_OBJ_FLAG_CLICKABLE);
    f.nav_mark[i] = m;
  }
}

void build_toast(lv_obj_t* scr) {
  Frame& f = F();
  f.toast = lv_obj_create(scr);
  lv_obj_set_size(f.toast, LV_SIZE_CONTENT, 64);
  lv_obj_set_style_bg_color(f.toast, lv_color_hex(0x26352E), 0);
  lv_obj_set_style_radius(f.toast, 14, 0);
  lv_obj_set_style_border_width(f.toast, 2, 0);
  lv_obj_set_style_border_color(f.toast, lv_color_hex(col::kLine), 0);
  lv_obj_set_style_pad_hor(f.toast, 18, 0);
  lv_obj_set_style_pad_ver(f.toast, 0, 0);
  lv_obj_set_flex_flow(f.toast, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(f.toast, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(f.toast, 18, 0);
  no_scroll(f.toast);
  f.toast_text = label(f.toast, f_b22(), col::kText, "");
  f.toast_undo = button(f.toast, "Undo", 110, 50, true);
  lv_obj_add_event_cb(f.toast_undo, undo_cb, LV_EVENT_CLICKED, nullptr);
  name(f.toast_undo, "toast.undo");
  name(f.toast_text, "toast.text");
  lv_obj_add_flag(f.toast, LV_OBJ_FLAG_HIDDEN);
}

void refresh_status() {
  Frame& f = F();
  Hub& h = *ctx().hub;
  if (h.clock_valid()) {
    set_text(f.time, timeutil::time12(h.now()));
    set_text(f.date, timeutil::date_short(h.now()));
    set_color(f.time, col::kText);
  } else {
    set_text(f.time, "Set the time");
    set_text(f.date, "");
    set_color(f.time, col::kWarn);
  }
  set_text(f.testmode, h.test_mode() ? "TEST MODE " + std::to_string(h.test_mode_minutes_left()) + " min" : "");
  uint32_t btc = col::kDim;
  switch (h.meter_state()) {
    case MeterState::Waiting: btc = col::kInfo; break;
    case MeterState::Scanning:
    case MeterState::Connecting:
    case MeterState::NeedPasskey:
    case MeterState::Syncing: btc = col::kOk; break;
    case MeterState::Error: btc = col::kWarn; break;
    default: btc = col::kDim;
  }
  set_color(f.bt, btc);
  set_color(f.sd, h.sd_ok() ? col::kOk : h.storage_ok() ? col::kDim : col::kBad);
  const BatteryMonitor& b = h.battery();
  if (b.ok()) {
    int p = b.percent();
    const char* sym = p > 80   ? LV_SYMBOL_BATTERY_FULL
                      : p > 55 ? LV_SYMBOL_BATTERY_3
                      : p > 30 ? LV_SYMBOL_BATTERY_2
                      : p > 10 ? LV_SYMBOL_BATTERY_1
                               : LV_SYMBOL_BATTERY_EMPTY;
    set_text(f.batt, sym);
    set_color(f.batt, p < 20 ? col::kBad : p < 35 ? col::kWarn : col::kOk);
    set_text(f.batt_pct, (b.charging() ? std::string(LV_SYMBOL_CHARGE " ") : std::string()) + std::to_string(p) + "%");
  } else {
    set_text(f.batt, LV_SYMBOL_BATTERY_EMPTY);
    set_color(f.batt, col::kDim);
    set_text(f.batt_pct, "--%");
  }
  layout_status();
}

void refresh_banner() {
  Frame& f = F();
  Hub& h = *ctx().hub;
  const auto& act = h.alarms().active();
  // A setup notice ("Set the time") hides while Settings is open: the user is
  // already where it points, and the banner would cover settings rows.
  bool show_it = !act.empty() && !(is_setup(act.front()) && f.cur == Screen::Settings);
  if (show_it != f.banner_on) {
    f.banner_on = show_it;
    set_hidden(f.banner, !show_it);
    lv_obj_update_layout(f.body);
  }
  if (!show_it) return;
  const ActiveAlarm& a = act.front();
  uint32_t c = level_color(a.c.level);
  set_bg(f.ban_stripe, c);
  const bool setup = is_setup(a);
  uint32_t bg = setup                             ? 0x10263A
                : a.c.level == AlarmLevel::High   ? 0x3A1518
                : a.c.level == AlarmLevel::Medium ? 0x3A2A10
                : a.c.level == AlarmLevel::Low    ? 0x122A3E
                                                  : 0x1F2A25;
  set_bg(f.banner, bg);
  set_text(f.ban_title, a.c.title);
  set_text(f.ban_detail, a.c.detail);
  // Setup notices: a gear and a "Set time" button (style 1 and 3), or a
  // "SETUP NEEDED" tag with a bell and a tappable banner (style 2).
  const int st = setup ? g_setup_style : 0;
  set_hidden(f.ban_icon, !setup);
  set_hidden(f.ban_tag, st != 2);
  set_hidden(f.ban_action, !(st == 1 || st == 3));
  set_hidden(f.ban_chev, st != 2);
  if (setup) {
    set_text(f.ban_icon, st == 2 ? LV_SYMBOL_BELL : LV_SYMBOL_SETTINGS);
    align(f.ban_icon, LV_ALIGN_LEFT_MID, 24, 0);
    lv_obj_set_pos(f.ban_tag, 70, 6);
    lv_obj_set_pos(f.ban_title, 70, st == 2 ? 26 : 10);
    lv_obj_set_pos(f.ban_detail, 70, st == 2 ? 52 : 44);
    if (st == 2) {
      lv_obj_add_flag(f.banner, LV_OBJ_FLAG_CLICKABLE);
    }
  } else {
    lv_obj_set_pos(f.ban_title, 24, 10);
    lv_obj_set_pos(f.ban_detail, 24, 44);
    lv_obj_remove_flag(f.banner, LV_OBJ_FLAG_CLICKABLE);
  }
  bool any = h.alarms().any_sounding();
  int more = static_cast<int>(act.size()) - 1;
  set_hidden(f.ban_more, more <= 0);
  if (more > 0) button_set_text(f.ban_more, "+" + std::to_string(more));
  set_hidden(f.ban_silence, !any);
  std::string quiet;
  if (!any && a.c.level != AlarmLevel::Info && a.silenced_until > h.mono()) {
    WallTime until = h.now() + (a.silenced_until - h.mono()) / 1000;
    quiet = "Quiet until\n" + timeutil::time12(until);
  }
  set_text(f.ban_quiet, quiet);
  set_hidden(f.ban_quiet, quiet.empty());
  set_hidden(f.ban_record, !a.c.offer_record);
  // Right-to-left: [+N] [Silence | Quiet] [Record]
  int x = more > 0 ? -84 : -10;
  lv_obj_t* mid = any ? f.ban_silence : (!quiet.empty() ? f.ban_quiet : nullptr);
  if (mid) {
    align(mid, LV_ALIGN_RIGHT_MID, x, 0);
    lv_obj_update_layout(mid);
    x -= lv_obj_get_width(mid) + 10;
  }
  if (a.c.offer_record) align(f.ban_record, LV_ALIGN_RIGHT_MID, x, 0);
  // The arrow sits left of the "+N" button, never on top of it.
  if (st == 2) align(f.ban_chev, LV_ALIGN_RIGHT_MID, more > 0 ? -94 : -20, 0);
  int right = -x + (a.c.offer_record ? 130 : 0);
  if (st == 1 || st == 3) right += 160;
  if (st == 2) right += 40;
  int w = kW - (setup ? 70 : 24) - right - 10;
  lv_obj_set_width(f.ban_title, w);
  lv_obj_set_width(f.ban_detail, w);
}

void refresh_toast() {
  Frame& f = F();
  const Toast* t = ctx().hub->toast();
  set_hidden(f.toast, t == nullptr);
  if (!t) return;
  set_text(f.toast_text, t->msg);
  set_hidden(f.toast_undo, !t->undo);
  lv_obj_update_layout(f.toast);
  int y = kH - kNavH - (f.banner_on ? kBannerH : 0) - 64 - 12;
  align(f.toast, LV_ALIGN_TOP_MID, 0, y);
  if (lv_obj_get_index(f.toast) != static_cast<int32_t>(lv_obj_get_child_count(f.scr)) - 1) lv_obj_move_foreground(f.toast);
}

}  // namespace

Ctx& ctx() { return g_ctx; }

int content_height() { return kContentH - (F().banner_on ? kBannerH : 0); }

const char* screen_name(Screen s) {
  switch (s) {
    case Screen::Home: return "home";
    case Screen::Glucose: return "glucose";
    case Screen::Insulin: return "insulin";
    case Screen::Schedule: return "schedule";
    case Screen::Settings: return "settings";
    case Screen::SelfTest: return "selftest";
  }
  return "";
}

void init(Hub& hub, SelfTest& st) {
  Frame& f = F();
  g_ctx.hub = &hub;
  g_ctx.st = &st;
  reset_setup_prompt();
  f.scr = lv_screen_active();
  lv_obj_set_style_bg_color(f.scr, lv_color_hex(col::kBg), 0);
  lv_obj_set_style_text_color(f.scr, lv_color_hex(col::kText), 0);
  no_scroll(f.scr);

  f.body = lv_obj_create(f.scr);
  lv_obj_set_pos(f.body, 0, kContentY);
  lv_obj_set_size(f.body, kW, kContentH);
  lv_obj_set_style_bg_opa(f.body, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(f.body, 0, 0);
  lv_obj_set_style_radius(f.body, 0, 0);
  lv_obj_set_style_pad_all(f.body, 0, 0);
  lv_obj_set_style_pad_row(f.body, 0, 0);
  lv_obj_set_flex_flow(f.body, LV_FLEX_FLOW_COLUMN);
  no_scroll(f.body);
  f.area = lv_obj_create(f.body);
  lv_obj_set_width(f.area, kW);
  lv_obj_set_flex_grow(f.area, 1);
  lv_obj_set_style_bg_opa(f.area, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(f.area, 0, 0);
  lv_obj_set_style_radius(f.area, 0, 0);
  lv_obj_set_style_pad_all(f.area, 0, 0);
  no_scroll(f.area);
  g_ctx.content = f.area;
  build_banner(f.body);
  build_status(f.scr);
  build_nav(f.scr);

  f.views[0].reset(make_home());
  f.views[1].reset(make_glucose());
  f.views[2].reset(make_insulin());
  f.views[3].reset(make_schedule());
  f.views[4].reset(make_settings());
  f.views[5].reset(make_selftest());
  for (auto& v : f.views) {
    v->build(f.area);
    lv_obj_add_flag(v->root, LV_OBJ_FLAG_HIDDEN);
  }
  build_toast(f.scr);
  show(Screen::Home);
  refresh();
}

void show(Screen s) {
  Frame& f = F();
  int i = static_cast<int>(s);
  // Leaving the self-test in the middle of the backlight step must not leave
  // the screen dark: alarms could not switch it on again.
  if (s != Screen::SelfTest) ctx().hub->selftest_backlight(-1);
  for (int k = 0; k < 6; ++k) set_hidden(f.views[k]->root, k != i);
  for (int k = 0; k < 5; ++k) set_hidden(f.nav_mark[k], k != i);
  f.cur = s;
  f.views[i]->on_show();
  f.views[i]->refresh();
  refresh_banner();  // a setup notice hides on Settings at once
}

Screen current() { return F().cur; }

void set_setup_style(int s) { g_setup_style = s; }
int setup_style() { return g_setup_style; }

void refresh() {
  Frame& f = F();
  refresh_status();
  refresh_banner();
  f.views[static_cast<int>(f.cur)]->refresh();
  dialogs_refresh();
  refresh_toast();
  ctx().hub->on_modal(dialog_open());
}

}  // namespace ui
