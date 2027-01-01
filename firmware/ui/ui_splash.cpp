// Opening animation, shown once at power-on (about 2.6 s).
//
// It sits on LVGL's top layer, over the home screen, so the hub underneath is
// already running: readings, temperature and alarm sounds work during it.
// It ends early on a tap, or as soon as a high or medium alarm is active, so
// it never hides an alarm banner.
//
// Timeline (ms):
//   0-900     ring draws itself round
//   250-850   blue disc grows in the ring, cross fades in
//   700-1300  "NexusAid" rises and fades in
//   1100-1500 "Diabetes care kit" fades in
//   900-2200  thin progress line fills
//   2300-2600 the pieces fade out, then the overlay is deleted
#include "ui_internal.h"

namespace ui {
namespace {

constexpr int kCx = kW / 2;
constexpr int kRingY = 164;   // centre of the ring, from the top
constexpr int kRing = 148;    // ring diameter
constexpr int kDisc = 108;    // disc diameter when grown
constexpr uint32_t kTotalMs = 2600;
constexpr uint32_t kFadeOutAt = 2300;

struct Splash {
  lv_obj_t* ov = nullptr;
  lv_obj_t* ring = nullptr;
  lv_obj_t* disc = nullptr;
  lv_obj_t* bar_h = nullptr;
  lv_obj_t* bar_v = nullptr;
  lv_obj_t* title = nullptr;
  lv_obj_t* tag = nullptr;
  lv_obj_t* line = nullptr;
  lv_timer_t* watch = nullptr;
  bool ending = false;
} S;

int32_t clamp01k(int32_t v) { return v < 0 ? 0 : (v > 1024 ? 1024 : v); }

// Progress (0..1024) of a step from a to b, with ease-out.
int32_t step(uint32_t t, uint32_t a, uint32_t b) {
  if (t <= a) return 0;
  if (t >= b) return 1024;
  int32_t x = static_cast<int32_t>((t - a) * 1024 / (b - a));
  // ease-out cubic: 1 - (1 - x)^3
  int64_t inv = 1024 - x;
  return clamp01k(static_cast<int32_t>(1024 - inv * inv * inv / (1024 * 1024)));
}

// Ease-out with a small overshoot, for the disc.
int32_t step_back(uint32_t t, uint32_t a, uint32_t b) {
  if (t <= a) return 0;
  if (t >= b) return 1024;
  double x = static_cast<double>(t - a) / (b - a) - 1.0;
  const double c = 1.7;
  double y = 1.0 + (c + 1.0) * x * x * x + c * x * x;
  return static_cast<int32_t>(y * 1024);
}

lv_opa_t opa_of(int32_t p) { return static_cast<lv_opa_t>(clamp01k(p) * 255 / 1024); }

// Each frame only touches what changed. Setting a style, even to the same
// value, makes LVGL redraw that object, and a redraw of the full-screen
// overlay every frame is what made the first version stutter on the board.
struct Last {
  int32_t ring = -1, disc = -1, title = -1, tag = -1, line = -1, fade = -1;
  lv_opa_t cross = 1;
} L;

void destroy() {
  L = Last{};
  if (S.watch) lv_timer_delete(S.watch);
  if (S.ov) lv_obj_delete(S.ov);
  S = Splash{};
}

void set_opa_tree(lv_opa_t o) {
  // Fade the pieces, never the overlay itself (that would redraw 800 x 480).
  for (lv_obj_t* x : {S.ring, S.disc, S.bar_h, S.bar_v, S.title, S.tag, lv_obj_get_parent(S.line)})
    lv_obj_set_style_opa(x, o, 0);
}

void frame(int32_t t_ms) {
  const uint32_t t = static_cast<uint32_t>(t_ms);
  // Ring: whole degrees only.
  int32_t r = step(t, 0, 900) * 360 / 1024;
  if (r != L.ring) {
    L.ring = r;
    lv_arc_set_angles(S.ring, 0, static_cast<lv_value_precise_t>(r));
    lv_arc_set_rotation(S.ring, 270 + (360 - r) / 4);
  }
  // Disc and cross.
  int32_t size = step_back(t, 250, 850) * kDisc / 1024;
  if (size < 1) size = 1;
  if (size != L.disc) {
    L.disc = size;
    lv_obj_set_size(S.disc, size, size);
    lv_obj_align(S.disc, LV_ALIGN_TOP_MID, 0, kRingY - size / 2);
  }
  lv_opa_t cross = opa_of(step(t, 550, 900));
  if (cross != L.cross) {
    L.cross = cross;
    lv_obj_set_style_opa(S.bar_h, cross, 0);
    lv_obj_set_style_opa(S.bar_v, cross, 0);
  }
  // Title rises 24 px while it fades in.
  int32_t ti = step(t, 700, 1300) / 16;  // 0..64 steps
  if (ti != L.title) {
    L.title = ti;
    lv_obj_set_style_opa(S.title, opa_of(ti * 16), 0);
    place(S.title, 0, 309 + (64 - ti) * 24 / 64);
  }
  int32_t tg = step(t, 1100, 1500) / 32;
  if (tg != L.tag) {
    L.tag = tg;
    lv_obj_set_style_opa(S.tag, opa_of(tg * 32), 0);
  }
  int32_t w = 1 + step(t, 900, 2200) * 219 / 1024;
  if (w != L.line) {
    L.line = w;
    lv_obj_set_width(S.line, w);
  }
  // Fade the pieces out at the end; the plain background stays until the
  // overlay is deleted, which is one full redraw into the home screen.
  int32_t f = step(t, kFadeOutAt, kTotalMs) / 32;
  if (f != L.fade && f > 0) {
    L.fade = f;
    set_opa_tree(static_cast<lv_opa_t>(255 - opa_of(f * 32)));
  }
}

void anim_exec(void*, int32_t v) {
  if (S.ov) frame(v);
}

void anim_done(lv_anim_t*) {
  destroy();
  maybe_setup_prompt();  // "Set the time first", if the clock was lost
}

void fade_out_now() {
  if (!S.ov || S.ending) return;
  S.ending = true;
  lv_anim_delete(&S, anim_exec);
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, &S);
  lv_anim_set_exec_cb(&a, [](void*, int32_t v) {
    if (S.ov) set_opa_tree(static_cast<lv_opa_t>(v));
  });
  lv_anim_set_values(&a, 255, 0);
  lv_anim_set_duration(&a, 150);
  lv_anim_set_completed_cb(&a, anim_done);
  lv_anim_start(&a);
}

bool urgent_alarm() {
  Hub* h = ctx().hub;
  if (!h) return false;
  const ActiveAlarm* top = h->alarms().top();
  return top && (top->c.level == AlarmLevel::High || top->c.level == AlarmLevel::Medium);
}

}  // namespace

