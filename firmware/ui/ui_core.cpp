// Frame around every page: menu on the left, status line, alarm bar, message.
#include <algorithm>
#include <cstdio>
#include <memory>

#include "ui_internal.h"

namespace ui {

namespace {

struct Frame {
  lv_obj_t* scr = nullptr;
  lv_obj_t* panel = nullptr;
  // status line
  lv_obj_t* time = nullptr;
  lv_obj_t* date = nullptr;
  lv_obj_t* testmode = nullptr;
  lv_obj_t* bt = nullptr;
  lv_obj_t* sd = nullptr;
  lv_obj_t* batt = nullptr;
  lv_obj_t* batt_pct = nullptr;
  std::string status_key;
  // alarm bar
  lv_obj_t* banner = nullptr;
  lv_obj_t* ban_icon = nullptr;
  lv_obj_t* ban_title = nullptr;
  lv_obj_t* ban_detail = nullptr;
  lv_obj_t* ban_record = nullptr;
  lv_obj_t* ban_more = nullptr;
  lv_obj_t* ban_silence = nullptr;
  lv_obj_t* ban_setup = nullptr;
  lv_obj_t* ban_quiet = nullptr;
  lv_obj_t* ban_quiet_icon = nullptr;
  lv_obj_t* ban_quiet_text = nullptr;
  std::string ban_key;
  bool banner_on = false;
  // message
  lv_obj_t* toast = nullptr;
  lv_obj_t* toast_text = nullptr;
  lv_obj_t* toast_undo = nullptr;
  // menu
  lv_obj_t* nav_pill[5] = {};
  lv_obj_t* nav_icon[5] = {};
  lv_obj_t* nav_text[5] = {};
  std::unique_ptr<ScreenView> views[6];
  Screen cur = Screen::Home;
};

Frame& F() {
  static Frame f;
  return f;
}

Ctx g_ctx;

const char* kNavIcon[5] = {icon::home, icon::drop, icon::pen, icon::cal, icon::set};
const char* kNavText[5] = {"Home", "Glucose", "Insulin", "Schedule", "Settings"};
const char* kNavId[5] = {"nav.home", "nav.glucose", "nav.insulin", "nav.schedule", "nav.settings"};

void build_nav(lv_obj_t* scr) {
  Frame& f = F();
  for (int i = 0; i < 5; ++i) {
    lv_obj_t* b = box(scr, 0, 30 + i * 84, kNavW, 84);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    f.nav_pill[i] = tile(b, 20, 13, 60, 34, col::kBg, LV_RADIUS_CIRCLE);
    f.nav_icon[i] = icon_at(b, &nx_i24, col::kMuted, 38, 18, kNavIcon[i]);
    f.nav_text[i] = text(b, &nx_r16, col::kMuted, 0, 66, kNavText[i], At::Center);
    lv_obj_add_event_cb(b, [](lv_event_t* e) {
      show(static_cast<Screen>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e))));
    }, LV_EVENT_CLICKED, reinterpret_cast<void*>(static_cast<intptr_t>(i)));
    name(b, kNavId[i]);
  }
}

void refresh_nav() {
  Frame& f = F();
  // The self-test belongs to Settings.
  const int cur = f.cur == Screen::SelfTest ? 4 : static_cast<int>(f.cur);
  for (int i = 0; i < 5; ++i) {
    const bool on = i == cur;
    set_bg(f.nav_pill[i], on ? col::kSelBg : col::kBg);
    set_color(f.nav_icon[i], on ? col::kSelText : col::kMuted);
    set_color(f.nav_text[i], on ? col::kSelText : col::kMuted);
    set_font(f.nav_text[i], on ? &nx_s16 : &nx_r16);
  }
}

// ---------------------------------------------------------------- status line

