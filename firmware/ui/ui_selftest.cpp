// Self-test screen (R6.1, R6.2). Steps 1 to 5 run by themselves; steps 6 to
// 10 need a person to tap, look or listen.
#include <cmath>
#include <cstdio>

#include "ui_internal.h"

namespace ui {

namespace {

bool (*g_raw_touch)(int*, int*) = nullptr;

struct SelfTestScreen : ScreenView {
  SubPage page;
  lv_obj_t* rows[SelfTest::kCount];
  lv_obj_t* res[SelfTest::kCount];
  lv_obj_t* p_title;
  lv_obj_t* p_text;
  lv_obj_t* p_note;
  lv_obj_t* p_btn[4];
  int banner_ = -1;
  int step = -1;          // the interactive step on show, -1 = overview
  int sub = 0;            // sub-step (alarm level, backlight level, touch target)
  MonoMs sub_start = 0;
  std::string touch_log;
  int touch_bad = 0;
  bool heard[3] = {false, false, false};
  // full-screen overlays for touch and display tests
  lv_obj_t* overlay = nullptr;

  static SelfTestScreen* me;

  void build(lv_obj_t* parent) override {
    me = this;
    page.create(parent, "Self-test", [](lv_event_t*) { show_settings(SettingsPage::About); }, "selftest.back");
    root = page.root;
    lv_obj_t* list = tile(page.body, 24, 8, 320, 336, pal::kGrey.bg);
    for (int i = 0; i < SelfTest::kCount; ++i) {
      rows[i] = tile(list, 8, 8 + i * 32, 304, 32, pal::kGrey.bg, kRadiusS);
      // "3. DS3231 clock": the number gets its own column.
      const std::string full = ctx().st->steps()[i].name;
      const size_t dot = full.find(". ");
      text(rows[i], &nx_r18, col::kMuted, 10, 22, full.substr(0, dot).c_str());
      text(rows[i], &nx_r18, col::kText, 40, 22, full.substr(dot + 2).c_str());
      res[i] = text(rows[i], &nx_s18, col::kMuted, 10, 22, "", At::Right);
    }
    lv_obj_t* panel = tile(page.body, 356, 8, 320, 336, 0xFFFFFF);
    lv_obj_set_style_border_width(panel, 2, 0);
    lv_obj_set_style_border_color(panel, lv_color_hex(0xDDE3EE), 0);
    // Children count from inside the 2 px border.
    p_title = text(panel, &nx_s26, col::kText, 18, 41);
    p_text = para(panel, &nx_r18, col::kText, 18, 75, 282, "", 25);
    p_note = para(panel, &nx_s18, col::kBad, 18, 153, 282, "", 23);
    lv_obj_set_height(p_note, 46);
    lv_label_set_long_mode(p_note, LV_LABEL_LONG_MODE_DOTS);
    for (int i = 0; i < 4; ++i) {
      p_btn[i] = button(panel, "", 18 + (i % 2) * 145, 184 + (i / 2) * 70, 135, 60,
                        i == 1 ? Kind::Primary : Kind::Second, &nx_s18);
      lv_obj_add_event_cb(p_btn[i], btn_cb, LV_EVENT_CLICKED, reinterpret_cast<void*>(static_cast<intptr_t>(i)));
      name(p_btn[i], "selftest.b" + std::to_string(i));
    }
  }

  void on_show() override { step = -1; }

  void set_buttons(const char* a, const char* b, const char* c, const char* d) {
    const char* t[4] = {a, b, c, d};
    for (int i = 0; i < 4; ++i) {
      set_hidden(p_btn[i], t[i] == nullptr);
      if (t[i]) button_set_text(p_btn[i], t[i]);
      // Two buttons: use the lower row, the text above may be long.
      lv_obj_set_y(p_btn[i], i >= 2 || !c ? 254 : 184);
    }
  }

  void finish(int i, StepResult r, const std::string& d) {
    ctx().st->set(i, r, d);
    ctx().hub->log_selftest(ctx().st->steps()[i].id, step_result_text(r), d);
    close_overlay();
    step = -1;
    ctx().hub->selftest_backlight(-1);
  }

  void close_overlay() {
    if (overlay) lv_obj_delete(overlay);
    overlay = nullptr;
  }

  // --- step 6: touch targets (four corners and the centre) ---
  static constexpr int kTargets = 5;
  int tx(int k) const { return k == 0 || k == 2 ? 30 : k == 4 ? kW / 2 : kW - 30; }
  int ty(int k) const { return k < 2 ? 30 : k == 4 ? kH / 2 : kH - 30; }

