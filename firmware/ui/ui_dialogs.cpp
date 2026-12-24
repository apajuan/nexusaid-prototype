// Dialogs: record injection (R4.3), alarm list, meter pairing (R4.4.3), messages.
#include <cstdlib>
#include <cstdio>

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
  lv_obj_t* rec_warn = nullptr;
  // alarm list
  std::string alarm_key;
  lv_obj_t* alarm_list = nullptr;
  // pair
  lv_obj_t* pair_state = nullptr;
  lv_obj_t* pair_list = nullptr;
  std::string pair_key;
  // passkey
  std::string pin;
  lv_obj_t* pin_lab = nullptr;
  uint32_t opened = 0;
};
State S;

void close_cb(lv_event_t*) { close_dialogs(); }

lv_obj_t* open_box(Dlg kind, int w, int h) {
  close_dialogs();
  S.kind = kind;
  S.opened = lv_tick_get();
  S.mask = lv_obj_create(lv_layer_top());
  lv_obj_set_size(S.mask, kW, kH);
  lv_obj_set_pos(S.mask, 0, 0);
  lv_obj_set_style_bg_color(S.mask, lv_color_hex(0x000000), 0);
  lv_obj_set_style_bg_opa(S.mask, LV_OPA_60, 0);
  lv_obj_set_style_border_width(S.mask, 0, 0);
  lv_obj_set_style_radius(S.mask, 0, 0);
  no_scroll(S.mask);
  S.box = lv_obj_create(S.mask);
  lv_obj_set_size(S.box, w, h);
  lv_obj_center(S.box);
  lv_obj_set_style_bg_color(S.box, lv_color_hex(0x1B2A23), 0);
  lv_obj_set_style_border_color(S.box, lv_color_hex(col::kLine), 0);
  lv_obj_set_style_border_width(S.box, 2, 0);
  lv_obj_set_style_radius(S.box, 18, 0);
  lv_obj_set_style_pad_all(S.box, 18, 0);
  no_scroll(S.box);
  ctx().hub->on_modal(true);
  return S.box;
}

lv_obj_t* dlg_button(lv_obj_t* box, const char* t, bool primary, int w, lv_align_t al, int x, lv_event_cb_t cb,
                     const char* id, void* ud = nullptr) {
  lv_obj_t* b = button(box, t, w, 64, primary, f_b30());
  lv_obj_align(b, al, x, 0);
  // A quick double tap on "Record injection" must not also press the dialog's
  // own Record button, which sits under the same finger. Taps in the first
  // 400 ms after a dialog opens are ignored.
  lv_obj_add_event_cb(b, [](lv_event_t* e) {
    if (lv_tick_elaps(S.opened) < 400) lv_event_stop_processing(e);
  }, LV_EVENT_CLICKED, nullptr);
  lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, ud);
  name(b, id);
  return b;
}

std::string full_time(WallTime t) { return timeutil::time12(t) + ", " + timeutil::date_short(t); }

}  // namespace

bool dialog_open() { return S.kind != Dlg::None; }

void close_dialogs() {
  if (S.mask) lv_obj_delete(S.mask);
  S = State{};
  if (ctx().hub) ctx().hub->on_modal(false);
}

void open_message(const std::string& title, const std::string& text) {
  lv_obj_t* b = open_box(Dlg::Message, 560, 260);
  label(b, f_b30(), col::kText, title.c_str());
  lv_obj_t* t = label(b, f_24(), col::kText, text.c_str());
  lv_obj_set_pos(t, 0, 50);
  lv_obj_set_width(t, 520);
  lv_label_set_long_mode(t, LV_LABEL_LONG_MODE_WRAP);
  dlg_button(b, "OK", true, 160, LV_ALIGN_BOTTOM_RIGHT, 0, close_cb, "dlg.ok");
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
  lv_obj_t* b = open_box(Dlg::Message, 600, 300);
  lv_obj_t* ic = label(b, f_32(), col::kInfo, LV_SYMBOL_SETTINGS);
  lv_obj_set_pos(ic, 0, 0);
  lv_obj_t* h = label(b, f_b30(), col::kText, "Set the time first");
  lv_obj_set_pos(h, 48, 2);
  lv_obj_t* t = label(b, f_24(), col::kText,
                      "The hub lost the time. Dose reminders stay off until you set it.");
  lv_obj_set_pos(t, 0, 56);
  lv_obj_set_width(t, 560);
  lv_label_set_long_mode(t, LV_LABEL_LONG_MODE_WRAP);
  dlg_button(b, "Later", false, 160, LV_ALIGN_BOTTOM_LEFT, 0, close_cb, "dlg.setup.later");
  dlg_button(b, "Set time", true, 200, LV_ALIGN_BOTTOM_RIGHT, 0, [](lv_event_t*) {
    close_dialogs();
    show(Screen::Settings);
  }, "dlg.setup.go");
}