void build_status(lv_obj_t* p) {
  Frame& f = F();
  f.time = text(p, &nx_s22, col::kText, kMargin, 38, "--:--");
  f.date = text(p, &nx_r20, col::kMuted, 0, 38);
  f.batt_pct = text(p, &nx_r18, col::kMuted, kMargin, 37, "", At::Right);
  f.batt = icon_at(p, &nx_i22, col::kMuted, 0, 20, icon::bat);
  f.sd = icon_at(p, &nx_i22, col::kMuted, 0, 20, icon::sd);
  f.bt = icon_at(p, &nx_i22, col::kMuted, 0, 20, icon::bt);
  f.testmode = tile(p, 0, 16, 10, 30, pal::kAmber.bg, LV_RADIUS_CIRCLE);
  text(f.testmode, &nx_s18, pal::kAmber.fg, 0, 21, "", At::Center);
  name(f.time, "status.time");
  name(f.batt_pct, "status.battery");
}

void refresh_status() {
  Frame& f = F();
  Hub& h = *ctx().hub;
  const bool ok = h.clock_valid();
  const std::string time = ok ? timeutil::time12(h.now()) : "Set the time";
  const std::string date = ok ? timeutil::date_short(h.now()) : "";
  const std::string test = h.test_mode() ? "Test mode, " + std::to_string(h.test_mode_minutes_left()) + " min" : "";
  uint32_t btc = col::kMuted;
  const char* bti = icon::bt;
  switch (h.meter_state()) {
    case MeterState::Scanning:
    case MeterState::Connecting:
    case MeterState::NeedPasskey:
    case MeterState::Syncing: btc = col::kPrimary; break;
    case MeterState::Error: btc = col::kBad; break;
    case MeterState::Waiting: break;
    default: bti = icon::btoff;
  }
  const BatteryMonitor& b = h.battery();
  const int pct = b.ok() ? b.percent() : -1;
  const char* bi = pct < 0 ? icon::batlow : b.charging() ? icon::chg : pct <= 30 ? icon::batlow : icon::bat;
  const uint32_t bc = pct >= 0 && pct < 20 ? col::kBad : pct < 0 ? 0x8A8F98 : col::kMuted;
  const std::string bt = pct < 0 ? "--%" : std::to_string(pct) + "%";
  const std::string key = time + "|" + date + "|" + test + "|" + bti + std::to_string(btc) + "|" + bi + bt +
                          std::to_string(bc) + (h.sd_ok() ? "s" : h.storage_ok() ? "-" : "x");
  if (key == f.status_key) return;
  f.status_key = key;
  set_text(f.time, time);
  set_color(f.time, ok ? col::kText : col::kWarn);
  set_text(f.date, date);
  lv_obj_set_x(f.date, kMargin + text_width(f.time) + 10);
  // From the right: percent, battery, card, Bluetooth, test mode.
  set_text(f.batt_pct, bt);
  int x = kPanelW - kMargin - text_width(f.batt_pct);
  auto left = [&x](lv_obj_t* o, int w, int gap) {
    x -= w + gap;
    lv_obj_set_x(o, x);
  };
  set_text(f.batt, bi);
  set_color(f.batt, bc);
  left(f.batt, 22, 8);
  // No card: no icon. A broken memory shows it in red.
  const bool sd = h.sd_ok() || !h.storage_ok();
  set_hidden(f.sd, !sd);
  set_color(f.sd, h.storage_ok() ? col::kMuted : col::kBad);
  if (sd) left(f.sd, 22, 8);
  set_text(f.bt, bti);
  set_color(f.bt, btc);
  left(f.bt, 22, 8);
  set_hidden(f.testmode, test.empty());
  if (!test.empty()) {
    lv_obj_t* l = lv_obj_get_child(f.testmode, 0);
    set_text(l, test);
    const int w = text_width(l) + 28;
    lv_obj_set_width(f.testmode, w);
    left(f.testmode, w, 12);
  }
}

// ---------------------------------------------------------------- alarm bar

bool is_setup(const ActiveAlarm& a) { return a.c.kind == AlarmKind::ClockNotSet; }

// Which alarm the bar shows on this page, or null for no bar.
// Home says "Due now" and "Set the time" in the dose tile, so the bar would
// only say it twice (Apa, 27 Dec 2026). Settings is where the time is set.
// Sound and timing do not change.
const ActiveAlarm* bar_alarm() {
  const Screen cur = F().cur;
  for (const ActiveAlarm& a : ctx().hub->alarms().active()) {
    if (cur == Screen::Home && (is_setup(a) || a.c.kind == AlarmKind::DoseDue)) continue;
    if (cur == Screen::Settings && is_setup(a)) continue;
    // The self-test lists missing parts itself and needs the whole page.
    if (cur == Screen::SelfTest && a.c.level == AlarmLevel::Info) continue;
    return &a;
  }
  return nullptr;
}