  void show_touch_target() {
    close_overlay();
    overlay = tile(lv_layer_top(), 0, 0, kW, kH, col::kPanel, 0);
    lv_obj_add_flag(overlay, LV_OBJ_FLAG_CLICKABLE);
    const int ty0 = sub == 4 ? 330 : 240;  // clear of the cross in the middle
    text(overlay, &nx_s26, col::kText, 0, ty0 - 10, "Tap the centre of the cross", At::Center);
    text(overlay, &nx_r20, col::kMuted, 0, ty0 + 24, (std::to_string(sub + 1) + " of " + std::to_string(kTargets)).c_str(),
         At::Center);
    tile(overlay, tx(sub) - 26, ty(sub) - 26, 52, 52, col::kSelBg, LV_RADIUS_CIRCLE);
    for (int k = 0; k < 2; ++k) {
      lv_obj_t* bar = tile(overlay, tx(sub) - (k ? 2 : 30), ty(sub) - (k ? 30 : 2), k ? 4 : 60, k ? 60 : 4,
                           col::kPrimary, 0);
      if (k) name(bar, "selftest.cross");
    }
    lv_obj_add_event_cb(overlay, [](lv_event_t* e) {
      lv_point_t p;
      lv_indev_get_point(lv_indev_active(), &p);
      int rx = -1, ry = -1;
      if (g_raw_touch) g_raw_touch(&rx, &ry);
      SelfTestScreen* s = me;
      int dx = p.x - s->tx(s->sub), dy = p.y - s->ty(s->sub);
      int err = static_cast<int>(std::sqrt(static_cast<double>(dx * dx + dy * dy)));
      char b[96];
      snprintf(b, sizeof b, "T%d want %d,%d got %d,%d raw %d,%d err %dpx; ", s->sub + 1, s->tx(s->sub), s->ty(s->sub),
               static_cast<int>(p.x), static_cast<int>(p.y), rx, ry, err);
      s->touch_log += b;
      if (err > 25) ++s->touch_bad;
      if (++s->sub >= kTargets)
        s->finish(SelfTest::TOUCH, s->touch_bad ? StepResult::Fail : StepResult::Pass, s->touch_log);
      else
        s->show_touch_target();
      (void)e;
    }, LV_EVENT_CLICKED, nullptr);
    name(overlay, "selftest.overlay");
  }

  // --- step 7: colour bars and a 1-pixel grid ---
  void show_display_test() {
    close_overlay();
    overlay = tile(lv_layer_top(), 0, 0, kW, kH, 0x000000, 0);
    lv_obj_add_flag(overlay, LV_OBJ_FLAG_CLICKABLE);
    const uint32_t bars[8] = {0xFFFFFF, 0xFFFF00, 0x00FFFF, 0x00FF00, 0xFF00FF, 0xFF0000, 0x0000FF, 0x000000};
    const char* names[8] = {"white", "yellow", "cyan", "green", "magenta", "red", "blue", "black"};
    for (int i = 0; i < 8; ++i) {
      lv_obj_t* b = tile(overlay, i * 100, 0, 100, 240, bars[i], 0);
      text(b, &nx_r16, i < 4 ? 0x000000 : 0xFFFFFF, 0, 230, names[i], At::Center);
    }
    // Grey ramp shows banding from a wrong colour depth.
    for (int i = 0; i < 32; ++i) {
      uint32_t g = static_cast<uint32_t>(i * 255 / 31);
      tile(overlay, i * 25, 240, 25, 60, (g << 16) | (g << 8) | g, 0);
    }
    // 1-pixel grid every 10 px, and a 1-pixel frame on the panel edge.
    static lv_point_precise_t pts[200][2];
    int n = 0;
    for (int x = 0; x < kW && n < 200; x += 10, ++n) {
      pts[n][0] = {static_cast<lv_value_precise_t>(x), 300};
      pts[n][1] = {static_cast<lv_value_precise_t>(x), 400};
    }
    for (int y = 300; y <= 400 && n < 200; y += 10, ++n) {
      pts[n][0] = {0, static_cast<lv_value_precise_t>(y)};
      pts[n][1] = {static_cast<lv_value_precise_t>(kW - 1), static_cast<lv_value_precise_t>(y)};
    }
    for (int i = 0; i < n; ++i) {
      lv_obj_t* l = lv_line_create(overlay);
      lv_line_set_points(l, pts[i], 2);
      lv_obj_set_style_line_width(l, 1, 0);
      lv_obj_set_style_line_color(l, lv_color_hex(0xFFFFFF), 0);
    }
    lv_obj_t* frame = box(overlay, 0, 0, kW, kH);
    lv_obj_set_style_border_color(frame, lv_color_hex(0xFF0000), 0);
    lv_obj_set_style_border_width(frame, 1, 0);
    lv_obj_t* ok = button(overlay, "Looks right", 590, 410, 190, 60, Kind::Primary);
    lv_obj_add_event_cb(ok, [](lv_event_t*) {
      me->finish(SelfTest::DISPLAY, StepResult::Pass, "Colours in order, grid sharp, red frame on all 4 edges");
    }, LV_EVENT_CLICKED, nullptr);
    lv_obj_t* bad = button(overlay, "Looks wrong", 388, 410, 190, 60);
    lv_obj_add_event_cb(bad, [](lv_event_t*) {
      me->finish(SelfTest::DISPLAY, StepResult::Fail, "Colours, grid or edge looked wrong: check panel timing and RGB order");
    }, LV_EVENT_CLICKED, nullptr);
    para(overlay, &nx_r16, 0xFFFFFF, 14, 424, 366,
         "Bars: white, yellow, cyan, green, magenta, red, blue, black. Smooth grey ramp. Even grid. Red line on every "
         "edge.", 21);
    name(ok, "selftest.display.ok");
    name(bad, "selftest.display.bad");
  }

