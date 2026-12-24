#include "ui_common.h"

#include <cstring>
#include <map>

extern "C" {
extern const lv_font_t nx_font_big;
extern const lv_font_t nx_font_bold30;
extern const lv_font_t nx_font_bold22;
}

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
}  // namespace

const lv_font_t* f_big() { return &nx_font_big; }
const lv_font_t* f_b30() { return &nx_font_bold30; }
const lv_font_t* f_b22() { return &nx_font_bold22; }
const lv_font_t* f_48() { return &lv_font_montserrat_48; }
const lv_font_t* f_32() { return &lv_font_montserrat_32; }
const lv_font_t* f_28() { return &lv_font_montserrat_28; }
const lv_font_t* f_24() { return &lv_font_montserrat_24; }
const lv_font_t* f_20() { return &lv_font_montserrat_20; }
const lv_font_t* f_16() { return &lv_font_montserrat_16; }

uint32_t tone_color(Tone t) {
  switch (t) {
    case Tone::Ok: return col::kOk;
    case Tone::Warn: return col::kWarn;
    case Tone::Bad: return col::kBad;
    case Tone::Info: return col::kInfo;
    default: return col::kMuted;
  }
}

void no_scroll(lv_obj_t* o) {
  lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scrollbar_mode(o, LV_SCROLLBAR_MODE_OFF);
}

lv_obj_t* card(lv_obj_t* parent, int x, int y, int w, int h) {
  lv_obj_t* c = lv_obj_create(parent);
  lv_obj_set_pos(c, x, y);
  lv_obj_set_size(c, w, h);
  lv_obj_set_style_bg_color(c, lv_color_hex(col::kCard), 0);
  lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(c, 0, 0);
  lv_obj_set_style_radius(c, 14, 0);
  lv_obj_set_style_pad_all(c, 12, 0);
  no_scroll(c);
  return c;
}

lv_obj_t* label(lv_obj_t* parent, const lv_font_t* f, uint32_t color, const char* text) {
  lv_obj_t* l = lv_label_create(parent);
  lv_obj_set_style_text_font(l, f, 0);
  lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
  lv_label_set_text(l, text);
  return l;
}