void build_banner(lv_obj_t* p) {
  Frame& f = F();
  f.banner = tile(p, kMargin, kBannerY, kInnerW, kBannerH, pal::kRed.bg);
  f.ban_icon = icon_at(f.banner, &nx_i34, 0xFFFFFF, 18, 27, icon::warn);
  f.ban_title = text(f.banner, &nx_s22, 0xFFFFFF, 66, 41);
  f.ban_detail = para(f.banner, &nx_r18, 0xFFFFFF, 66, 64, 300, "", 21);
  f.ban_record = button(f.banner, "Record", 0, 14, 100, 60, Kind::OnRed, &nx_s18);
  f.ban_more = button(f.banner, "1 more", 0, 14, 92, 60, Kind::OnRed, &nx_s18);
  f.ban_silence = button(f.banner, "Silence", 0, 14, 104, 60, Kind::OnRed, &nx_s18);
  f.ban_setup = button(f.banner, "Set time", 0, 14, 120, 60, Kind::White, &nx_s18);
  f.ban_quiet = box(f.banner, 0, 0, 104, kBannerH);
  f.ban_quiet_icon = icon_at(f.ban_quiet, &nx_i24, 0xFFFFFF, 40, 8, icon::mute);
  f.ban_quiet_text = text(f.ban_quiet, &nx_s18, 0xFFFFFF, 0, 51, "", At::Center);
  lv_obj_add_event_cb(f.ban_record, [](lv_event_t*) { open_record_dialog(); }, LV_EVENT_CLICKED, nullptr);
  lv_obj_add_event_cb(f.ban_more, [](lv_event_t*) { open_alarm_list(); }, LV_EVENT_CLICKED, nullptr);
  lv_obj_add_event_cb(f.ban_setup, [](lv_event_t*) { show_settings(SettingsPage::Date); }, LV_EVENT_CLICKED, nullptr);
  lv_obj_add_event_cb(f.ban_silence, [](lv_event_t*) {
    ctx().hub->silence_alarms();
    refresh();
  }, LV_EVENT_CLICKED, nullptr);
  name(f.banner, "banner");
  name(f.ban_setup, "banner.setup");
  name(f.ban_silence, "banner.silence");
  name(f.ban_record, "banner.record");
  name(f.ban_more, "banner.more");
  name(f.ban_title, "banner.title");
  name(f.ban_detail, "banner.detail");
  lv_obj_add_flag(f.banner, LV_OBJ_FLAG_HIDDEN);
}

