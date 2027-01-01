// Shared between the screen files. Not for use outside ui/.
#pragma once
#include "hub.h"
#include "selftest.h"
#include "ui.h"
#include "ui_common.h"

namespace ui {

struct Ctx {
  Hub* hub = nullptr;
  SelfTest* st = nullptr;
  lv_obj_t* content = nullptr;  // screens live here (the white panel)
};
Ctx& ctx();

// Each screen builds into its own container and refreshes itself.
struct ScreenView {
  lv_obj_t* root = nullptr;
  virtual ~ScreenView() = default;
  virtual void build(lv_obj_t* parent) = 0;
  virtual void refresh() = 0;
  virtual void on_show() {}
};

ScreenView* make_home();
ScreenView* make_glucose();
ScreenView* make_insulin();
ScreenView* make_schedule();
ScreenView* make_settings();
ScreenView* make_selftest();
void settings_open(SettingsPage p);  // used by show_settings() only

// A page with a back button and a title. Its content sits in `body`, whose top
// is 120 px down the screen. Under an alarm bar the body gets shorter and
// scrolls.
struct SubPage {
  static constexpr int kBodyY = 120;
  lv_obj_t* root = nullptr;
  lv_obj_t* head = nullptr;
  lv_obj_t* body = nullptr;
  void create(lv_obj_t* parent, const char* title, lv_event_cb_t back, const char* back_name);
  void layout(bool banner);
};

// Dialogs (ui_dialogs.cpp).
void open_record_dialog();
void open_alarm_list();
void open_passkey_pad();
void open_pair_list();
void open_message(const std::string& title, const std::string& text);
bool dialog_open();
void reset_setup_prompt();  // a new power-on may prompt again
void dialogs_refresh();

// Is an alarm bar on this page right now? Pages start at kTopBanner then.
bool banner_on();
// The colours and the icon of an alarm.
Pal alarm_pal(AlarmLevel l);
const char* alarm_icon(AlarmKind k);
std::string alarm_title(const AlarmCondition& c);

}  // namespace ui
