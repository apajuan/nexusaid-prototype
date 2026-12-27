// Shared look and helpers for the 800 x 480 screens.
//
// The look is "tonal tiles" (docs/GAPS.md, screen design): flat colours, a
// white panel with the menu on its left, tiles with small corners and fully
// round buttons. Colour repeats what the words say: green fine, amber needs
// attention, orange medium alarm, red high alarm, blue temperature, grey rest.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "fonts/nx_icons.h"
#include "lvgl.h"

extern "C" {
// Text: r regular, m medium, s semibold, then the size. i = icons.
LV_FONT_DECLARE(nx_r16) LV_FONT_DECLARE(nx_s16) LV_FONT_DECLARE(nx_r18) LV_FONT_DECLARE(nx_s18)
LV_FONT_DECLARE(nx_r20) LV_FONT_DECLARE(nx_s20) LV_FONT_DECLARE(nx_s22) LV_FONT_DECLARE(nx_s26)
LV_FONT_DECLARE(nx_s28) LV_FONT_DECLARE(nx_m32) LV_FONT_DECLARE(nx_m40) LV_FONT_DECLARE(nx_m48)
LV_FONT_DECLARE(nx_s52) LV_FONT_DECLARE(nx_m64) LV_FONT_DECLARE(nx_m88) LV_FONT_DECLARE(nx_m112)
LV_FONT_DECLARE(nx_i22) LV_FONT_DECLARE(nx_i24) LV_FONT_DECLARE(nx_i28) LV_FONT_DECLARE(nx_i34)
LV_FONT_DECLARE(nx_i48)
}

namespace ui {

// A background and the text colour that is readable on it.
struct Pal {
  uint32_t bg, fg;
  bool operator==(const Pal& o) const { return bg == o.bg && fg == o.fg; }
};

// The screen has 16-bit colour (5 bits red, 6 green, 5 blue). These values are
// picked so the light greys do not turn blue or green there.
namespace col {
constexpr uint32_t kBg = 0xEEF1F7;       // behind the menu
constexpr uint32_t kPanel = 0xFFFFFF;
constexpr uint32_t kText = 0x1F1F23;
constexpr uint32_t kMuted = 0x43474E;
constexpr uint32_t kDim = 0x62676F;
constexpr uint32_t kPrimary = 0x0B57A0;
constexpr uint32_t kSelBg = 0xC2E7FF;    // chosen menu item, icon circles
constexpr uint32_t kSelText = 0x0B4A6F;
constexpr uint32_t kOk = 0x2E7D32;
constexpr uint32_t kWarn = 0x8A4B00;     // amber text on white
constexpr uint32_t kMedium = 0xB4540A;   // orange text on white or grey
constexpr uint32_t kBad = 0xB3261E;
constexpr uint32_t kLine = 0xD3DAE8;
}  // namespace col

namespace pal {
constexpr Pal kGreen{0xD5EDCF, 0x0F3D17};
constexpr Pal kAmber{0xFFE3A8, 0x4A3000};
constexpr Pal kBlue{0xD6E6FB, 0x0A3561};
constexpr Pal kGrey{0xEEF1F7, 0x1F1F23};
constexpr Pal kOrange{0xFFA54F, 0x3A1C00};
constexpr Pal kLightOrange{0xFFD2A3, 0x3A1C00};
constexpr Pal kRed{0xB3261E, 0xFFFFFF};
constexpr Pal kLightRed{0xFBD5CF, 0x6B0F0A};
constexpr Pal kNotice{0xDFE3EF, 0x1F1F23};
}  // namespace pal

// Layout. The panel holds everything except the menu, and all x positions on a
// page count from its left edge (screen x = kNavW + x).
constexpr int kW = 800, kH = 480;
constexpr int kNavW = 100;
constexpr int kPanelW = kW - kNavW;
constexpr int kMargin = 24;
constexpr int kInnerW = kPanelW - 2 * kMargin;  // 652
constexpr int kTop = 64;                        // first tile
constexpr int kBannerY = 60, kBannerH = 88;
constexpr int kTopBanner = 160;                 // first tile under an alarm bar
constexpr int kBottom = 456;                    // last tile ends here
constexpr int kTouchMin = 56;                   // about 10.8 mm (R4.1.9)
constexpr int kRadius = 14;                     // tiles and rows
constexpr int kRadiusIn = 12;                   // rows inside a pop-up or a list
constexpr int kRadiusS = 8;                     // boxes inside those

// ---------------------------------------------------------------- building
// A plain box: no padding, border, scrolling or touch.
lv_obj_t* box(lv_obj_t* parent, int x, int y, int w, int h);
lv_obj_t* tile(lv_obj_t* parent, int x, int y, int w, int h, uint32_t color, int radius = kRadius);
lv_obj_t* label(lv_obj_t* parent, const lv_font_t* f, uint32_t color, const char* text = "");
// Text placed by its baseline. Left: x from the left edge. Right: x from the
// right edge. Center: x from the middle.
enum class At { Left, Right, Center };
lv_obj_t* text(lv_obj_t* parent, const lv_font_t* f, uint32_t color, int x, int baseline, const char* t = "",
               At at = At::Left);
void place(lv_obj_t* l, int x, int baseline);
// An icon (ui::icon::...) whose square has its top left corner at x, y.
lv_obj_t* icon_at(lv_obj_t* parent, const lv_font_t* f, uint32_t color, int x, int y, const char* ic);
// Wrapped text of a fixed width; first line sits on the baseline.
lv_obj_t* para(lv_obj_t* parent, const lv_font_t* f, uint32_t color, int x, int baseline, int w, const char* t,
               int line_h);

enum class Kind { Primary, Second, Amber, White, OnRed, OnOrange };
lv_obj_t* button(lv_obj_t* parent, const char* text, int x, int y, int w, int h, Kind k = Kind::Second,
                 const lv_font_t* f = &nx_s20);
void button_set_kind(lv_obj_t* b, Kind k);
void button_set_text(lv_obj_t* b, const std::string& text);

// Buttons joined into one white strip, for steps such as -1 h / +1 h.
struct Strip {
  lv_obj_t* root = nullptr;
  std::vector<lv_obj_t*> btn;
  void create(lv_obj_t* parent, int x, int y, int w_each, int h, const std::vector<const char*>& texts);
};

// One choice out of a joined group: round outer ends, the chosen one round.
struct Segment {
  enum class Pos { First, Middle, Last };
  lv_obj_t* btn = nullptr;
  lv_obj_t* round = nullptr;
  lv_obj_t* square = nullptr;
  lv_obj_t* line1 = nullptr;
  lv_obj_t* line2 = nullptr;  // may stay empty
  void create(lv_obj_t* parent, int x, int y, int w, int h, Pos pos, Pal off, const char* a, const char* b = nullptr);
  void resize(int y, int h, bool two_lines);
  void set(bool on);

