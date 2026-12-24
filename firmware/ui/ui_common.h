// Shared look and helpers for the 800 x 480 screens.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "lvgl.h"

namespace ui {

// Colours (taken from the 480 x 272 browser simulator).
namespace col {
constexpr uint32_t kBg = 0x0A1310;
constexpr uint32_t kBar = 0x050B08;
constexpr uint32_t kCard = 0x16231D;
constexpr uint32_t kCard2 = 0x1F2F28;
constexpr uint32_t kLine = 0x2A3C33;
constexpr uint32_t kText = 0xEEF6F1;
constexpr uint32_t kMuted = 0x93A89C;
constexpr uint32_t kDim = 0x4F6158;
constexpr uint32_t kOk = 0x2FD08A;
constexpr uint32_t kWarn = 0xFFB020;
constexpr uint32_t kBad = 0xFF5A5F;
constexpr uint32_t kInfo = 0x56A8FF;
constexpr uint32_t kAccent = 0x00C27A;
}  // namespace col

// Layout (pixels on the 800 x 480 panel; 1 mm is about 5.2 px on a 7" panel).
constexpr int kW = 800, kH = 480;
constexpr int kStatusH = 50;
constexpr int kNavH = 70;
constexpr int kBannerH = 78;
constexpr int kContentY = kStatusH;
constexpr int kContentH = kH - kStatusH - kNavH;  // 360
constexpr int kTouchMin = 56;                      // about 10.8 mm (R4.1.9)

enum class Tone { Ok, Warn, Bad, Info, Muted };
uint32_t tone_color(Tone t);

lv_obj_t* card(lv_obj_t* parent, int x, int y, int w, int h);
lv_obj_t* label(lv_obj_t* parent, const lv_font_t* f, uint32_t color, const char* text = "");
lv_obj_t* chip(lv_obj_t* parent);  // returns the chip; its label is child 0
void chip_set(lv_obj_t* chip, const std::string& text, Tone t);
lv_obj_t* button(lv_obj_t* parent, const char* text, int w, int h, bool primary = false,
                 const lv_font_t* f = nullptr);
void button_set_primary(lv_obj_t* b, bool on);
// Change-only versions for refresh(), which runs 4 times a second. LVGL
// redraws an object each time one of its styles is set, even to the same value.
void set_bg(lv_obj_t* o, uint32_t color);
void align(lv_obj_t* o, lv_align_t al, int x, int y);
// Beside `base`: al is LV_ALIGN_OUT_LEFT_MID, OUT_RIGHT_MID or OUT_RIGHT_BOTTOM.
void align_beside(lv_obj_t* o, lv_obj_t* base, lv_align_t al, int x, int y);
void button_set_text(lv_obj_t* b, const std::string& text);
lv_obj_t* lamp(lv_obj_t* parent, int size = 22);
void lamp_set(lv_obj_t* l, uint32_t color, bool filled);
// Only touches LVGL if the text changed (saves redraws).
void set_text(lv_obj_t* l, const std::string& s);
void set_color(lv_obj_t* l, uint32_t c);
void set_hidden(lv_obj_t* o, bool hidden);
void no_scroll(lv_obj_t* o);

// Object names for the simulator's scripts and tests ("home.record", ...).
void name(lv_obj_t* o, const std::string& id);
lv_obj_t* find(const std::string& id);
std::vector<std::string> names();

// Fonts.
const lv_font_t* f_big();    // 96 px bold digits
const lv_font_t* f_b30();    // 30 px bold
const lv_font_t* f_b22();    // 22 px bold
const lv_font_t* f_48();
const lv_font_t* f_32();
const lv_font_t* f_28();
const lv_font_t* f_24();
const lv_font_t* f_20();
const lv_font_t* f_16();

// A small time plot built from plain LVGL objects: band, dashed limit lines,
// line through points, dots, and x labels.
class TimePlot {
 public:
  struct Pt {
    int64_t t;
    float v;
    uint32_t color;
    bool hollow;
    bool joined;  // part of the line
  };
  void create(lv_obj_t* parent, int x, int y, int w, int h, bool axis);
  void set_range(int64_t t0, int64_t t1, float vmin, float vmax);
  void set_band(float lo, float hi, uint32_t color);
  void set_hlines(const std::vector<std::pair<float, uint32_t>>& lines);
  void set_points(const std::vector<Pt>& pts, uint32_t line_color, bool dots);
  void set_xlabels(const std::vector<std::string>& labels);

 private:
  int px(int64_t t) const;
  int py(float v) const;
  lv_obj_t* area_ = nullptr;
  lv_obj_t* band_ = nullptr;
  lv_obj_t* line_ = nullptr;
  std::vector<lv_point_precise_t> line_pts_;
  std::vector<lv_obj_t*> dots_;
  std::vector<lv_obj_t*> hl_;
  std::vector<lv_obj_t*> hl_lab_;
  std::vector<std::vector<lv_point_precise_t>> hl_pts_;
  std::vector<lv_obj_t*> xl_;
  int x0_ = 0, w_ = 0, h_ = 0, left_ = 0, bottom_ = 0;
  int64_t t0_ = 0, t1_ = 1;
  float v0_ = 0, v1_ = 1;
};

}  // namespace ui