  void start(int i) {
    step = i;
    sub = 0;
    sub_start = ctx().hub->mono();
    touch_log.clear();
    touch_bad = 0;
    heard[0] = heard[1] = heard[2] = false;
    if (i == SelfTest::TOUCH) show_touch_target();
    if (i == SelfTest::DISPLAY) show_display_test();
    if (i == SelfTest::ALARM) ctx().hub->play_test_sound(AlarmLevel::High);
    if (i == SelfTest::BLUETOOTH) ctx().hub->selftest_ble_scan();
  }

  static void btn_cb(lv_event_t* e) {
    int b = static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
    me->press(b);
  }

  void press(int b) {
    SelfTest& st = *ctx().st;
    Hub& h = *ctx().hub;
    static const AlarmLevel lv[3] = {AlarmLevel::High, AlarmLevel::Medium, AlarmLevel::Low};
    switch (step) {
      case -1:  // overview: [Run 1-5] [Next step] [Save report] [Exit]
        if (b == 0) h.run_selftest_auto();
        if (b == 1) {
          for (int i = SelfTest::TOUCH; i < SelfTest::kCount; ++i)
            if (st.steps()[i].result == StepResult::NotRun) {
              start(i);
              break;
            }
        }
        if (b == 2) h.save_selftest();
        if (b == 3) show_settings(SettingsPage::About);
        break;
      case SelfTest::ALARM:  // [Did not hear] [Heard it] [Play again] [Skip]
        if (b == 0 || b == 1) {
          heard[sub] = b == 1;
          if (++sub < 3) {
            h.play_test_sound(lv[sub]);
          } else {
            std::string d = std::string("high ") + (heard[0] ? "heard" : "NOT heard") + ", medium " +
                            (heard[1] ? "heard" : "NOT heard") + ", low " + (heard[2] ? "heard" : "NOT heard");
            finish(SelfTest::ALARM, heard[0] && heard[1] && heard[2] ? StepResult::Pass : StepResult::Fail, d);
          }
        }
        if (b == 2) h.play_test_sound(lv[sub]);
        if (b == 3) finish(SelfTest::ALARM, StepResult::Skip, "skipped by user");
        break;
      case SelfTest::BLUETOOTH:  // [Skip] [Done]
        if (b == 0) finish(SelfTest::BLUETOOTH, StepResult::Skip, "skipped by user");
        if (b == 1) {
          std::string d;
          for (const auto& f : h.found_meters()) d += f.name + " " + f.addr + " " + std::to_string(f.rssi) + " dBm; ";
          finish(SelfTest::BLUETOOTH, h.found_meters().empty() ? StepResult::Fail : StepResult::Pass,
                 h.found_meters().empty() ? "No device offering the Glucose Service (0x1808) was found" : d);
        }
        break;
      case SelfTest::BACKLIGHT:  // [Skip] [Go dark], then [It stayed on] [It went dark]
        if (sub == 0 && b == 0) finish(SelfTest::BACKLIGHT, StepResult::Skip, "skipped by user");
        else if (sub == 0 && b == 1) {
          sub = 1;
          sub_start = h.mono();
          h.selftest_backlight(0);
        } else if (sub == 2 && b == 0) {
          finish(SelfTest::BACKLIGHT, StepResult::Fail, "the backlight did not switch off");
        } else if (sub == 2 && b == 1) {
          finish(SelfTest::BACKLIGHT, StepResult::Pass, "switched off for 3 s and on again");
        }
        break;
      default: break;
    }
    refresh();
  }