 private:
  Pos pos_ = Pos::Middle;
  Pal off_{};
  int w_ = 0, h_ = 0;
  int8_t on_ = -1;
};

lv_obj_t* toggle(lv_obj_t* parent, int x, int y);
void toggle_set(lv_obj_t* sw, bool on);

// ---------------------------------------------------------------- change-only
// For refresh(), which runs 4 times a second. LVGL redraws an object each time
// one of its styles is set, even to the same value.
void set_text(lv_obj_t* l, const std::string& s);
void set_color(lv_obj_t* l, uint32_t c);
void set_font(lv_obj_t* l, const lv_font_t* f);
void set_bg(lv_obj_t* o, uint32_t color);
void set_hidden(lv_obj_t* o, bool hidden);
int text_width(lv_obj_t* l);
int text_width(const lv_font_t* f, const std::string& s);
void no_scroll(lv_obj_t* o);
void scroll_y(lv_obj_t* o);  // up and down only, with a thin bar

// Object names for the simulator's scripts and tests ("home.record", ...).
void name(lv_obj_t* o, const std::string& id);
lv_obj_t* find(const std::string& id);
std::vector<std::string> names();
const char* icon_name(const char* text);  // "okc" for icon::okc, "" if none

// The last 24 hours of something: band, limit lines with their value on the
// right, a line through the points, dots, and a ring on the newest point.
class TimePlot {
 public:
  struct Pt {
    int64_t t;
    float v;
    uint32_t color;
    bool hollow;
    bool joined;  // part of the line
  };
  void create(lv_obj_t* parent, int x, int y, int w, int h, uint32_t text_color, uint32_t line_color, int line_w);
  void set_range(int64_t now, float vmin, float vmax);
  void set_band(float lo, float hi, uint32_t color);
  void set_limits(const std::vector<std::pair<float, uint32_t>>& lines);
  void set_points(const std::vector<Pt>& pts, bool dots);

 private:
  int px(int64_t t) const;
  int py(float v) const;
  void set_hours();
  lv_obj_t* area_ = nullptr;
  lv_obj_t* band_ = nullptr;
  lv_obj_t* line_ = nullptr;
  lv_obj_t* ring_ = nullptr;
  std::vector<lv_point_precise_t> line_pts_;
  std::vector<lv_obj_t*> dots_, lim_, lim_lab_, hour_;
  int w_ = 0, h_ = 0;
  uint32_t text_ = 0, color_ = 0;
  int64_t now_ = 0;
  float v0_ = 0, v1_ = 1;
};

}  // namespace ui