void open_record_dialog() {
  Hub& h = *ctx().hub;
  std::string why;
  if (!h.can_record_injection(why)) {
    open_message("Cannot record yet", why);
    return;
  }
  lv_obj_t* b = open_box(Dlg::Record, 600, 300);
  label(b, f_b30(), col::kText, "Record an injection?");
  S.rec_time = label(b, f_24(), col::kText, "");
  lv_obj_set_pos(S.rec_time, 0, 52);
  S.rec_warn = label(b, f_20(), col::kWarn, "");
  lv_obj_set_pos(S.rec_warn, 0, 92);
  lv_obj_set_width(S.rec_warn, 560);
  lv_label_set_long_mode(S.rec_warn, LV_LABEL_LONG_MODE_WRAP);
  dlg_button(b, "Cancel", false, 200, LV_ALIGN_BOTTOM_LEFT, 0, close_cb, "dlg.record.cancel");
  dlg_button(b, "Record", true, 220, LV_ALIGN_BOTTOM_RIGHT, 0, [](lv_event_t*) {
    std::string msg;
    bool ok = ctx().hub->record_injection(msg);
    close_dialogs();
    if (!ok) open_message("Not saved", msg);
    refresh();
  }, "dlg.record.ok");
  dialogs_refresh();
}

void open_alarm_list() {
  lv_obj_t* b = open_box(Dlg::Alarms, 640, 400);
  label(b, f_b30(), col::kText, "Active alerts");
  S.alarm_list = lv_obj_create(b);
  lv_obj_set_pos(S.alarm_list, 0, 46);
  lv_obj_set_size(S.alarm_list, 600, 230);
  lv_obj_set_style_bg_opa(S.alarm_list, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(S.alarm_list, 0, 0);
  lv_obj_set_style_pad_all(S.alarm_list, 0, 0);
  lv_obj_set_style_pad_row(S.alarm_list, 8, 0);
  lv_obj_set_flex_flow(S.alarm_list, LV_FLEX_FLOW_COLUMN);
  dlg_button(b, "Close", false, 180, LV_ALIGN_BOTTOM_LEFT, 0, close_cb, "dlg.alarms.close");
  dlg_button(b, "Silence all", true, 240, LV_ALIGN_BOTTOM_RIGHT, 0, [](lv_event_t*) {
    ctx().hub->silence_alarms();
    close_dialogs();
    refresh();
  }, "dlg.alarms.silence");
  dialogs_refresh();
}

void open_pair_list() {
  lv_obj_t* b = open_box(Dlg::Pair, 640, 400);
  label(b, f_b30(), col::kText, "Pair the glucose meter");
  S.pair_state = label(b, f_20(), col::kMuted, "");
  lv_obj_set_pos(S.pair_state, 0, 46);
  lv_obj_set_width(S.pair_state, 600);
  lv_label_set_long_mode(S.pair_state, LV_LABEL_LONG_MODE_WRAP);
  S.pair_list = lv_obj_create(b);
  lv_obj_set_pos(S.pair_list, 0, 110);
  lv_obj_set_size(S.pair_list, 600, 170);
  lv_obj_set_style_bg_opa(S.pair_list, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(S.pair_list, 0, 0);
  lv_obj_set_style_pad_all(S.pair_list, 0, 0);
  lv_obj_set_style_pad_row(S.pair_list, 8, 0);
  lv_obj_set_flex_flow(S.pair_list, LV_FLEX_FLOW_COLUMN);
  dlg_button(b, "Cancel", false, 200, LV_ALIGN_BOTTOM_LEFT, 0, [](lv_event_t*) {
    ctx().hub->pair_cancel();
    close_dialogs();
  }, "dlg.pair.cancel");
  dialogs_refresh();
}

void open_passkey_pad() {
  lv_obj_t* b = open_box(Dlg::Passkey, 620, 440);
  label(b, f_b30(), col::kText, "Type the meter's 6-digit PIN");
  // The Accu-Chek Instant has no screen for the PIN: it is on the back label.
  lv_obj_t* hint = label(b, f_20(), col::kMuted, "Accu-Chek: the PIN is printed on the label on the back of the meter.");
  lv_obj_set_pos(hint, 424, 110);
  lv_obj_set_width(hint, 160);
  lv_label_set_long_mode(hint, LV_LABEL_LONG_MODE_WRAP);
  S.pin_lab = label(b, f_48(), col::kText, "");
  lv_obj_align(S.pin_lab, LV_ALIGN_TOP_MID, 0, 44);
  const char* keys[12] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", LV_SYMBOL_BACKSPACE, "0", "OK"};
  for (int i = 0; i < 12; ++i) {
    lv_obj_t* k = button(b, keys[i], 120, 62, i == 11, f_b30());
    lv_obj_set_pos(k, 20 + (i % 3) * 132, 110 + (i / 3) * 70);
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
  lv_obj_t* cancel = button(b, "Cancel", 160, 62, false, f_b22());
  lv_obj_set_pos(cancel, 424, 320);
  lv_obj_add_event_cb(cancel, [](lv_event_t*) {
    ctx().hub->pair_cancel();
    close_dialogs();
  }, LV_EVENT_CLICKED, nullptr);
  name(cancel, "pin.cancel");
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
      set_text(S.rec_time, "Saved as " + full_time(h.now()) + ".");
      set_text(S.rec_warn, h.injection_warning());
      break;
    }
    case Dlg::Alarms: {
      std::string key;
      for (const auto& a : h.alarms().active()) key += a.c.id + a.c.title + "|";
      if (key == S.alarm_key) break;
      S.alarm_key = key;
      lv_obj_clean(S.alarm_list);
      for (const auto& a : h.alarms().active()) {
        lv_obj_t* row = lv_obj_create(S.alarm_list);
        lv_obj_set_size(row, 590, 72);
        lv_obj_set_style_bg_color(row, lv_color_hex(col::kCard2), 0);
        lv_obj_set_style_border_side(row, LV_BORDER_SIDE_LEFT, 0);
        lv_obj_set_style_border_width(row, 8, 0);
        uint32_t c = a.c.level == AlarmLevel::High     ? col::kBad
                     : a.c.level == AlarmLevel::Medium ? col::kWarn
                     : a.c.level == AlarmLevel::Low    ? col::kInfo
                                                       : col::kMuted;
        lv_obj_set_style_border_color(row, lv_color_hex(c), 0);
        lv_obj_set_style_radius(row, 8, 0);
        lv_obj_set_style_pad_all(row, 8, 0);
        no_scroll(row);
        label(row, f_b22(), col::kText, a.c.title.c_str());
        lv_obj_t* d = label(row, f_16(), col::kMuted, a.c.detail.c_str());
        lv_obj_set_pos(d, 0, 30);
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
        st = "Looking for meters. Put the meter in pairing mode: turn it off, then hold the bottom button until "
             "the Bluetooth symbol flashes. Tap your meter below.";
      if (!h.meter_detail().empty()) st += " (" + h.meter_detail() + ")";
      if (h.meter_bonded() && ms == MeterState::Waiting) st = "Paired. Readings come in after each test.";
      set_text(S.pair_state, st);
      std::string key;
      for (const auto& f : h.found_meters()) key += f.addr + "|";
      if (key == S.pair_key) break;
      S.pair_key = key;
      lv_obj_clean(S.pair_list);
      int i = 0;
      for (const auto& f : h.found_meters()) {
        char t[96];
        snprintf(t, sizeof t, "%s  (%s, %d dBm)", f.name.empty() ? "Glucose meter" : f.name.c_str(), f.addr.c_str(),
                 f.rssi);
        lv_obj_t* btn = button(S.pair_list, t, 590, 60, false, f_20());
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
    case Dlg::Passkey: {
      std::string shown;
      for (size_t i = 0; i < 6; ++i) {
        shown += i < S.pin.size() ? S.pin[i] : '_';
        if (i < 5) shown += ' ';
      }
      set_text(S.pin_lab, shown);
      break;
    }
    default: break;
  }
}

}  // namespace ui