void refresh_banner() {
  Frame& f = F();
  Hub& h = *ctx().hub;
  const ActiveAlarm* a = bar_alarm();
  f.banner_on = a != nullptr;
  set_hidden(f.banner, !a);
  if (!a) {
    f.ban_key.clear();
    return;
  }
  const bool any = h.alarms().any_sounding();
  const int more = static_cast<int>(h.alarms().active().size()) - 1;
  std::string quiet;
  if (!any && a->c.level != AlarmLevel::Info && a->silenced_until > h.mono())
    quiet = "Quiet until\n" + timeutil::time12(h.now() + (a->silenced_until - h.mono()) / 1000);
  const std::string key = a->c.id + "|" + a->c.title + "|" + a->c.detail + "|" + std::to_string(more) + (any ? "s" : "-") +
                          quiet + std::to_string(static_cast<int>(f.cur));
  if (key == f.ban_key) return;
  f.ban_key = key;

  const Pal p = alarm_pal(a->c.level);
  const Kind k = a->c.level == AlarmLevel::High ? Kind::OnRed : a->c.level == AlarmLevel::Medium ? Kind::OnOrange : Kind::White;
  set_bg(f.banner, p.bg);
  for (lv_obj_t* o : {f.ban_icon, f.ban_title, f.ban_detail, f.ban_quiet_icon, f.ban_quiet_text}) set_color(o, p.fg);
  for (lv_obj_t* o : {f.ban_record, f.ban_more, f.ban_silence}) button_set_kind(o, k);
  set_text(f.ban_icon, alarm_icon(a->c.kind));
  set_text(f.ban_title, alarm_title(a->c));
  set_text(f.ban_detail, a->c.detail);
  set_text(f.ban_quiet_text, quiet);
  button_set_text(f.ban_more, std::to_string(more) + " more");

  const bool setup = is_setup(*a);
  // Home has its own Record button in the dose tile. With three buttons in the
  // bar there is no room left for the text.
  const bool record = a->c.offer_record && !(more > 0 && f.cur == Screen::Home);
  set_hidden(f.ban_setup, !setup);
  set_hidden(f.ban_silence, !any);
  set_hidden(f.ban_quiet, quiet.empty());
  set_hidden(f.ban_more, more <= 0);
  set_hidden(f.ban_record, !record);
  int x = kInnerW - 12;
  auto left = [&x](lv_obj_t* o, bool on, int w) {
    if (!on) return;
    lv_obj_set_x(o, x - w);
    x -= w + 12;
  };
  left(f.ban_setup, setup, 120);
  left(f.ban_silence, any, 104);
  left(f.ban_quiet, !quiet.empty(), 104);
  left(f.ban_more, more > 0, 92);
  left(f.ban_record, record, 100);

  const int w = x - 66 - 2;
  lv_obj_set_width(f.ban_detail, w);
  lv_point_t d;
  lv_text_get_size(&d, a->c.detail.c_str(), &nx_r18, 0, 0, w, LV_TEXT_FLAG_NONE);
  const int lines = d.y > nx_r18.line_height + 4 ? 2 : 1;
  // Keep the detail inside the bar whatever it says.
  lv_obj_set_height(f.ban_detail, lines * 21 + 4);
  lv_label_set_long_mode(f.ban_detail, LV_LABEL_LONG_MODE_DOTS);
  // A long title next to three buttons: two title lines, no detail.
  const bool tall = text_width(f.ban_title) > w;
  set_hidden(f.ban_detail, tall);
  lv_obj_set_width(f.ban_title, w);
  lv_obj_set_height(f.ban_title, tall ? 2 * nx_s22.line_height + 4 : nx_s22.line_height);
  lv_label_set_long_mode(f.ban_title, LV_LABEL_LONG_MODE_DOTS);
  place(f.ban_title, 66, tall ? 39 : lines == 2 ? 30 : 41);
  place(f.ban_detail, 66, lines == 2 ? 53 : 64);
}

// ---------------------------------------------------------------- message

void build_toast(lv_obj_t* p) {
  Frame& f = F();
  f.toast = tile(p, kMargin, 4, kInnerW, 52, 0x2B3038, kRadiusS);
  icon_at(f.toast, &nx_i28, 0xA8DDA4, 18, 12, icon::okc);
  f.toast_text = text(f.toast, &nx_r20, 0xFFFFFF, 58, 33);
  // A word, not a box, with the whole end of the bar to press.
  f.toast_undo = box(f.toast, kInnerW - 110, 0, 110, 52);
  lv_obj_add_flag(f.toast_undo, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_ext_click_area(f.toast_undo, 4);
  lv_obj_center(label(f.toast_undo, &nx_s20, 0x9FD4FF, "Undo"));
  lv_obj_add_event_cb(f.toast_undo, [](lv_event_t*) {
    ctx().hub->undo_injection();
    refresh();
  }, LV_EVENT_CLICKED, nullptr);
  name(f.toast_undo, "toast.undo");
  name(f.toast_text, "toast.text");
  lv_obj_add_flag(f.toast, LV_OBJ_FLAG_HIDDEN);
}

void refresh_toast() {
  Frame& f = F();
  const Toast* t = ctx().hub->toast();
  set_hidden(f.toast, t == nullptr);
  if (!t) return;
  set_text(f.toast_text, t->msg);
  set_hidden(f.toast_undo, !t->undo);
}

}  // namespace

Ctx& ctx() { return g_ctx; }

bool banner_on() { return F().banner_on; }

