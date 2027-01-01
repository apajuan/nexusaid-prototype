// Dialogs: record injection (R4.3), alarm list, meter pairing (R4.4.3), messages.
#include <algorithm>
#include <cstdlib>

#include "ui_internal.h"

namespace ui {

namespace {

enum class Dlg { None, Record, Alarms, Pair, Passkey, Message };

struct State {
  Dlg kind = Dlg::None;
  lv_obj_t* mask = nullptr;
  lv_obj_t* box = nullptr;
  // record
  lv_obj_t* rec_time = nullptr;
  lv_obj_t* rec_slot = nullptr;
  lv_obj_t* rec_warn = nullptr;  // amber box, its text is child 0
  // alarm list
  std::string alarm_key;
  lv_obj_t* alarm_list = nullptr;
  // pair
  lv_obj_t* pair_state = nullptr;
  lv_obj_t* pair_btn = nullptr;
  lv_obj_t* pair_list = nullptr;
  std::string pair_key;
  // passkey
  std::string pin;
  lv_obj_t* pin_lab[6] = {};
  uint32_t opened = 0;
};
State S;

void close_cb(lv_event_t*) { close_dialogs(); }

constexpr int kPad = 28;  // inside a pop-up
constexpr int kBtnH = 68;

lv_obj_t* open_box(Dlg kind, int w, int h, const char* title) {
  close_dialogs();
  S.kind = kind;
  S.opened = lv_tick_get();
  // The mask also catches touches, so nothing behind the pop-up can be pressed.
  S.mask = tile(lv_layer_top(), 0, 0, kW, kH, 0x181820, 0);
  lv_obj_set_style_bg_opa(S.mask, 140, 0);  // 55 %
  lv_obj_add_flag(S.mask, LV_OBJ_FLAG_CLICKABLE);
  S.box = tile(S.mask, (kW - w) / 2, (kH - h) / 2, w, h, 0xFFFFFF, 24);
  text(S.box, &nx_s28, col::kText, kPad, 54, title);
  ctx().hub->on_modal(true);
  return S.box;
}

void resize_box(int h) {
  lv_obj_set_y(S.box, (kH - h) / 2);
  lv_obj_set_height(S.box, h);
}

// Buttons sit on the bottom edge of the pop-up.
lv_obj_t* dlg_button(lv_obj_t* b, const char* t, Kind k, int x, int w, lv_event_cb_t cb, const char* id) {
  lv_obj_t* o = button(b, t, x, -kPad, w, kBtnH, k);
  lv_obj_set_style_align(o, LV_ALIGN_BOTTOM_LEFT, 0);
  // A quick double tap on "Record injection" must not also press the dialog's
  // own Record button, which sits under the same finger. Taps in the first
  // 400 ms after a dialog opens are ignored.
  lv_obj_add_event_cb(o, [](lv_event_t* e) {
    if (lv_tick_elaps(S.opened) < 400) lv_event_stop_processing(e);
  }, LV_EVENT_CLICKED, nullptr);
  lv_obj_add_event_cb(o, cb, LV_EVENT_CLICKED, nullptr);
  name(o, id);
  return o;
}

// Two meters nearby look the same by name. The stronger one is the closer one.
const char* signal_text(int rssi) { return rssi >= -65 ? "Strong signal" : rssi >= -80 ? "Fair signal" : "Weak signal"; }

std::string full_time(WallTime t) { return timeutil::time12(t) + ", " + timeutil::date_short(t); }

}  // namespace

bool dialog_open() { return S.kind != Dlg::None; }

void close_dialogs() {
  if (S.mask) lv_obj_delete(S.mask);
  S = State{};
  if (ctx().hub) ctx().hub->on_modal(false);
}

void open_message(const std::string& title, const std::string& text) {
  lv_obj_t* b = open_box(Dlg::Message, 560, 250, title.c_str());
  lv_obj_t* t = para(b, &nx_r20, col::kText, kPad, 92, 504, text.c_str(), 28);
  lv_obj_update_layout(t);
  resize_box(std::max(250, 72 + static_cast<int>(lv_obj_get_height(t)) + 20 + kBtnH + kPad));
  name(t, "dlg.text");
  dlg_button(b, "OK", Kind::Primary, 352, 180, close_cb, "dlg.ok");
}

bool g_prompt_shown = false;
void reset_setup_prompt() { g_prompt_shown = false; }

void maybe_setup_prompt() {
  // Once per power-on, only if the clock is not set, and never over an
  // urgent alarm (its banner must stay in view).
  bool& shown = g_prompt_shown;
  Hub& hub = *ctx().hub;
  if (shown || hub.clock_valid() || dialog_open()) return;
  const ActiveAlarm* top = hub.alarms().top();
  if (top && (top->c.level == AlarmLevel::High || top->c.level == AlarmLevel::Medium)) return;
  shown = true;
  lv_obj_t* b = open_box(Dlg::Message, 560, 270, "Set the time first");
  para(b, &nx_r20, col::kText, kPad, 92, 504, "The hub lost the time. Dose reminders stay off until you set it.", 28);
  dlg_button(b, "Later", Kind::Second, 28, 246, close_cb, "dlg.setup.later");
  dlg_button(b, "Set time", Kind::Primary, 286, 246, [](lv_event_t*) {
    close_dialogs();
    show_settings(SettingsPage::Date);
  }, "dlg.setup.go");
}

void open_record_dialog() {
  Hub& h = *ctx().hub;
  std::string why;
  if (!h.can_record_injection(why)) {
    open_message("Cannot record yet", why);
    return;
  }
  lv_obj_t* b = open_box(Dlg::Record, 560, 270, "Record an injection?");
  lv_obj_t* a = text(b, &nx_r20, col::kText, kPad, 92, "It is saved as ");
  S.rec_time = text(b, &nx_s20, col::kText, kPad + text_width(a), 92);
  S.rec_slot = text(b, &nx_r20, col::kText, 0, 92);
  S.rec_warn = tile(b, kPad, 114, 504, 74, pal::kAmber.bg, kRadiusIn);
  para(S.rec_warn, &nx_r18, pal::kAmber.fg, 18, 30, 470, "", 25);
  name(S.rec_time, "dlg.record.time");
  name(S.rec_slot, "dlg.record.slot");
  dlg_button(b, "Cancel", Kind::Second, 28, 246, close_cb, "dlg.record.cancel");
  dlg_button(b, "Record", Kind::Primary, 286, 246, [](lv_event_t*) {
    std::string msg;
    bool ok = ctx().hub->record_injection(msg);
    close_dialogs();
    if (!ok) open_message("Not saved", msg);
    refresh();
  }, "dlg.record.ok");
  dialogs_refresh();
}

void open_alarm_list() {
  lv_obj_t* b = open_box(Dlg::Alarms, 620, 432, "Active alerts");
  S.alarm_list = box(b, kPad, 76, 564, 246);
  scroll_y(S.alarm_list);
  dlg_button(b, "Close", Kind::Second, 28, 276, close_cb, "dlg.alarms.close");
  dlg_button(b, "Silence all", Kind::Primary, 316, 276, [](lv_event_t*) {
    ctx().hub->silence_alarms();
    close_dialogs();
    refresh();
  }, "dlg.alarms.silence");
  dialogs_refresh();
}

void open_pair_list() {
  lv_obj_t* b = open_box(Dlg::Pair, 620, 424, "Pair the glucose meter");
  S.pair_state = para(b, &nx_r18, col::kMuted, kPad, 90, 564, "", 25);
  S.pair_list = box(b, kPad, 136, 564, 180);
  scroll_y(S.pair_list);
  name(S.pair_state, "pair.state");
  S.pair_btn = dlg_button(b, "Cancel", Kind::Second, 412, 180, [](lv_event_t*) {
    ctx().hub->pair_cancel();
    close_dialogs();
  }, "dlg.pair.cancel");
  dialogs_refresh();
}

void open_passkey_pad() {
  lv_obj_t* b = open_box(Dlg::Passkey, 680, 384, "Type the 6-digit PIN");
  // The Accu-Chek Instant has no screen for the PIN: it is on the back label.
  para(b, &nx_r18, col::kMuted, kPad, 90, 268, "It is printed on the label on the back of the meter.", 25);
  for (int i = 0; i < 6; ++i)
    S.pin_lab[i] = text(tile(b, kPad + i * 46, 142, 38, 54, pal::kGrey.bg, kRadiusS), &nx_s28, col::kText, 0, 37, "",
                        At::Center);
  const char* keys[12] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", icon::bksp, "0", "OK"};
  for (int i = 0; i < 12; ++i) {
    const bool ok = i == 11;
    lv_obj_t* k = button(b, keys[i], 324 + (i % 3) * 113, 28 + (i / 3) * 87, 101, 68, ok ? Kind::Primary : Kind::White,
                         i == 9 ? &nx_i28 : &nx_s28);
    lv_obj_set_style_radius(k, kRadiusIn, 0);
    if (!ok) set_bg(k, pal::kGrey.bg);
    lv_obj_add_event_cb(k, [](lv_event_t* e) {
      int i = static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
      if (i == 9) {
        if (!S.pin.empty()) S.pin.pop_back();
      } else if (i == 11) {
        if (S.pin.size() == 6) {
          ctx().hub->enter_passkey(static_cast<uint32_t>(atol(S.pin.c_str())));
          close_dialogs();
          open_pair_list();
          return;
        }
      } else if (S.pin.size() < 6) {
        S.pin += (i == 10) ? '0' : static_cast<char>('1' + i);
      }
      dialogs_refresh();
    }, LV_EVENT_CLICKED, reinterpret_cast<void*>(static_cast<intptr_t>(i)));
    name(k, std::string("pin.") + (i == 9 ? "back" : i == 11 ? "ok" : i == 10 ? "0" : std::string(1, '1' + i)));
  }
  dlg_button(b, "Cancel", Kind::Second, kPad, 268, [](lv_event_t*) {
    ctx().hub->pair_cancel();
    close_dialogs();
  }, "pin.cancel");
  dialogs_refresh();
}

void dialogs_refresh() {
  Hub& h = *ctx().hub;
  // The meter asks for a PIN during pairing: switch to the number pad.
  if (h.meter_state() == MeterState::NeedPasskey && S.kind != Dlg::Passkey) {
    open_passkey_pad();
    return;
  }
  // Pairing ended while the pad was open (the meter gave up or was switched
  // off): go back to the list, which says what happened.
  if (S.kind == Dlg::Passkey && h.meter_state() != MeterState::NeedPasskey) {
    open_pair_list();
    return;
  }
  switch (S.kind) {
    case Dlg::Record: {
      const std::string warn = h.injection_warning();
      set_text(S.rec_time, full_time(h.now()));
      DoseOccurrence o;
      const bool slot = warn.empty() && dose_for_injection(h.settings().schedule, h.now(), o);
      std::string dose = slot ? slot_name(o.slot) : "";
      if (slot) dose[0] = static_cast<char>(dose[0] + ('a' - 'A'));
      set_text(S.rec_slot, slot ? ", for the " + dose + " dose." : ".");
      lv_obj_set_x(S.rec_slot, lv_obj_get_style_x(S.rec_time, LV_PART_MAIN) + text_width(S.rec_time));
      set_text(lv_obj_get_child(S.rec_warn, 0), warn);
      set_hidden(S.rec_warn, warn.empty());
      resize_box(warn.empty() ? 270 : 330);
      break;
    }
    case Dlg::Alarms: {
      std::string key;
      for (const auto& a : h.alarms().active()) key += a.c.id + a.c.title + "|";
      if (key == S.alarm_key) break;
      S.alarm_key = key;
      lv_obj_clean(S.alarm_list);
      int y = 0;
      for (const auto& a : h.alarms().active()) {
        const Pal p = alarm_pal(a.c.level);
        lv_obj_t* row = tile(S.alarm_list, 0, y, 564, 74, pal::kGrey.bg, kRadiusIn);
        y += 82;
        lv_obj_t* c = tile(row, 16, 14, 46, 46, p.bg, LV_RADIUS_CIRCLE);
        icon_at(c, &nx_i28, p.fg, 9, 9, a.c.kind == AlarmKind::GlucoseLow ? icon::drop : alarm_icon(a.c.kind));
        text(row, &nx_s20, col::kText, 76, 32, alarm_title(a.c).c_str());
        lv_obj_t* d = text(row, &nx_r18, col::kMuted, 76, 55, a.c.detail.c_str());
        lv_obj_set_size(d, 476, nx_r18.line_height);
        lv_label_set_long_mode(d, LV_LABEL_LONG_MODE_DOTS);
      }
      if (h.alarms().active().empty()) close_dialogs();
      break;
    }
    case Dlg::Pair: {
      MeterState ms = h.meter_state();
      std::string st = meter_state_text(ms);
      if (ms == MeterState::Scanning)
        // Accu-Chek Instant pairing mode (Roche quick reference guide with mySugr):
        // meter off, hold the bottom button until the Bluetooth symbol shows.
        st = "Turn the meter off, then hold its bottom button until the Bluetooth symbol flashes. Tap your meter below.";
      if (!h.meter_detail().empty()) st += " (" + h.meter_detail() + ")";
      const bool done = h.meter_bonded() && ms == MeterState::Waiting;
      if (done) st = "Paired. Readings come in after each test.";
      button_set_text(S.pair_btn, done ? "Done" : "Cancel");
      set_text(S.pair_state, st);
      std::string key = ms == MeterState::Scanning ? "scan|" : "|";
      for (const auto& f : h.found_meters()) key += f.addr + f.name + signal_text(f.rssi) + "|";
      if (key == S.pair_key) break;
      S.pair_key = key;
      lv_obj_clean(S.pair_list);
      int i = 0;
      if (h.found_meters().empty() && ms == MeterState::Scanning)
        text(S.pair_list, &nx_s20, col::kText, 4, 40, "Looking for meters...");
      for (const auto& f : h.found_meters()) {
        lv_obj_t* btn = tile(S.pair_list, 0, i * 76, 564, 68, pal::kGrey.bg, kRadiusIn);
        lv_obj_add_flag(btn, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_bg_color(btn, lv_color_hex(0xDDE3EE), LV_STATE_PRESSED);
        icon_at(btn, &nx_i28, col::kSelText, 18, 20, icon::bt);
        text(btn, &nx_s20, col::kText, 60, 40, f.name.empty() ? "Glucose meter" : f.name.c_str());
        text(btn, &nx_r18, col::kMuted, 18, 40, signal_text(f.rssi), At::Right);
        lv_obj_set_user_data(btn, new std::string(f.addr));
        lv_obj_add_event_cb(btn, [](lv_event_t* e) {
          auto* a = static_cast<std::string*>(lv_obj_get_user_data(static_cast<lv_obj_t*>(lv_event_get_current_target(e))));
          ctx().hub->pair_connect(*a);
        }, LV_EVENT_CLICKED, nullptr);
        lv_obj_add_event_cb(btn, [](lv_event_t* e) {
          delete static_cast<std::string*>(lv_obj_get_user_data(static_cast<lv_obj_t*>(lv_event_get_target(e))));
        }, LV_EVENT_DELETE, nullptr);
        name(btn, "pair.device" + std::to_string(i++));
      }
      break;
    }
    case Dlg::Passkey:
      for (size_t i = 0; i < 6; ++i) set_text(S.pin_lab[i], i < S.pin.size() ? std::string(1, S.pin[i]) : "");
      break;
    default: break;
  }
}

}  // namespace ui
