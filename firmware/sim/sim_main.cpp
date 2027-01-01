// NexusAid hub PC simulator (D3, R7).
//
//   nexus_sim                      window, 800 x 480
//   nexus_sim --zoom 1.5           bigger window
//   nexus_sim --script s.txt       run a scenario and check results (R7.5)
//   nexus_sim --headless --script s.txt   same, no window (CI)
//   nexus_sim --shots              screenshot all screens to sim_out/ and quit
//   nexus_sim --splash-frames      screenshot the opening animation every 100 ms and quit
//
// It runs the same app/ and ui/ code as the hub. Only hal/ is fake.
#ifndef __EMSCRIPTEN__
#include <SDL2/SDL.h>
#endif
#include <sys/stat.h>
#ifndef __EMSCRIPTEN__
#include <zlib.h>
#endif

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>

#include "config_defaults.h"
#include "lvgl.h"
#include "sound_patterns.h"
#include "runtime.h"
#include "sim_hal.h"
#include "ui.h"
#include "ui_common.h"

namespace {

constexpr int W = 800, H = 480;
uint16_t g_fb[W * H];
bool g_dirty = true;

struct Sim {
  std::string data_dir = "sim_out/data";
  std::string out_dir = "sim_out";
  bool headless = false;
  bool splash = true;  // play the opening animation at each power-on (off for scripts and shots)
  float zoom = 1.0f;
  double speed = 1.0;
  // fakes
  sim::Rtc rtc;
  sim::Temp temp;
  sim::Battery batt;
  sim::Sound sound;
  sim::Backlight bl;
  sim::Meter meter;
  sim::Board board;
  std::unique_ptr<PosixFs> flash, sd;
  std::unique_ptr<sim::FileKv> kv;
  std::unique_ptr<Runtime> rt;
  // touch
  bool mouse_down = false;
  int mx = 0, my = 0;
  // script
  int checks = 0, failures = 0;
  MonoMs next_ui = 0;
  MonoMs ui_every = 250;
};
Sim S;

void mkdirs(const std::string& p) {
  std::string cur;
  for (char c : p + "/") {
    if (c == '/' && !cur.empty()) mkdir(cur.c_str(), 0755);
    cur.push_back(c);
  }
}

// ---------------------------------------------------------------- PNG

#ifndef __EMSCRIPTEN__
void png_chunk(FILE* f, const char* type, const unsigned char* data, uint32_t len) {
  unsigned char b[4] = {static_cast<unsigned char>(len >> 24), static_cast<unsigned char>(len >> 16),
                        static_cast<unsigned char>(len >> 8), static_cast<unsigned char>(len)};
  fwrite(b, 1, 4, f);
  fwrite(type, 1, 4, f);
  if (len) fwrite(data, 1, len, f);
  uLong crc = crc32(0, reinterpret_cast<const Bytef*>(type), 4);
  if (len) crc = crc32(crc, data, len);
  unsigned char c[4] = {static_cast<unsigned char>(crc >> 24), static_cast<unsigned char>(crc >> 16),
                        static_cast<unsigned char>(crc >> 8), static_cast<unsigned char>(crc)};
  fwrite(c, 1, 4, f);
}

bool write_png(const std::string& path) {
  std::vector<unsigned char> raw;
  raw.reserve((W * 3 + 1) * H);
  int bl = sim::world().backlight;
  for (int y = 0; y < H; ++y) {
    raw.push_back(0);
    for (int x = 0; x < W; ++x) {
      uint16_t p = g_fb[y * W + x];
      int r = ((p >> 11) & 0x1F) * 255 / 31, g = ((p >> 5) & 0x3F) * 255 / 63, b = (p & 0x1F) * 255 / 31;
      if (bl < cfg::kBacklightOnPct && bl >= 0) {  // dark, or the low level some boards can do
        float k = bl < 5 ? 0.06f : bl / 100.0f;
        r = static_cast<int>(r * k), g = static_cast<int>(g * k), b = static_cast<int>(b * k);
      }
      raw.push_back(static_cast<unsigned char>(r));
      raw.push_back(static_cast<unsigned char>(g));
      raw.push_back(static_cast<unsigned char>(b));
    }
  }
  uLongf zlen = compressBound(raw.size());
  std::vector<unsigned char> z(zlen);
  if (compress2(z.data(), &zlen, raw.data(), raw.size(), 6) != Z_OK) return false;
  FILE* f = fopen(path.c_str(), "wb");
  if (!f) return false;
  const unsigned char sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
  fwrite(sig, 1, 8, f);
  unsigned char ihdr[13] = {0, 0, W >> 8, W & 0xFF, 0, 0, H >> 8, H & 0xFF, 8, 2, 0, 0, 0};
  png_chunk(f, "IHDR", ihdr, 13);
  png_chunk(f, "IDAT", z.data(), static_cast<uint32_t>(zlen));
  png_chunk(f, "IEND", nullptr, 0);
  fclose(f);
  return true;
}

#else
bool write_png(const std::string&) { return false; }  // the browser page saves screenshots itself
#endif

// ---------------------------------------------------------------- LVGL glue

void flush_cb(lv_display_t* d, const lv_area_t*, uint8_t*) {
  g_dirty = true;
  lv_display_flush_ready(d);
}

// Pixels LVGL marked for redrawing: the drawing cost on the real board.
uint64_t g_inv_px = 0;
void count_redraw(lv_event_t* e) {
  const lv_area_t* a = static_cast<const lv_area_t*>(lv_event_get_param(e));
  if (a) g_inv_px += static_cast<uint64_t>(lv_area_get_width(a)) * lv_area_get_height(a);
}

void touch_cb(lv_indev_t*, lv_indev_data_t* data) {
  bool pressed = S.rt && S.rt->touch_gate(S.mouse_down);
  data->point.x = S.mx;
  data->point.y = S.my;
  data->state = pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

bool raw_touch(int* x, int* y) {
  *x = S.mx;
  *y = S.my;
  return true;
}

uint32_t tick_cb() {
  if (S.headless) return static_cast<uint32_t>(sim::world().mono);
  using namespace std::chrono;
  static auto t0 = steady_clock::now();
  return static_cast<uint32_t>(duration_cast<milliseconds>(steady_clock::now() - t0).count());
}

void print(const std::string& s) { fputs(s.c_str(), stdout); }

void build_runtime(const char* reason) {
  S.board.reset_reason_ = reason;
  S.board.sd_root = S.data_dir + "/sd";
  S.flash = std::make_unique<PosixFs>(S.data_dir + "/flash");
  S.sd = std::make_unique<PosixFs>(S.data_dir + "/sd");
  S.sd->set_available_hook([] { return sim::world().sd_present; });
  S.kv = std::make_unique<sim::FileKv>(S.data_dir + "/nvs.txt");
  Platform p;
  p.rtc = &S.rtc;
  p.temp = &S.temp;
  p.battery = &S.batt;
  p.sound = &S.sound;
  p.backlight = &S.bl;
  p.meter = &S.meter;
  p.board = &S.board;
  p.flash = S.flash.get();
  p.sd = S.sd.get();
  p.kv = S.kv.get();
  p.random_id = 0x5EED0001;
  p.print = print;
  S.rt = std::make_unique<Runtime>(p);
  S.rt->begin();
  ui::init(S.rt->hub(), S.rt->selftest());
  S.rt->step();
  ui::refresh();
  if (S.splash) ui::play_splash();
}

void power_cycle(const char* why) {
  // Everything in RAM is lost; flash, NVS, the RTC and the card keep their data.
  ui::close_dialogs();
  lv_obj_clean(lv_layer_top());
  lv_obj_clean(lv_screen_active());
  S.rt.reset();
  S.meter = sim::Meter();
  sim::world().mono += 2000;  // the hub is off for 2 s
  sim::world().boot_mono = sim::world().mono;
  build_runtime(why);
}

// One simulated step of `ms` milliseconds.
void step_sim(MonoMs ms) {
  sim::world().advance(ms);
  if (!S.rt) return;  // hub switched off: only the world moves on
  S.rt->step();
  if (S.rt->reboot_requested()) power_cycle("software");
  if (sim::world().mono >= S.next_ui) {
    ui::refresh();
    S.next_ui = sim::world().mono + S.ui_every;
  }
}

void render_now() {
  lv_timer_handler();
  lv_refr_now(nullptr);
}

const char* kScreens[] = {"home", "glucose", "insulin", "schedule", "settings", "selftest"};

bool screenshot(const std::string& name) {
  render_now();
  mkdirs(S.out_dir);
  std::string p = S.out_dir + "/" + name + ".png";
  bool ok = write_png(p);
  printf("[sim] screenshot %s %s\n", p.c_str(), ok ? "saved" : "FAILED");
  return ok;
}

// ---------------------------------------------------------------- scenario scripts

MonoMs parse_dur(const std::string& s) {
  // 90 or 90s = seconds, 5m = minutes, 2h = hours, 250ms = milliseconds.
  double v = atof(s.c_str());
  if (s.size() > 2 && s.compare(s.size() - 2, 2, "ms") == 0) return static_cast<MonoMs>(v);
  char u = s.empty() ? 's' : s.back();
  if (u == 'h') return static_cast<MonoMs>(v * 3600000);
  if (u == 'm') return static_cast<MonoMs>(v * 60000);
  return static_cast<MonoMs>(v * 1000);
}

void advance(MonoMs ms) {
  // Long jumps (hours) use coarser steps so a scripted day runs in seconds.
  // Alarm timing is in whole seconds, so 500 ms steps lose nothing.
  const bool longjump = ms > 120000;
  const MonoMs step = longjump ? 500 : 100;
  S.ui_every = longjump ? 5000 : 250;
  for (MonoMs t = 0; t < ms; t += step) {
    step_sim(std::min(step, ms - t));
    if (!S.headless && (t % 1000) == 0) lv_timer_handler();
  }
  render_now();
}

void check(bool ok, const std::string& what, const std::string& got) {
  ++S.checks;
  if (!ok) ++S.failures;
  printf("  %s  %s%s\n", ok ? "PASS" : "FAIL", what.c_str(), ok ? "" : ("  (got: " + got + ")").c_str());
}

bool click(const std::string& id) {
  lv_obj_t* o = ui::find(id);
  if (!o || lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return false;
  // Scroll it into view the way a user would, then press like a finger:
  // through the touch gate, at the object's centre.
  lv_obj_scroll_to_view_recursive(o, LV_ANIM_OFF);
  lv_obj_update_layout(o);
  lv_area_t a;
  lv_obj_get_coords(o, &a);
  S.mx = (a.x1 + a.x2) / 2;
  S.my = (a.y1 + a.y2) / 2;
  S.mouse_down = true;
  for (int i = 0; i < 3; ++i) {
    lv_timer_handler();
    sim::world().mono += 40;
    lv_refr_now(nullptr);
  }
  S.mouse_down = false;
  for (int i = 0; i < 3; ++i) {
    lv_timer_handler();
    sim::world().mono += 40;
  }
  S.rt->step();
  ui::refresh();
  render_now();
  return true;
}

std::string alarm_ids() {
  std::string s;
  for (const auto& a : S.rt->hub().alarms().active()) s += a.c.id + (a.sounding ? "(sounding) " : " ");
  return s.empty() ? "none" : s;
}

int log_count(const std::string& needle) {
  int n = 0;
  S.rt->store().for_each_line([&](const std::string& l) {
    const std::string line = l + "\n";  // a needle may end at the line end
    for (size_t p = line.find(needle); p != std::string::npos; p = line.find(needle, p + 1)) ++n;
  });
  return n;
}

void fresh_data() {
  std::string cmd = "rm -rf '" + S.data_dir + "'";
  if (system(cmd.c_str()) != 0) {
  }
  mkdirs(S.data_dir + "/flash");
  mkdirs(S.data_dir + "/sd");
}

// One scenario line. Also used by the browser version for its controls.
void exec_line(const std::string& line, int ln) {
  if (line.empty() || line[0] == '#') return;
  std::istringstream is(line);
  std::string cmd, a, b, c;
  is >> cmd;
  sim::World& w = sim::world();
  static const char* kWhileOff[] = {"say", "start", "advance", "meter", "temp", "battery", "charger", "card", "sensor", "power"};
  if (!S.rt && std::find(std::begin(kWhileOff), std::end(kWhileOff), cmd) == std::end(kWhileOff)) {
    printf("line %d: the hub is off; '%s' needs it on (use power on)\n", ln, cmd.c_str());
    ++S.failures;
    return;
  }
  if (cmd == "say") {
    printf("\n== %s\n", line.substr(4).c_str());
  } else if (cmd == "start") {  // start YYYY-MM-DD HH:MM:SS [option X]
    is >> a >> b;
    WallTime t;
    timeutil::parse_iso(a + " " + b, t);
    if (S.rt) {
      ui::close_dialogs();
      lv_obj_clean(lv_layer_top());
      lv_obj_clean(lv_screen_active());
      S.rt.reset();
    }
    fresh_data();
    w = sim::World();
    w.rtc_base = t;
    w.mono = 1000;
    w.rtc_base_mono = w.mono;
    S.meter = sim::Meter();
    build_runtime("poweron");
    S.next_ui = 0;
  } else if (cmd == "advance") {
    is >> a;
    advance(parse_dur(a));
  } else if (cmd == "advance_to") {  // advance_to HH:MM
    is >> a;
    int hh = 0, mm = 0;
    sscanf(a.c_str(), "%d:%d", &hh, &mm);
    WallTime now = S.rt->hub().now();
    WallTime target = timeutil::day_start(now) + hh * 3600 + mm * 60;
    if (target <= now) target += kDay;
    advance((target - now) * 1000);
  } else if (cmd == "card") {
    is >> a;
    w.sd_present = a == "in";
  } else if (cmd == "battery") {
    is >> a >> b;
    w.battery_pct = static_cast<float>(atof(a.c_str()));
    w.charger = b == "charging";
  } else if (cmd == "charger") {
    is >> a;
    w.charger = a == "on";
  } else if (cmd == "temp") {  // temp 31.5 [now]
    is >> a >> b;
    w.env_c = static_cast<float>(atof(a.c_str()));
    if (b == "now") w.sensor_c = w.env_c;
  } else if (cmd == "sensor") {
    is >> a;
    w.sht_present = a == "plug";
  } else if (cmd == "meter") {  // meter add 118 [control] [ago 5m] | meter on | meter off
    is >> a;
    if (a == "on" || a == "off") {
      w.meter_on = a == "on";
    } else if (a == "add") {
      is >> b;
      int v = atoi(b.c_str());
      bool ctrl = false;
      WallTime t = w.rtc_now();
      std::string tok;
      while (is >> tok) {
        if (tok == "control") ctrl = true;
        if (tok == "ago") {
          is >> tok;
          t -= parse_dur(tok) / 1000;
        }
        if (tok == "clock_ahead") {
          is >> tok;
          t += parse_dur(tok) / 1000;
        }
      }
      w.meter_mem.push_back({w.meter_next_seq++, t, v, ctrl});
    } else if (a == "unpair") {
      w.meter_bonded = false;
    }
  } else if (cmd == "rtc") {  // rtc unplug | plug
    is >> a;
    w.rtc_present = a == "plug";
  } else if (cmd == "setup_prompt") {  // what the hub does when the opening animation ends
    ui::maybe_setup_prompt();
    render_now();
  } else if (cmd == "press_cross") {  // tap the self-test cross exactly where it is drawn
    check(click("selftest.cross"), "tap the cross", "no cross on the screen");
  } else if (cmd == "press") {
    is >> a;
    check(click(a), "press " + a, "no visible object with that name");
  } else if (cmd == "show") {
    is >> a;
    for (int i = 0; i < 6; ++i)
      if (a == kScreens[i]) ui::show(static_cast<ui::Screen>(i));
    render_now();
  } else if (cmd == "clock") {  // clock set YYYY-MM-DD HH:MM:SS (through the hub, like Settings)
    is >> a >> b >> c;
    WallTime t;
    timeutil::parse_iso(b + " " + c, t);
    S.rt->hub().set_clock(timeutil::to_civil(t), "script");
    advance(200);
  } else if (cmd == "power") {  // power cycle | power off | power on
    is >> a;
    if (a == "off") {
      if (S.rt) {
        ui::close_dialogs();
        lv_obj_clean(lv_layer_top());
        lv_obj_clean(lv_screen_active());
        S.rt.reset();
        S.meter = sim::Meter();
      }
    } else {
      if (S.rt) {
        power_cycle("poweron");
      } else {
        w.boot_mono = w.mono;
        build_runtime("poweron");
      }
      S.next_ui = 0;
      advance(500);
    }
  } else if (cmd == "console") {
    S.rt->console_line(line.substr(8));
  } else if (cmd == "scroll") {  // scroll <object> <y pixels from top>
    int y = 0;
    is >> a >> y;
    lv_obj_t* o = ui::find(a);
    check(o != nullptr, "scroll " + a, "no object with that name");
    if (o) lv_obj_scroll_to_y(o, y, LV_ANIM_OFF);
    render_now();
  } else if (cmd == "wake") {  // a tap on the status bar, as a user wakes a dark screen
    if (!S.rt->hub().screen_on()) click("status.time");
    render_now();
  } else if (cmd == "screenshot") {
    is >> a;
    screenshot(a);
  } else if (cmd == "expect") {
    is >> a;
    Hub& h = S.rt->hub();
    if (a == "alarm" || a == "no-alarm") {
      is >> b;
      bool has = false;
      for (const auto& x : h.alarms().active())
        if (x.c.id.compare(0, b.size(), b) == 0) has = true;
      check(has == (a == "alarm"), a + " " + b, alarm_ids());
    } else if (a == "top") {
      is >> b;
      std::string top = h.alarms().top() ? h.alarms().top()->c.id : "none";
      check(top.compare(0, b.size(), b) == 0, "top alarm " + b, top);
    } else if (a == "sounding" || a == "silent") {
      check(h.alarms().any_sounding() == (a == "sounding"), a, alarm_ids());
    } else if (a == "text") {  // expect text <object> <text...>
      is >> b;
      std::string want;
      std::getline(is, want);
      while (!want.empty() && want[0] == ' ') want.erase(0, 1);
      lv_obj_t* o = ui::find(b);
      std::string got = "(missing)";
      if (o && lv_obj_check_type(o, &lv_label_class)) got = lv_label_get_text(o);
      else if (o && lv_obj_get_child_count(o) && lv_obj_check_type(lv_obj_get_child(o, 0), &lv_label_class))
        got = lv_label_get_text(lv_obj_get_child(o, 0));
      check(got.find(want) != std::string::npos, "text of " + b + " has \"" + want + "\"", got);
    } else if (a == "icon") {  // expect icon <object> <name>: names are in ui/fonts/nx_icons.h
      is >> b >> c;
      lv_obj_t* o = ui::find(b);
      const std::string got = o && lv_obj_check_type(o, &lv_label_class) ? ui::icon_name(lv_label_get_text(o)) : "(missing)";
      check(got == c, "icon of " + b + " is " + c, got);
    } else if (a == "visible" || a == "hidden") {  // expect visible|hidden <object>
      is >> b;
      lv_obj_t* o = ui::find(b);
      check(o && lv_obj_is_visible(o) == (a == "visible"), b + " is " + a, o ? (a == "visible" ? "hidden" : "visible") : "(missing)");
    } else if (a == "log") {  // expect log <needle> <count>
      std::string rest;
      std::getline(is, rest);
      size_t sp = rest.find_last_of(' ');
      std::string needle = rest.substr(1, sp - 1);
      int want = atoi(rest.substr(sp + 1).c_str());
      int got = log_count(needle);
      check(got == want, "log has \"" + needle + "\" x" + std::to_string(want), std::to_string(got));
    } else if (a == "card_log") {
      std::string rest;
      std::getline(is, rest);
      size_t sp = rest.find_last_of(' ');
      std::string needle = rest.substr(1, sp - 1);
      int want = atoi(rest.substr(sp + 1).c_str());
      std::ifstream f(S.data_dir + "/sd/events.csv");
      std::stringstream ss;
      ss << f.rdbuf();
      std::string all = ss.str();
      int got = 0;
      for (size_t p = all.find(needle); p != std::string::npos; p = all.find(needle, p + 1)) ++got;
      check(got == want, "card has \"" + needle + "\" x" + std::to_string(want), std::to_string(got));
    } else if (a == "injections") {
      is >> b;
      check(static_cast<int>(h.injections().size()) == atoi(b.c_str()), "injections = " + b,
            std::to_string(h.injections().size()));
    } else if (a == "readings") {
      is >> b;
      check(static_cast<int>(h.readings().size()) == atoi(b.c_str()), "readings = " + b,
            std::to_string(h.readings().size()));
    } else if (a == "sounds") {  // expect sounds high >= 3
      is >> b >> c;
      std::string n;
      is >> n;
      int cnt = 0;
      for (auto& s : w.sounds)
        if (s == b) ++cnt;
      int want = atoi(n.c_str());
      bool ok = c == ">=" ? cnt >= want : c == "<=" ? cnt <= want : cnt == want;
      check(ok, "sounds " + b + " " + c + " " + n, std::to_string(cnt));
    } else if (a == "screen") {
      is >> b;
      bool on = b == "on";
      check(h.screen_on() == on, "screen " + b, h.screen_on() ? "on" : "off");
    } else if (a == "page") {
      is >> b;
      check(b == ui::screen_name(ui::current()), "showing " + b, ui::screen_name(ui::current()));
    } else if (a == "doses") {  // expect doses N: saved schedule has N active times
      is >> b;
      int n = static_cast<int>(h.settings().schedule.active_slots().size());
      check(n == atoi(b.c_str()), "doses a day = " + b, std::to_string(n));
    } else if (a == "idle_redraw") {  // expect idle_redraw N: at most N pixels redrawn in 2 s with nothing going on
      is >> b;
      advance(500);
      lv_display_add_event_cb(lv_display_get_default(), count_redraw, LV_EVENT_INVALIDATE_AREA, nullptr);
      g_inv_px = 0;
      advance(2000);
      const uint64_t px = g_inv_px;
      lv_display_remove_event_cb_with_user_data(lv_display_get_default(), count_redraw, nullptr);
      check(px <= static_cast<uint64_t>(atoll(b.c_str())), "idle redraw <= " + b + " pixels in 2 s", std::to_string(px));
    } else if (a == "touch_target") {  // expect touch_target: the cross is where a tap is expected
      int x = 0, y = 0;
      lv_obj_t* o = ui::find("selftest.cross");
      const bool have = o && ui::touch_target(&x, &y);
      lv_area_t ar = {};
      if (o) lv_obj_get_coords(o, &ar);
      const int dx = (ar.x1 + ar.x2) / 2 - x, dy = (ar.y1 + ar.y2) / 2 - y;
      check(have && dx >= -1 && dx <= 1 && dy >= -1 && dy <= 1, "cross drawn where the tap is expected",
            "off by " + std::to_string(dx) + "," + std::to_string(dy));
    } else if (a == "backlight") {  // expect backlight on|off
      is >> b;
      check((w.backlight > 0) == (b == "on"), "backlight " + b, std::to_string(w.backlight));
    } else if (a == "clock_valid") {
      check(h.clock_valid(), "clock is set", "not set");
    } else {
      printf("line %d: unknown expect %s\n", ln, a.c_str());
      ++S.failures;
    }
  } else if (cmd == "clear_sounds") {
    w.sounds.clear();
  } else {
    printf("line %d: unknown command %s\n", ln, cmd.c_str());
    ++S.failures;
  }
}

int run_script(const std::string& path) {
  std::ifstream in(path);
  if (!in) {
    fprintf(stderr, "cannot open %s\n", path.c_str());
    return 2;
  }
  S.sound.quiet = true;
  std::string line;
  int ln = 0;
  printf("[sim] scenario %s\n", path.c_str());
  while (std::getline(in, line)) {
    ++ln;
    exec_line(line, ln);
  }
  printf("\n[sim] %s: %d checks, %d failed\n", path.c_str(), S.checks, S.failures);
  return S.failures ? 1 : 0;
}

// ---------------------------------------------------------------- interactive keys

const char* kHelp =
    "\nNexusAid simulator keys (R7.3)\n"
    "  1..6      meter test: 55, 110, 200, 300, 15 (LO), 650 (HI) mg/dL; with Shift = control solution\n"
    "  M         meter Bluetooth off/on (take tests while off for the gap test)\n"
    "  [ ]       pocket temperature -1 / +1 C (Shift: -5 / +5)\n"
    "  E         unplug / plug the temperature sensor\n"
    "  B N       battery -10 / +10 %     C  charger on/off\n"
    "  S         remove / insert the SD card\n"
    "  P         power cut and back on (keeps stored data)\n"
    "  F1 F2 F3  clock speed 1x, 60x, 600x\n"
    "  J K       time passes: +10 min / +1 h\n"
    "  , .       change the hub clock -1 h / +1 h (like Settings, logged TIME_SET)\n"
    "  X         screenshot this screen     A  screenshot all screens\n"
    "  H         this help\n";

void meter_test(int v, bool ctrl) {
  sim::World& w = sim::world();
  w.meter_mem.push_back({w.meter_next_seq++, w.rtc_now(), v, ctrl});
  printf("[meter] test %d mg/dL%s (seq %u)%s\n", v, ctrl ? " control" : "", w.meter_next_seq - 1,
         w.meter_on ? "" : ", Bluetooth off: kept in the meter");
}

void shots() {
  for (int i = 0; i < 5; ++i) {
    ui::show(static_cast<ui::Screen>(i));
    S.rt->step();
    ui::refresh();
    screenshot(std::string("screen_") + kScreens[i]);
  }
  ui::show(ui::Screen::Home);
}

#ifndef __EMSCRIPTEN__
void key(SDL_Keycode k, bool shift) {
  sim::World& w = sim::world();
  const int vals[6] = {55, 110, 200, 300, 15, 650};
  if (k >= SDLK_1 && k <= SDLK_6) meter_test(vals[k - SDLK_1], shift);
  switch (k) {
    case SDLK_m: w.meter_on = !w.meter_on; printf("[meter] Bluetooth %s\n", w.meter_on ? "on" : "off"); break;
    case SDLK_LEFTBRACKET: w.env_c -= shift ? 5 : 1; printf("[world] pocket %.1f C\n", w.env_c); break;
    case SDLK_RIGHTBRACKET: w.env_c += shift ? 5 : 1; printf("[world] pocket %.1f C\n", w.env_c); break;
    case SDLK_e: w.sht_present = !w.sht_present; printf("[world] temperature sensor %s\n", w.sht_present ? "plugged" : "unplugged"); break;
    case SDLK_b: w.battery_pct = std::max(0.0f, w.battery_pct - 10); printf("[world] battery %.0f%%\n", w.battery_pct); break;
    case SDLK_n: w.battery_pct = std::min(100.0f, w.battery_pct + 10); printf("[world] battery %.0f%%\n", w.battery_pct); break;
    case SDLK_c: w.charger = !w.charger; printf("[world] charger %s\n", w.charger ? "on" : "off"); break;
    case SDLK_s: w.sd_present = !w.sd_present; printf("[world] SD card %s\n", w.sd_present ? "in" : "out"); break;
    case SDLK_p: printf("[world] power cut\n"); power_cycle("poweron"); break;
    case SDLK_F1: S.speed = 1; printf("[world] speed 1x\n"); break;
    case SDLK_F2: S.speed = 60; printf("[world] speed 60x\n"); break;
    case SDLK_F3: S.speed = 600; printf("[world] speed 600x\n"); break;
    case SDLK_j: advance(10 * 60000); break;
    case SDLK_k: advance(60 * 60000); break;
    case SDLK_COMMA:
    case SDLK_PERIOD: {
      Hub& h = S.rt->hub();
      WallTime t = (h.clock_valid() ? h.now() : timeutil::kEarliestValid) + (k == SDLK_COMMA ? -3600 : 3600);
      h.set_clock(timeutil::to_civil(t), "simulator");
      break;
    }
    case SDLK_x: {
      static int n = 0;
      screenshot("shot_" + std::to_string(++n) + "_" + ui::screen_name(ui::current()));
      break;
    }
    case SDLK_a: shots(); break;
    case SDLK_h: fputs(kHelp, stdout); break;
    default: break;
  }
}

#endif  // !__EMSCRIPTEN__

}  // namespace

int main(int argc, char** argv) {
  std::string script;
  bool do_shots = false;
  bool do_splash = false;
  bool do_setup = false;
  bool fresh = false;
  for (int i = 1; i < argc; ++i) {
    std::string a = argv[i];
    if (a == "--headless") S.headless = true;
    else if (a == "--script" && i + 1 < argc) script = argv[++i];
    else if (a == "--zoom" && i + 1 < argc) S.zoom = static_cast<float>(atof(argv[++i]));
    else if (a == "--out" && i + 1 < argc) S.out_dir = argv[++i];
    else if (a == "--data" && i + 1 < argc) S.data_dir = argv[++i];
    else if (a == "--shots") do_shots = true;
    else if (a == "--splash-frames") do_splash = true;
    else if (a == "--setup-mocks") do_setup = true;
    else if (a == "--fresh") fresh = true;
    else {
      printf("usage: nexus_sim [--headless] [--script file] [--shots] [--splash-frames] [--zoom 1.5] [--out dir] [--data dir] [--fresh]\n");
      return 2;
    }
  }
  if (!script.empty() || do_shots) S.headless = S.headless || !getenv("DISPLAY");
  if (fresh) fresh_data();
  mkdirs(S.data_dir + "/flash");
  mkdirs(S.data_dir + "/sd");

  lv_init();
  lv_tick_set_cb(tick_cb);
  lv_display_t* disp = lv_display_create(W, H);
  lv_display_set_color_format(disp, LV_COLOR_FORMAT_RGB565);
  lv_display_set_buffers(disp, g_fb, nullptr, sizeof g_fb, LV_DISPLAY_RENDER_MODE_DIRECT);
  lv_display_set_flush_cb(disp, flush_cb);
  lv_indev_t* tp = lv_indev_create();
  lv_indev_set_type(tp, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(tp, touch_cb);
  ui::set_touch_raw_source(raw_touch);

  sim::World& w = sim::world();
  if (w.rtc_base == 0) {
    timeutil::parse_iso("2026-12-15 06:50:00", w.rtc_base);
    w.mono = 1000;
    w.rtc_base_mono = w.mono;
  }

  if (!script.empty() || do_shots) S.splash = false;
  if (do_setup) {
    // The "Set the time" notice: the power-on prompt, the dose tile and the bar.
    S.headless = true;
    S.splash = false;
    sim::world().rtc_lost_power = true;
    sim::world().sht_present = false;  // a second notice, so the "1 more" button shows too
    int rc = 0;
    // Power-on as on the board: animation, then the prompt.
    S.splash = true;
    build_runtime("poweron");
    for (int k = 0; k < 300; ++k) {
      sim::world().mono += 10;
      lv_timer_handler();
    }
    screenshot("setup_prompt");
    ui::close_dialogs();
    lv_obj_clean(lv_layer_top());
    lv_obj_clean(lv_screen_active());
    S.rt.reset();
    S.splash = false;
    build_runtime("poweron");
    advance(90000);  // long enough for the missing sensor to raise its notice
    const std::pair<ui::Screen, const char*> pages[3] = {
        {ui::Screen::Home, "setup_home"}, {ui::Screen::Glucose, "setup_glucose"}, {ui::Screen::Settings, "setup_settings"}};
    for (const auto& pg : pages) {
      ui::show(pg.first);
      advance(500);
      if (!screenshot(pg.second)) rc = 1;
    }
    return rc;
  }
  if (do_splash) {
    // Frames of the opening animation every 100 ms, for checking it by eye.
    S.headless = true;
    // Count how many pixels LVGL has to redraw: the cost on the real board.
    static uint64_t g_px = 0;
    lv_display_add_event_cb(lv_display_get_default(), [](lv_event_t* e) {
      const lv_area_t* a = static_cast<const lv_area_t*>(lv_event_get_param(e));
      if (a) g_px += static_cast<uint64_t>(lv_area_get_width(a)) * lv_area_get_height(a);
      if (a && getenv("NEXUS_SPLASH_AREAS")) printf("    inv %d,%d %dx%d\n", (int)a->x1, (int)a->y1, (int)lv_area_get_width(a), (int)lv_area_get_height(a));
    }, LV_EVENT_INVALIDATE_AREA, nullptr);
    build_runtime("poweron");
    for (int i = 0; i <= 28; ++i) {
      char n[32];
      snprintf(n, sizeof n, "splash_%04d", i * 100);
      uint64_t before = g_px;
      screenshot(n);
      // 10 ms ticks, like the board's main loop, so each animation step is seen.
      for (int k = 0; k < 10; ++k) {
        sim::world().mono += 10;
        lv_timer_handler();
      }
      if (getenv("NEXUS_SPLASH_DEBUG")) printf("  %s: %.2f screens\n", n, (g_px - before) / double(W * H));
    }
    printf("[sim] splash redraw: %.1f full screens in total\n", g_px / double(W * H));
    printf("[sim] splash gone: %s\n", ui::splash_playing() ? "NO" : "yes");
    return ui::splash_playing() ? 1 : 0;
  }
  if (!script.empty()) {
    int rc = run_script(script);
    return rc;
  }
  build_runtime("poweron");
  if (do_shots) {
    // A sample morning: two readings, one injection, a cool pocket.
    meter_test(118, false);
    advance(5000);
    std::string note;
    S.rt->hub().record_injection(note);
    advance(12000);
    shots();
    return 0;
  }

#ifdef __EMSCRIPTEN__
  return 0;  // the page drives the loop through the web_* functions below
#else
  if (SDL_Init(SDL_INIT_VIDEO) != 0) {
    fprintf(stderr, "SDL: %s\n", SDL_GetError());
    return 1;
  }
  int ww = static_cast<int>(W * S.zoom), wh = static_cast<int>(H * S.zoom);
  SDL_Window* win = SDL_CreateWindow("NexusAid hub simulator (H for help)", SDL_WINDOWPOS_CENTERED,
                                     SDL_WINDOWPOS_CENTERED, ww, wh, 0);
  SDL_Renderer* ren = SDL_CreateRenderer(win, -1, 0);
  SDL_Texture* tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGB565, SDL_TEXTUREACCESS_STREAMING, W, H);
  fputs(kHelp, stdout);
  using clk = std::chrono::steady_clock;
  auto last = clk::now();
  double carry = 0;
  bool run = true;
  while (run) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
      if (e.type == SDL_QUIT) run = false;
      if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT) S.mouse_down = true;
      if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT) S.mouse_down = false;
      if (e.type == SDL_MOUSEMOTION || e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP) {
        int x = e.type == SDL_MOUSEMOTION ? e.motion.x : e.button.x;
        int y = e.type == SDL_MOUSEMOTION ? e.motion.y : e.button.y;
        S.mx = static_cast<int>(x / S.zoom);
        S.my = static_cast<int>(y / S.zoom);
      }
      if (e.type == SDL_KEYDOWN) key(e.key.keysym.sym, (e.key.keysym.mod & KMOD_SHIFT) != 0);
    }
    auto now = clk::now();
    double dt = std::chrono::duration<double, std::milli>(now - last).count();
    last = now;
    carry += dt * S.speed;
    while (carry >= 50) {
      step_sim(50);
      carry -= 50;
    }
    lv_timer_handler();
    if (g_dirty) {
      g_dirty = false;
      SDL_UpdateTexture(tex, nullptr, g_fb, W * 2);
      SDL_RenderClear(ren);
      SDL_RenderCopy(ren, tex, nullptr, nullptr);
      int bl = sim::world().backlight;
      if (bl < cfg::kBacklightOnPct) {
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(ren, 0, 0, 0, static_cast<Uint8>(bl <= 0 ? 245 : (100 - bl) * 2));
        SDL_RenderFillRect(ren, nullptr);
      }
      SDL_RenderPresent(ren);
    }
    char title[160];
    snprintf(title, sizeof title, "NexusAid hub simulator | %s | %gx | pocket %.1f C | battery %.0f%%%s | meter BT %s | H for help",
             timeutil::iso(S.rt->hub().now()).c_str(), S.speed, w.env_c, w.battery_pct, w.charger ? " charging" : "",
             w.meter_on ? "on" : "off");
    SDL_SetWindowTitle(win, title);
    SDL_Delay(10);
  }
  SDL_Quit();
  return 0;
