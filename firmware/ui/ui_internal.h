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
  lv_obj_t* content = nullptr;  // screens live here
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

// Dialogs (ui_dialogs.cpp).
void open_record_dialog();
void open_alarm_list();
void open_passkey_pad();
void open_pair_list();
void open_message(const std::string& title, const std::string& text);
bool dialog_open();
void reset_setup_prompt();  // a new power-on may prompt again
void dialogs_refresh();

// Height available to the screen right now (smaller when the banner shows).
int content_height();

}  // namespace ui