lv_obj_t* chip(lv_obj_t* parent) {
  lv_obj_t* c = lv_obj_create(parent);
  lv_obj_set_size(c, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_style_radius(c, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_border_width(c, 0, 0);
  lv_obj_set_style_pad_hor(c, 12, 0);
  lv_obj_set_style_pad_ver(c, 4, 0);
  lv_obj_set_style_bg_opa(c, LV_OPA_30, 0);
  no_scroll(c);
  lv_obj_t* l = label(c, f_b22(), col::kText, "");
  (void)l;
  return c;
}

void chip_set(lv_obj_t* c, const std::string& text, Tone t) {
  uint32_t k = tone_color(t);
  set_bg(c, k);
  lv_obj_t* l = lv_obj_get_child(c, 0);
  set_text(l, text);
  set_color(l, k);
}

lv_obj_t* button(lv_obj_t* parent, const char* text, int w, int h, bool primary, const lv_font_t* f) {
  lv_obj_t* b = lv_button_create(parent);
  lv_obj_set_size(b, w, h);
  lv_obj_set_style_radius(b, 12, 0);
  lv_obj_set_style_shadow_width(b, 0, 0);
  lv_obj_set_style_border_width(b, 0, 0);
  button_set_primary(b, primary);
  lv_obj_t* l = label(b, f ? f : f_b22(), col::kText, text);
  lv_obj_center(l);
  lv_obj_set_ext_click_area(b, 4);
  return b;
}

void button_set_primary(lv_obj_t* b, bool on) {
  const uint32_t want = on ? col::kAccent : col::kCard2;
  lv_style_value_t v;
  if (lv_obj_get_local_style_prop(b, LV_STYLE_BG_COLOR, &v, 0) == LV_STYLE_RES_FOUND &&
      lv_color_eq(v.color, lv_color_hex(want)))
    return;  // compared with the normal state, also while a finger holds the button
  lv_obj_set_style_bg_color(b, lv_color_hex(want), 0);
  lv_obj_set_style_bg_color(b, lv_color_hex(on ? 0x009E63 : col::kLine), LV_STATE_PRESSED);
}

void set_bg(lv_obj_t* o, uint32_t c) {
  lv_style_value_t v;
  if (lv_obj_get_local_style_prop(o, LV_STYLE_BG_COLOR, &v, 0) == LV_STYLE_RES_FOUND &&
      lv_color_eq(v.color, lv_color_hex(c)))
    return;
  lv_obj_set_style_bg_color(o, lv_color_hex(c), 0);
}

void align(lv_obj_t* o, lv_align_t al, int x, int y) {
  if (lv_obj_get_style_align(o, LV_PART_MAIN) != al) lv_obj_set_style_align(o, al, 0);
  lv_obj_set_pos(o, x, y);  // LVGL itself skips this if nothing changed
}

void align_beside(lv_obj_t* o, lv_obj_t* base, lv_align_t al, int x, int y) {
  lv_obj_update_layout(o);
  lv_area_t a, b;
  lv_obj_get_coords(o, &a);
  lv_obj_get_coords(base, &b);
  const int left = al == LV_ALIGN_OUT_LEFT_MID ? b.x1 - lv_obj_get_width(o) : b.x1 + lv_obj_get_width(base);
  const int top = al == LV_ALIGN_OUT_RIGHT_BOTTOM ? b.y1 + lv_obj_get_height(base) - lv_obj_get_height(o)
                                                  : b.y1 + lv_obj_get_height(base) / 2 - lv_obj_get_height(o) / 2;
  if (a.x1 == left + x && a.y1 == top + y) return;
  lv_obj_align_to(o, base, al, x, y);
}

void button_set_text(lv_obj_t* b, const std::string& text) { set_text(lv_obj_get_child(b, 0), text); }

lv_obj_t* lamp(lv_obj_t* parent, int size) {
  lv_obj_t* l = lv_obj_create(parent);
  lv_obj_set_size(l, size, size);
  lv_obj_set_style_radius(l, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_border_width(l, 3, 0);
  lv_obj_set_style_pad_all(l, 0, 0);
  no_scroll(l);
  lamp_set(l, col::kDim, false);
  return l;
}

void lamp_set(lv_obj_t* l, uint32_t c, bool filled) {
  // User data holds what the lamp shows now (24-bit colour, filled, set).
  const uintptr_t state = (static_cast<uintptr_t>(c) & 0xFFFFFF) | (filled ? 1u << 24 : 0) | (1u << 25);
  if (reinterpret_cast<uintptr_t>(lv_obj_get_user_data(l)) == state) return;
  lv_obj_set_user_data(l, reinterpret_cast<void*>(state));
  lv_obj_set_style_border_color(l, lv_color_hex(c), 0);
  lv_obj_set_style_bg_color(l, lv_color_hex(c), 0);
  lv_obj_set_style_bg_opa(l, filled ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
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

void set_hidden(lv_obj_t* o, bool h) {
  if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN) == h) return;
  if (h)
    lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
  else
    lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
}

void name(lv_obj_t* o, const std::string& id) {
  registry()[id] = o;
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

// ---------------------------------------------------------------- TimePlot

void TimePlot::create(lv_obj_t* parent, int x, int y, int w, int h, bool axis) {
  if (area_) {  // re-create at a new size
    lv_obj_delete(area_);
    dots_.clear();
    hl_.clear();
    hl_lab_.clear();
    hl_pts_.clear();
    xl_.clear();
    line_pts_.clear();
  }
  area_ = lv_obj_create(parent);
  lv_obj_set_pos(area_, x, y);
  lv_obj_set_size(area_, w, h);
  lv_obj_set_style_bg_opa(area_, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(area_, 0, 0);
  lv_obj_set_style_pad_all(area_, 0, 0);
  no_scroll(area_);
  lv_obj_remove_flag(area_, LV_OBJ_FLAG_CLICKABLE);
  left_ = axis ? 44 : 4;
  bottom_ = axis ? 26 : 4;
  x0_ = left_;
  w_ = w - left_ - 8;
  h_ = h - bottom_ - 6;
  band_ = lv_obj_create(area_);
  lv_obj_set_style_border_width(band_, 0, 0);
  lv_obj_set_style_radius(band_, 0, 0);
  lv_obj_set_style_bg_opa(band_, LV_OPA_20, 0);
  lv_obj_remove_flag(band_, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_flag(band_, LV_OBJ_FLAG_HIDDEN);
  line_ = lv_line_create(area_);
  lv_obj_set_style_line_width(line_, 3, 0);
  lv_obj_set_style_line_rounded(line_, true, 0);
  if (axis) {
    for (int i = 0; i < 5; ++i) {
      lv_obj_t* l = label(area_, f_16(), col::kMuted, "");
      xl_.push_back(l);
    }
  }
}

void TimePlot::set_range(int64_t t0, int64_t t1, float v0, float v1) {
  t0_ = t0;
  t1_ = t1 > t0 ? t1 : t0 + 1;
  v0_ = v0;
  v1_ = v1 > v0 ? v1 : v0 + 1;
}

int TimePlot::px(int64_t t) const {
  if (t < t0_) t = t0_;
  if (t > t1_) t = t1_;
  return x0_ + static_cast<int>((t - t0_) * w_ / (t1_ - t0_));
}

int TimePlot::py(float v) const {
  if (v < v0_) v = v0_;
  if (v > v1_) v = v1_;
  return 6 + static_cast<int>((v1_ - v) * h_ / (v1_ - v0_));
}

void TimePlot::set_band(float lo, float hi, uint32_t color) {
  lv_obj_set_style_bg_color(band_, lv_color_hex(color), 0);
  lv_obj_set_pos(band_, x0_, py(hi));
  lv_obj_set_size(band_, w_, py(lo) - py(hi));
  lv_obj_remove_flag(band_, LV_OBJ_FLAG_HIDDEN);
}

void TimePlot::set_hlines(const std::vector<std::pair<float, uint32_t>>& lines) {
  while (hl_.size() < lines.size()) {
    lv_obj_t* l = lv_line_create(area_);
    lv_obj_set_style_line_width(l, 2, 0);
    lv_obj_set_style_line_dash_width(l, 6, 0);
    lv_obj_set_style_line_dash_gap(l, 6, 0);
    hl_.push_back(l);
    hl_lab_.push_back(label(area_, f_16(), col::kMuted, ""));
    hl_pts_.emplace_back(2);
  }
  for (size_t i = 0; i < hl_.size(); ++i) {
    bool on = i < lines.size();
    set_hidden(hl_[i], !on);
    set_hidden(hl_lab_[i], !on || left_ < 20);
    if (!on) continue;
    int y = py(lines[i].first);
    hl_pts_[i][0] = {static_cast<lv_value_precise_t>(x0_), static_cast<lv_value_precise_t>(y)};
    hl_pts_[i][1] = {static_cast<lv_value_precise_t>(x0_ + w_), static_cast<lv_value_precise_t>(y)};
    lv_line_set_points(hl_[i], hl_pts_[i].data(), 2);
    lv_obj_set_style_line_color(hl_[i], lv_color_hex(lines[i].second), 0);
    set_text(hl_lab_[i], std::to_string(static_cast<int>(lines[i].first)));
    set_color(hl_lab_[i], lines[i].second);
    lv_obj_set_pos(hl_lab_[i], 0, y - 10);
  }
}

void TimePlot::set_points(const std::vector<Pt>& pts, uint32_t line_color, bool dots) {
  line_pts_.clear();
  for (const auto& p : pts)
    if (p.joined)
      line_pts_.push_back({static_cast<lv_value_precise_t>(px(p.t)), static_cast<lv_value_precise_t>(py(p.v))});
  lv_obj_set_style_line_color(line_, lv_color_hex(line_color), 0);
  lv_line_set_points(line_, line_pts_.data(), static_cast<uint32_t>(line_pts_.size()));
  size_t nd = dots ? pts.size() : 0;
  while (dots_.size() < nd) {
    lv_obj_t* d = lv_obj_create(area_);
    lv_obj_set_size(d, 12, 12);
    lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_pad_all(d, 0, 0);
    lv_obj_remove_flag(d, LV_OBJ_FLAG_CLICKABLE);
    no_scroll(d);
    dots_.push_back(d);
  }
  for (size_t i = 0; i < dots_.size(); ++i) {
    bool on = i < nd;
    set_hidden(dots_[i], !on);
    if (!on) continue;
    const Pt& p = pts[i];
    lv_obj_set_pos(dots_[i], px(p.t) - 6, py(p.v) - 6);
    lv_obj_set_style_border_color(dots_[i], lv_color_hex(p.color), 0);
    lv_obj_set_style_border_width(dots_[i], p.hollow ? 2 : 0, 0);
    lv_obj_set_style_bg_color(dots_[i], lv_color_hex(p.color), 0);
    lv_obj_set_style_bg_opa(dots_[i], p.hollow ? LV_OPA_TRANSP : LV_OPA_COVER, 0);
  }
}

void TimePlot::set_xlabels(const std::vector<std::string>& labels) {
  for (size_t i = 0; i < xl_.size(); ++i) {
    bool on = i < labels.size();
    set_hidden(xl_[i], !on);
    if (!on) continue;
    set_text(xl_[i], labels[i]);
    int n = static_cast<int>(labels.size());
    int x = x0_ + static_cast<int>(i) * w_ / (n > 1 ? n - 1 : 1);
    lv_obj_update_layout(xl_[i]);
    int lw = lv_obj_get_width(xl_[i]);
    int lx = i == 0 ? x : (static_cast<int>(i) == n - 1 ? x - lw : x - lw / 2);
    lv_obj_set_pos(xl_[i], lx, h_ + 10);
  }
}

}  // namespace ui