#endif
}

#ifdef __EMSCRIPTEN__
// ---------------------------------------------------------------- browser version
// The page (release/web or the artifact) draws g_fb on a canvas, sends touches
// and control lines, and plays the alarm beeps with the same patterns as the hub.
#include <emscripten/emscripten.h>

namespace {
double g_carry = 0;
size_t g_sound_seen = 0;
std::string g_out;
}  // namespace

extern "C" {
EMSCRIPTEN_KEEPALIVE void* web_fb() { return g_fb; }

EMSCRIPTEN_KEEPALIVE int web_frame(double dt_ms) {
  if (dt_ms > 250) dt_ms = 250;  // a background tab must not jump hours
  g_carry += dt_ms * S.speed;
  while (g_carry >= 50) {
    step_sim(50);
    g_carry -= 50;
  }
  lv_timer_handler();
  int d = g_dirty ? 1 : 0;
  g_dirty = false;
  return d;
}

EMSCRIPTEN_KEEPALIVE void web_touch(int x, int y, int down) {
  S.mx = x;
  S.my = y;
  S.mouse_down = down != 0;
}

EMSCRIPTEN_KEEPALIVE void web_cmd(const char* line) {
  exec_line(line, 0);
  g_dirty = true;
}

EMSCRIPTEN_KEEPALIVE void web_speed(double s) { S.speed = s; }

EMSCRIPTEN_KEEPALIVE int web_backlight() { return sim::world().backlight; }

// World and hub state as JSON for the control panel.
EMSCRIPTEN_KEEPALIVE const char* web_status() {
  sim::World& w = sim::world();
  char buf[512];
  std::string t = "off", alarms;
  bool on = S.rt != nullptr;
  if (on) {
    Hub& h = S.rt->hub();
    t = h.clock_valid() ? timeutil::iso(h.now()) : "clock not set";
    for (const auto& a : h.alarms().active()) {
      if (!alarms.empty()) alarms += ", ";
      alarms += a.c.id + (a.sounding ? " (sounding)" : "");
    }
  }
  snprintf(buf, sizeof buf,
           "{\"on\":%s,\"time\":\"%s\",\"speed\":%g,\"pocket\":%.1f,\"sensor\":%s,\"battery\":%.0f,"
           "\"charger\":%s,\"card\":%s,\"meter\":%s,\"backlight\":%d,\"alarms\":\"%s\"}",
           on ? "true" : "false", t.c_str(), S.speed, w.env_c, w.sht_present ? "true" : "false", w.battery_pct,
           w.charger ? "true" : "false", w.sd_present ? "true" : "false", w.meter_on ? "true" : "false", w.backlight,
           alarms.c_str());
  g_out = buf;
  return g_out.c_str();
}

// New alarm sounds since the last call, as the hub's beep steps (the
// real pitch is the buzzer's own; 2700 Hz stands in for it):
// "hz:ms,hz:ms;hz:ms,..." with one pattern per ';'.
EMSCRIPTEN_KEEPALIVE const char* web_sounds() {
  auto& v = sim::world().sounds;
  g_out.clear();
  for (; g_sound_seen < v.size(); ++g_sound_seen) {
    const std::string& n = v[g_sound_seen];
    AlarmLevel l = n == "high" ? AlarmLevel::High : n == "medium" ? AlarmLevel::Medium : AlarmLevel::Low;
    int cnt = 0;
    const BeepStep* p = sound::pattern(l, cnt);
    if (!g_out.empty()) g_out += ';';
    for (int i = 0; i < cnt; ++i) g_out += (i ? "," : "") + (p[i].on ? "2700" : "0") + ":" + std::to_string(p[i].ms);
  }
  return g_out.c_str();
}
}
#endif