Pal alarm_pal(AlarmLevel l) {
  switch (l) {
    case AlarmLevel::High: return pal::kRed;
    case AlarmLevel::Medium: return pal::kOrange;
    case AlarmLevel::Low: return pal::kAmber;
    default: return pal::kNotice;
  }
}

const char* alarm_icon(AlarmKind k) {
  switch (k) {
    case AlarmKind::GlucoseLow: return icon::warn;
    case AlarmKind::TempWarm: return icon::heat;
    case AlarmKind::TempFreezing:
    case AlarmKind::TempCaution: return icon::cold;
    case AlarmKind::MissedDose:
    case AlarmKind::DoseDue: return icon::pen;
    case AlarmKind::GlucoseHigh: return icon::drop;
    case AlarmKind::BatteryLow: return icon::batlow;
    case AlarmKind::ClockNotSet: return icon::clock;
    case AlarmKind::TempSensor: return icon::temp;
    case AlarmKind::Storage: return icon::sd;
    default: return icon::info;
  }
}

std::string alarm_title(const AlarmCondition& c) {
  // The rules write "31.2 C" for the serial console. The screen has the sign.
  std::string t = c.title;
  const bool temp = c.kind == AlarmKind::TempWarm || c.kind == AlarmKind::TempFreezing || c.kind == AlarmKind::TempCaution;
  if (temp && t.size() > 2 && t.compare(t.size() - 2, 2, " C") == 0) t.replace(t.size() - 1, 1, "\xC2\xB0" "C");
  return t;
}

void SubPage::create(lv_obj_t* parent, const char* title, lv_event_cb_t back, const char* back_name) {
  root = box(parent, 0, 0, kPanelW, kH);
  head = box(root, 0, 60, kPanelW, 56);
  lv_obj_t* b = button(head, icon::back, kMargin, 0, 56, 56, Kind::White, &nx_i28);
  set_bg(b, col::kBg);
  lv_obj_add_event_cb(b, back, LV_EVENT_CLICKED, nullptr);
  name(b, back_name);
  text(head, &nx_s26, col::kText, 92, 37, title);
  body = box(root, 0, kBodyY, kPanelW, kH - kBodyY);
}

void SubPage::layout(bool ban) {
  const int dy = ban ? kTopBanner - kTop : 0;
  lv_obj_set_y(head, 60 + dy);
  lv_obj_set_y(body, kBodyY + dy);
  lv_obj_set_height(body, kH - kBodyY - dy);
  if (ban) {
    lv_obj_set_style_pad_bottom(body, 16, 0);
    scroll_y(body);
  } else {
    lv_obj_set_style_pad_bottom(body, 0, 0);
    lv_obj_scroll_to_y(body, 0, LV_ANIM_OFF);
    no_scroll(body);
  }
}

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
  F() = Frame{};
  Frame& f = F();
  g_ctx.hub = &hub;
  g_ctx.st = &st;
  reset_setup_prompt();
  f.scr = lv_screen_active();
  lv_obj_set_style_bg_color(f.scr, lv_color_hex(col::kBg), 0);
  lv_obj_set_style_bg_opa(f.scr, LV_OPA_COVER, 0);
  no_scroll(f.scr);
  build_nav(f.scr);
  // Round corners on the left only: the right ones are past the screen edge.
  tile(f.scr, kNavW, 0, kPanelW + 20, kH, col::kPanel, 20);
  f.panel = box(f.scr, kNavW, 0, kPanelW, kH);
  g_ctx.content = f.panel;
  build_status(f.panel);

  f.views[0].reset(make_home());
  f.views[1].reset(make_glucose());
  f.views[2].reset(make_insulin());
  f.views[3].reset(make_schedule());
  f.views[4].reset(make_settings());
  f.views[5].reset(make_selftest());
  for (auto& v : f.views) {
    v->build(f.panel);
    lv_obj_add_flag(v->root, LV_OBJ_FLAG_HIDDEN);
  }
  build_banner(f.panel);
  build_toast(f.panel);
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
  f.cur = s;
  refresh_nav();
  refresh_banner();  // first: it decides where the page starts
  f.views[i]->on_show();
  f.views[i]->refresh();
}

void show_settings(SettingsPage p) {
  show(Screen::Settings);
  settings_open(p);
}

Screen current() { return F().cur; }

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
