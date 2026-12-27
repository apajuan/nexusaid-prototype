#include "ui_common.h"

#include <cstring>
#include <map>

#include "timeutil.h"

namespace ui {

namespace {
std::map<std::string, lv_obj_t*>& registry() {
  static std::map<std::string, lv_obj_t*> r;
  return r;
}
void forget_cb(lv_event_t* e) {
  lv_obj_t* o = static_cast<lv_obj_t*>(lv_event_get_target(e));
  for (auto it = registry().begin(); it != registry().end();) {
    if (it->second == o)
      it = registry().erase(it);
    else
      ++it;
  }
}

Pal kind_pal(Kind k) {
  switch (k) {
    case Kind::Primary: return {col::kPrimary, 0xFFFFFF};
    case Kind::Amber: return {0xFFC23D, 0x3B2600};
    case Kind::White: return {0xFFFFFF, col::kText};
    case Kind::OnRed: return {0xFFFFFF, 0x8C1D18};
    case Kind::OnOrange: return {0xFFFFFF, 0x3A1C00};
    default: return {0xD6DFEF, 0x12304F};
  }
}

// The same colour while a finger is on it.
lv_color_t pressed(uint32_t c) { return lv_color_darken(lv_color_hex(c), 40); }
}  // namespace

// ---------------------------------------------------------------- building

void no_scroll(lv_obj_t* o) {
  lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scrollbar_mode(o, LV_SCROLLBAR_MODE_OFF);
}

void scroll_y(lv_obj_t* o) {
  lv_obj_add_flag(o, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_scroll_dir(o, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(o, LV_SCROLLBAR_MODE_ACTIVE);
  lv_obj_set_style_width(o, 4, LV_PART_SCROLLBAR);
  lv_obj_set_style_radius(o, 2, LV_PART_SCROLLBAR);
  lv_obj_set_style_bg_color(o, lv_color_hex(0x8A93A3), LV_PART_SCROLLBAR);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, LV_PART_SCROLLBAR);
}

lv_obj_t* box(lv_obj_t* parent, int x, int y, int w, int h) {
  lv_obj_t* o = lv_obj_create(parent);
  lv_obj_set_pos(o, x, y);
  lv_obj_set_size(o, w, h);
  no_scroll(o);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
  return o;
}

lv_obj_t* tile(lv_obj_t* parent, int x, int y, int w, int h, uint32_t color, int radius) {
  lv_obj_t* o = box(parent, x, y, w, h);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(o, lv_color_hex(color), 0);
  lv_obj_set_style_radius(o, radius, 0);
  return o;
}

lv_obj_t* label(lv_obj_t* parent, const lv_font_t* f, uint32_t color, const char* text) {
  lv_obj_t* l = lv_label_create(parent);
  lv_obj_set_style_text_font(l, f, 0);
  lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
  lv_label_set_text(l, text);
  return l;
}

void place(lv_obj_t* l, int x, int baseline) {
  const lv_font_t* f = lv_obj_get_style_text_font(l, LV_PART_MAIN);
  lv_obj_set_pos(l, x, baseline - (f->line_height - f->base_line));
}

lv_obj_t* text(lv_obj_t* parent, const lv_font_t* f, uint32_t color, int x, int baseline, const char* t, At at) {
  lv_obj_t* l = label(parent, f, color, t);
  if (at == At::Right) {
    lv_obj_set_style_align(l, LV_ALIGN_TOP_RIGHT, 0);
    x = -x;
  } else if (at == At::Center) {
    lv_obj_set_style_align(l, LV_ALIGN_TOP_MID, 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
  }
  place(l, x, baseline);
  return l;
}

lv_obj_t* icon_at(lv_obj_t* parent, const lv_font_t* f, uint32_t color, int x, int y, const char* ic) {
  const int size = f == &nx_i22 ? 22 : f == &nx_i24 ? 24 : f == &nx_i28 ? 28 : f == &nx_i34 ? 34 : 48;
  return text(parent, f, color, x, y + size, ic);
}

lv_obj_t* para(lv_obj_t* parent, const lv_font_t* f, uint32_t color, int x, int baseline, int w, const char* t,
               int line_h) {
  lv_obj_t* l = text(parent, f, color, x, baseline, t);
  lv_obj_set_width(l, w);
  lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
  lv_obj_set_style_text_line_space(l, line_h - f->line_height, 0);
  return l;
}

lv_obj_t* button(lv_obj_t* parent, const char* t, int x, int y, int w, int h, Kind k, const lv_font_t* f) {
  lv_obj_t* b = tile(parent, x, y, w, h, 0, LV_RADIUS_CIRCLE);
  lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_t* l = label(b, f, 0, t);
  lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_center(l);
  button_set_kind(b, k);
  lv_obj_set_ext_click_area(b, 4);
  return b;
}

void button_set_kind(lv_obj_t* b, Kind k) {
  const Pal p = kind_pal(k);
  lv_obj_t* l = lv_obj_get_child(b, 0);
  lv_style_value_t v;
  if (lv_obj_get_local_style_prop(l, LV_STYLE_TEXT_COLOR, &v, 0) == LV_STYLE_RES_FOUND &&
      lv_color_eq(v.color, lv_color_hex(p.fg)) &&
      lv_obj_get_local_style_prop(b, LV_STYLE_BG_COLOR, &v, 0) == LV_STYLE_RES_FOUND &&
      lv_color_eq(v.color, lv_color_hex(p.bg)))
    return;  // compared with the normal state, also while a finger holds the button
  lv_obj_set_style_bg_color(b, lv_color_hex(p.bg), 0);
  lv_obj_set_style_bg_color(b, pressed(p.bg), LV_STATE_PRESSED);
  lv_obj_set_style_text_color(l, lv_color_hex(p.fg), 0);
}

void button_set_text(lv_obj_t* b, const std::string& t) { set_text(lv_obj_get_child(b, 0), t); }

void Strip::create(lv_obj_t* parent, int x, int y, int w, int h, const std::vector<const char*>& texts) {
  root = tile(parent, x, y, w * static_cast<int>(texts.size()), h, 0xFFFFFF, kRadiusS);
  for (size_t i = 0; i < texts.size(); ++i) {
    const int bx = static_cast<int>(i) * w;
    lv_obj_t* b = box(root, bx, 0, w, h);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_radius(b, kRadiusS, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(col::kSelBg), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_STATE_PRESSED);
    lv_obj_center(label(b, &nx_s20, col::kSelText, texts[i]));
    btn.push_back(b);
    if (i) tile(root, bx, 0, 1, h, col::kLine, 0);
  }
}

void Segment::create(lv_obj_t* parent, int x, int y, int w, int h, Pos pos, Pal off, const char* a, const char* b) {
  pos_ = pos;
  off_ = off;
  w_ = w;
  btn = box(parent, x, y, w, h);
  lv_obj_add_flag(btn, LV_OBJ_FLAG_CLICKABLE);
  // LVGL has one radius for all four corners. A round shape with a square one
  // over its inner part gives round outer and small inner corners.
  round = tile(btn, 0, 0, w, h, off.bg, LV_RADIUS_CIRCLE);
  square = tile(btn, 0, 0, w, h, off.bg, kRadiusS);
  line1 = text(btn, b ? &nx_s22 : &nx_s20, off.fg, 0, 0, a, At::Center);
  line2 = text(btn, &nx_r18, off.fg, 0, 0, b ? b : "", At::Center);
  resize(y, h, b != nullptr);
  set(false);
}

void Segment::resize(int y, int h, bool two_lines) {
  h_ = h;
  lv_obj_set_y(btn, y);
  lv_obj_set_height(btn, h);
  lv_obj_set_height(round, h);
  lv_obj_set_height(square, h);
  const int in = h / 2;
  lv_obj_set_x(square, pos_ == Pos::First ? in : 0);
  lv_obj_set_width(square, pos_ == Pos::Middle ? w_ : w_ - in);
  set_hidden(line2, !two_lines);
  place(line1, 0, two_lines ? h / 2 - 5 : h / 2 + 7);
  place(line2, 0, h / 2 + 18);
}

void Segment::set(bool on) {
  if (on_ == static_cast<int8_t>(on)) return;
  on_ = on;
  const Pal p = on ? Pal{col::kPrimary, 0xFFFFFF} : off_;
  set_bg(round, p.bg);
  set_color(line1, p.fg);
  set_color(line2, p.fg);
  set_hidden(square, on);
  set_hidden(round, !on && pos_ == Pos::Middle);
}

lv_obj_t* toggle(lv_obj_t* parent, int x, int y) {
  lv_obj_t* s = lv_switch_create(parent);
  lv_obj_set_pos(s, x, y);
  lv_obj_set_size(s, 64, 36);
  for (lv_part_t part : {LV_PART_MAIN, LV_PART_INDICATOR, LV_PART_KNOB}) {
    lv_obj_set_style_radius(s, LV_RADIUS_CIRCLE, part);
    lv_obj_set_style_bg_opa(s, LV_OPA_COVER, part);
  }
  lv_obj_set_style_bg_color(s, lv_color_hex(0x8A93A3), LV_PART_MAIN);
  lv_obj_set_style_bg_color(s, lv_color_hex(0x8A93A3), LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(s, lv_color_hex(col::kPrimary),
                            static_cast<lv_style_selector_t>(LV_PART_INDICATOR) | LV_STATE_CHECKED);
  lv_obj_set_style_bg_color(s, lv_color_hex(0xFFFFFF), LV_PART_KNOB);
  lv_obj_set_style_pad_all(s, -4, LV_PART_KNOB);
  lv_obj_set_ext_click_area(s, 14);
  return s;
}

void toggle_set(lv_obj_t* s, bool on) {
  if (lv_obj_has_state(s, LV_STATE_CHECKED) == on) return;
  if (on)
    lv_obj_add_state(s, LV_STATE_CHECKED);
  else
    lv_obj_remove_state(s, LV_STATE_CHECKED);
}

// ---------------------------------------------------------------- change-only

void set_bg(lv_obj_t* o, uint32_t c) {
  lv_style_value_t v;
  if (lv_obj_get_local_style_prop(o, LV_STYLE_BG_COLOR, &v, 0) == LV_STYLE_RES_FOUND &&
      lv_color_eq(v.color, lv_color_hex(c)))
    return;
  lv_obj_set_style_bg_color(o, lv_color_hex(c), 0);
}

void set_text(lv_obj_t* l, const std::string& s) {
  const char* cur = lv_label_get_text(l);
  if (cur && s == cur) return;
  lv_label_set_text(l, s.c_str());
}

void set_color(lv_obj_t* l, uint32_t c) {
  if (lv_color_to_u32(lv_obj_get_style_text_color(l, LV_PART_MAIN)) == lv_color_to_u32(lv_color_hex(c))) return;
  lv_obj_set_style_text_color(l, lv_color_hex(c), 0);
}

void set_font(lv_obj_t* l, const lv_font_t* f) {
  if (lv_obj_get_style_text_font(l, LV_PART_MAIN) != f) lv_obj_set_style_text_font(l, f, 0);
}

void set_hidden(lv_obj_t* o, bool h) {
  if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN) == h) return;
  if (h)
    lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
  else
    lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
}

int text_width(lv_obj_t* l) {
  lv_point_t p;
  lv_text_get_size(&p, lv_label_get_text(l), lv_obj_get_style_text_font(l, LV_PART_MAIN),
                   lv_obj_get_style_text_letter_space(l, LV_PART_MAIN), 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
  return p.x;
}

int text_width(const lv_font_t* f, const std::string& s) {
  lv_point_t p;
  lv_text_get_size(&p, s.c_str(), f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
  return p.x;
}

void name(lv_obj_t* o, const std::string& id) {
  registry()[id] = o;
  lv_obj_remove_event_cb(o, forget_cb);  // an object can get a second name
  lv_obj_add_event_cb(o, forget_cb, LV_EVENT_DELETE, nullptr);
}

lv_obj_t* find(const std::string& id) {
  auto it = registry().find(id);
  return it == registry().end() ? nullptr : it->second;
}

std::vector<std::string> names() {
  std::vector<std::string> v;
  for (auto& kv : registry()) v.push_back(kv.first);
  return v;
}

const char* icon_name(const char* t) {
#define X(n, s) \
  if (!strcmp(t, s)) return #n;
  NX_ICONS(X)
#undef X
  return "";
}

// ---------------------------------------------------------------- TimePlot

namespace {
constexpr int kPlotL = 4, kPlotR = 46, kPlotT = 10, kPlotB = 30;
}

void TimePlot::create(lv_obj_t* parent, int x, int y, int w, int h, uint32_t text_color, uint32_t line_color,
                      int line_w) {
  if (area_) {  // again, at a new size
    lv_obj_delete(area_);
    dots_.clear();
    lim_.clear();
    lim_lab_.clear();
    hour_.clear();
    line_pts_.clear();
  }
  text_ = text_color;
  color_ = line_color;
  w_ = w - kPlotL - kPlotR;
  h_ = h - kPlotT - kPlotB;
  area_ = box(parent, x, y, w, h);
  band_ = tile(area_, kPlotL, 0, w_, 0, 0, 0);
  // Three round hours fit between the edges, four when one is near an edge.
  for (int i = 0; i < 4; ++i) hour_.push_back(text(area_, &nx_r16, text_color, 0, h - 6));
  text(area_, &nx_s16, text_color, kPlotR, h - 6, "Now", At::Right);
  line_ = lv_line_create(area_);
  lv_obj_set_style_line_width(line_, line_w, 0);
  lv_obj_set_style_line_rounded(line_, true, 0);
  lv_obj_set_style_line_color(line_, lv_color_hex(line_w > 2 ? line_color : 0x9DB4D0), 0);
  ring_ = tile(area_, 0, 0, 18, 18, 0xFFFFFF, LV_RADIUS_CIRCLE);
  lv_obj_set_style_border_width(ring_, 4, 0);
  set_hidden(ring_, true);
}

void TimePlot::set_range(int64_t now, float v0, float v1) {
  now_ = now;
  v0_ = v0;
  v1_ = v1 > v0 ? v1 : v0 + 1;
  set_hours();
}

int TimePlot::px(int64_t t) const {
  const int64_t t0 = now_ - kDay;
  if (t < t0) t = t0;
  if (t > now_) t = now_;
  return kPlotL + static_cast<int>((t - t0) * w_ / kDay);
}

int TimePlot::py(float v) const {
  if (v < v0_) v = v0_;
  if (v > v1_) v = v1_;
  return kPlotT + static_cast<int>((v1_ - v) * h_ / (v1_ - v0_));
}

void TimePlot::set_hours() {
  size_t n = 0;
  for (int64_t t = timeutil::day_start(now_ - kDay); t <= now_ && n < hour_.size(); t += 6 * kHour) {
    // Keep clear of the left edge and of "Now" on the right.
    if (now_ - t > kDay * 15 / 16 || now_ - t < kDay * 3 / 20) continue;
    const int h = timeutil::minute_of_day(t) / 60;
    lv_obj_t* l = hour_[n++];
    set_text(l, std::to_string(h % 12 ? h % 12 : 12) + (h < 12 ? " AM" : " PM"));
    lv_obj_set_x(l, px(t) - text_width(l) / 2);
    set_hidden(l, false);
  }
  for (; n < hour_.size(); ++n) set_hidden(hour_[n], true);
}

void TimePlot::set_band(float lo, float hi, uint32_t color) {
  set_bg(band_, color);
  lv_obj_set_y(band_, py(hi));
  lv_obj_set_height(band_, py(lo) - py(hi));
}

void TimePlot::set_limits(const std::vector<std::pair<float, uint32_t>>& lines) {
  while (lim_.size() < lines.size()) {
    lim_.push_back(tile(area_, kPlotL, 0, w_, 2, 0, 0));
    lv_obj_move_to_index(lim_.back(), 1);  // under the line and the dots
    lim_lab_.push_back(text(area_, &nx_r16, text_, kPlotL + w_ + 11, 0));
  }
  int last_y = -100;
  for (size_t i = 0; i < lim_.size(); ++i) {
    const bool on = i < lines.size();
    set_hidden(lim_[i], !on);
    set_hidden(lim_lab_[i], !on);
    if (!on) continue;
    const int y = py(lines[i].first);
    lv_obj_set_y(lim_[i], y - 1);
    set_bg(lim_[i], lines[i].second);
    set_text(lim_lab_[i], std::to_string(static_cast<int>(lines[i].first)));
    place(lim_lab_[i], kPlotL + w_ + 11, y + 6);
    // Two limits can be close or equal (high alarm at 180): one label then.
    if (i && y > last_y - 16 && y < last_y + 16) set_hidden(lim_lab_[i], true);
    last_y = y;
  }
}

void TimePlot::set_points(const std::vector<Pt>& pts, bool dots) {
  line_pts_.clear();
  const Pt* last = nullptr;
  for (const auto& p : pts)
    if (p.joined) {
      line_pts_.push_back({static_cast<lv_value_precise_t>(px(p.t)), static_cast<lv_value_precise_t>(py(p.v))});
      last = &p;
    }
  lv_line_set_points(line_, line_pts_.data(), static_cast<uint32_t>(line_pts_.size()));
  size_t n = 0;
  if (dots)
    for (const auto& p : pts) {
      if (&p == last) continue;
      if (n == dots_.size()) dots_.push_back(tile(area_, 0, 0, 11, 11, 0, LV_RADIUS_CIRCLE));
      lv_obj_t* d = dots_[n++];
      set_hidden(d, false);
      lv_obj_set_pos(d, px(p.t) - 5, py(p.v) - 5);
      lv_obj_set_style_border_color(d, lv_color_hex(p.color), 0);
      lv_obj_set_style_border_width(d, p.hollow ? 2 : 0, 0);
      set_bg(d, p.hollow ? 0xFFFFFF : p.color);
    }
  for (; n < dots_.size(); ++n) set_hidden(dots_[n], true);
  set_hidden(ring_, last == nullptr);
  if (last) {
    lv_obj_set_pos(ring_, px(last->t) - 9, py(last->v) - 9);
    lv_obj_set_style_border_color(ring_, lv_color_hex(last->color), 0);
    lv_obj_move_foreground(ring_);
  }
}

}  // namespace ui