void play_splash() {
  if (S.ov) return;
  if (urgent_alarm()) return;  // never cover an alarm (no prompt either then)
  S.ov = tile(lv_layer_top(), 0, 0, kW, kH, col::kPanel, 0);
  lv_obj_add_flag(S.ov, LV_OBJ_FLAG_CLICKABLE);  // a tap ends it
  lv_obj_add_event_cb(S.ov, [](lv_event_t*) { fade_out_now(); }, LV_EVENT_CLICKED, nullptr);
  name(S.ov, "splash");

  // Faint full circle behind the ring, so the ring has a track to draw on.
  S.ring = lv_arc_create(S.ov);
  lv_obj_remove_flag(S.ring, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_remove_style(S.ring, nullptr, LV_PART_KNOB);
  lv_obj_set_size(S.ring, kRing, kRing);
  lv_obj_align(S.ring, LV_ALIGN_TOP_MID, 0, kRingY - kRing / 2);
  lv_arc_set_bg_angles(S.ring, 0, 360);
  lv_obj_set_style_arc_color(S.ring, lv_color_hex(0xEEF1F8), LV_PART_MAIN);
  lv_obj_set_style_arc_width(S.ring, 8, LV_PART_MAIN);
  lv_obj_set_style_arc_color(S.ring, lv_color_hex(col::kSelBg), LV_PART_INDICATOR);
  lv_obj_set_style_arc_width(S.ring, 8, LV_PART_INDICATOR);
  lv_obj_set_style_arc_rounded(S.ring, true, LV_PART_INDICATOR);

  S.disc = tile(S.ov, 0, 0, 1, 1, col::kPrimary, LV_RADIUS_CIRCLE);
  // A plain medical cross on the disc.
  S.bar_h = tile(S.ov, kCx - 34, kRingY - 7, 68, 15, 0xFFFFFF, LV_RADIUS_CIRCLE);
  S.bar_v = tile(S.ov, kCx - 7, kRingY - 34, 15, 68, 0xFFFFFF, LV_RADIUS_CIRCLE);

  S.title = text(S.ov, &nx_s52, col::kText, 0, 309, "NexusAid", At::Center);
  S.tag = text(S.ov, &nx_r20, col::kMuted, 0, 346, "Diabetes care kit", At::Center);
  lv_obj_t* track = tile(S.ov, kCx - 110, 385, 220, 6, 0xE4E9F2, 3);
  S.line = tile(track, 0, 0, 1, 6, col::kPrimary, 3);

  frame(0);

  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, &S);
  lv_anim_set_exec_cb(&a, anim_exec);
  lv_anim_set_values(&a, 0, kTotalMs);
  lv_anim_set_duration(&a, kTotalMs);
  lv_anim_set_path_cb(&a, lv_anim_path_linear);
  lv_anim_set_completed_cb(&a, anim_done);
  lv_anim_start(&a);

  // Cut it short if an urgent alarm comes up while it plays.
  S.watch = lv_timer_create([](lv_timer_t*) {
    if (urgent_alarm()) fade_out_now();
  }, 100, nullptr);
}

bool splash_playing() { return S.ov != nullptr; }

void end_splash() {
  lv_anim_delete(&S, nullptr);
  destroy();
}

}  // namespace ui