  void refresh() override {
    SelfTest& st = *ctx().st;
    Hub& h = *ctx().hub;
    if (banner_ != static_cast<int>(banner_on())) {
      banner_ = banner_on();
      page.layout(banner_);
    }
    for (int i = 0; i < SelfTest::kCount; ++i) {
      const StepResult r = st.steps()[i].result;
      set_text(res[i], r == StepResult::Pass   ? "Pass"
                       : r == StepResult::Fail ? "Fail"
                       : r == StepResult::Skip ? "Skipped"
                                               : "");
      set_color(res[i], r == StepResult::Pass ? col::kOk : r == StepResult::Fail ? col::kBad : col::kMuted);
      set_bg(rows[i], i == step ? col::kSelBg : pal::kGrey.bg);
    }
    set_hidden(p_note, step != -1);
    static const char* lvn[3] = {"high", "medium", "low"};
    switch (step) {
      case -1: {
        int done = 0, fail = -1;
        for (int i = 0; i < SelfTest::kCount; ++i) {
          const StepResult r = st.steps()[i].result;
          if (r != StepResult::NotRun) ++done;
          if (r == StepResult::Fail && fail < 0) fail = i;
        }
        set_text(p_title, std::to_string(done) + " of " + std::to_string(static_cast<int>(SelfTest::kCount)) + " done");
        set_text(p_text, "Steps 1 to 5 check the parts by themselves. Steps 6 to 10 need you.");
        const std::string num = fail < 0 ? "" : std::to_string(fail + 1) + ". ";
        set_text(p_note, fail < 0 ? "" : num + st.steps()[fail].detail);
        set_buttons("Run 1 to 5", "Next step", "Save report", "Exit");
        break;
      }
      case SelfTest::ALARM:
        set_text(p_title, "8. Alarm sound");
        set_text(p_text, std::string("Playing the ") + lvn[sub] + " level pattern. Did you hear it?");
        set_buttons("Did not hear", "Heard it", "Play again", "Skip");
        break;
      case SelfTest::BLUETOOTH: {
        set_text(p_title, "9. Bluetooth scan");
        MonoMs left = 10000 - (h.mono() - sub_start);
        std::string t = left > 0 ? "Scanning for 10 s... " + std::to_string(left / 1000 + 1) + " s\n"
                                 : std::string("Scan finished.\n");
        t += "Turn the meter on (or use the fake meter).\nFound with the Glucose Service:\n";
        for (const auto& f : h.found_meters()) t += "  " + f.name + " " + f.addr + "\n";
        if (h.found_meters().empty()) t += "  none yet\n";
        set_text(p_text, t);
        set_buttons("Skip", "Done", nullptr, nullptr);
        break;
      }
      case SelfTest::BACKLIGHT: {
        set_text(p_title, "10. Backlight");
        // This board can only switch the light on or off. The light comes back
        // by itself, so nobody has to find a button in the dark.
        if (sub == 1 && h.mono() - sub_start >= 3000) {
          h.selftest_backlight(-1);
          sub = 2;
        }
        if (sub == 2) {
          set_text(p_text, "Did the screen go dark for 3 seconds and come back?");
          set_buttons("It stayed on", "It went dark", nullptr, nullptr);
        } else {
          set_text(p_text, "Tap Go dark. The light goes off for 3 seconds and comes back by itself.");
          set_buttons("Skip", "Go dark", nullptr, nullptr);
        }
        break;
      }
      default:
        set_text(p_title, st.steps()[step].name);
        set_text(p_text, "Follow the steps on the screen.");
        set_buttons(nullptr, nullptr, nullptr, nullptr);
    }
  }
};

SelfTestScreen* SelfTestScreen::me = nullptr;

}  // namespace

bool touch_target(int* x, int* y) {
  const SelfTestScreen* s = SelfTestScreen::me;
  if (!s || !s->overlay || s->step != SelfTest::TOUCH) return false;
  *x = s->tx(s->sub);
  *y = s->ty(s->sub);
  return true;
}

void set_touch_raw_source(bool (*fn)(int*, int*)) { g_raw_touch = fn; }

ScreenView* make_selftest() { return new SelfTestScreen(); }

}  // namespace ui
