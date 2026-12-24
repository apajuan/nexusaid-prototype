// Home, Glucose and Insulin screens (R4.1.3 to R4.1.5).
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "config_defaults.h"
#include "ui_internal.h"

namespace ui {

namespace {

std::string f1(float v) {
  char b[16];
  snprintf(b, sizeof b, "%.1f", v);
  return b;
}

Tone gtone(GlucoseStatus s) {
  switch (s) {
    case GlucoseStatus::Low: return Tone::Bad;
    case GlucoseStatus::High: return Tone::Warn;
    case GlucoseStatus::AboveTarget: return Tone::Warn;
    default: return Tone::Ok;
  }
}

Tone ttone(TempLabel l) {
  switch (l) {
    case TempLabel::TooWarm:
    case TempLabel::NearFreezing: return Tone::Bad;
    case TempLabel::WarmSwap:
    case TempLabel::SensorError: return Tone::Warn;
    case TempLabel::Cool: return Tone::Info;
    case TempLabel::NoData: return Tone::Muted;
    default: return Tone::Ok;
  }
}

uint32_t gcolor(int v, const Settings& s) {
  if (v < s.glucose_low) return col::kBad;
  if (v > s.glucose_high) return col::kWarn;
  return col::kText;
}

std::string hshort(WallTime t) {
  int m = timeutil::minute_of_day(t);
  int h = m / 60;
  const char* ap = h < 12 ? "a" : "p";
  h %= 12;
  if (!h) h = 12;
  char b[16];
  if (m % 60)
    snprintf(b, sizeof b, "%d:%02d%s", h, m % 60, ap);
  else
    snprintf(b, sizeof b, "%d%s", h, ap);
  return b;
}

std::vector<std::string> day_axis(WallTime now) {
  std::vector<std::string> v;
  for (int k = 0; k < 4; ++k) v.push_back(hshort(now - kDay + k * 6 * kHour));
  v.push_back("Now");
  return v;
}

std::vector<TimePlot::Pt> glucose_points(const Hub& h, WallTime t0, WallTime t1, bool with_control) {
  std::vector<TimePlot::Pt> pts;
  const Settings& s = h.settings();
  for (const auto& r : h.readings()) {
    if (r.meter_time < t0 || r.meter_time > t1) continue;
    if (r.control && !with_control) continue;
    pts.push_back({r.meter_time, static_cast<float>(r.mgdl), r.control ? col::kMuted : gcolor(r.mgdl, s), r.control,
                   !r.control});
  }
  std::sort(pts.begin(), pts.end(), [](const TimePlot::Pt& a, const TimePlot::Pt& b) { return a.t < b.t; });
  return pts;
}

// Changes when a plot of readings must be drawn again. The count alone is not
// enough: it stays at 500 once the list is full.
std::string readings_key(const Hub& h) {
  const auto& r = h.readings();
  std::string k = std::to_string(r.size());
  if (!r.empty()) k += "/" + std::to_string(r.back().seq) + "/" + std::to_string(r.back().meter_time);
  return k + ":" + std::to_string(h.settings().glucose_low) + ":" + std::to_string(h.settings().glucose_high);
}

// ------------------------------------------------------------------ Home

struct Home : ScreenView {
  lv_obj_t *gcard, *tcard, *dcard;
  lv_obj_t *g_count, *g_num, *g_unit, *g_chip, *g_time, *g_delta;
  TimePlot g_plot;
  lv_obj_t* g_plot_box;
  lv_obj_t *t_num, *t_unit, *t_chip, *t_bar, *t_safe, *t_mark, *t_foot;
  lv_obj_t *d_opt, *d_lamp[3], *d_time[3], *d_state[3], *d_last1, *d_last2, *d_btn;
  int last_h = 0;
  std::string plot_key;

  void build(lv_obj_t* parent) override {
    root = lv_obj_create(parent);
    lv_obj_set_size(root, kW, LV_PCT(100));
    lv_obj_set_style_bg_opa(root, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(root, 0, 0);
    lv_obj_set_style_pad_all(root, 0, 0);
    no_scroll(root);

    // Glucose card
    gcard = card(root, 10, 8, 248, 344);
    label(gcard, f_20(), col::kMuted, "Glucose");
    g_count = label(gcard, f_20(), col::kMuted, "");
    lv_obj_align(g_count, LV_ALIGN_TOP_RIGHT, 0, 0);
    g_num = label(gcard, f_big(), col::kText, "--");
    lv_obj_set_pos(g_num, -4, 16);
    g_unit = label(gcard, f_16(), col::kMuted, "mg/dL");
    g_chip = chip(gcard);
    lv_obj_set_pos(g_chip, 0, 128);
    g_time = label(gcard, f_b22(), col::kText, "No reading yet");
    lv_obj_set_pos(g_time, 0, 172);
    g_delta = label(gcard, f_20(), col::kMuted, "");
    lv_obj_set_pos(g_delta, 0, 202);
    g_plot_box = lv_obj_create(gcard);
    lv_obj_set_size(g_plot_box, 224, 70);
    lv_obj_align(g_plot_box, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_bg_color(g_plot_box, lv_color_hex(0x1B2D25), 0);
    lv_obj_set_style_border_width(g_plot_box, 0, 0);
    lv_obj_set_style_radius(g_plot_box, 8, 0);
    lv_obj_set_style_pad_all(g_plot_box, 0, 0);
    no_scroll(g_plot_box);
    g_plot.create(g_plot_box, 0, 0, 224, 70, false);
    name(g_num, "home.glucose");
    name(g_chip, "home.glucose_status");

    // Temperature card
    tcard = card(root, 268, 8, 232, 344);
    label(tcard, f_20(), col::kMuted, "Insulin temp.");
    t_num = label(tcard, f_big(), col::kText, "--");
    lv_obj_set_pos(t_num, -4, 16);
    t_unit = label(tcard, f_b30(), col::kMuted, "\xC2\xB0" "C");
    t_chip = chip(tcard);
    lv_obj_set_pos(t_chip, 0, 128);
    t_bar = lv_obj_create(tcard);
    lv_obj_set_pos(t_bar, 0, 182);
    lv_obj_set_size(t_bar, 208, 16);
    lv_obj_set_style_radius(t_bar, 8, 0);
    lv_obj_set_style_border_width(t_bar, 0, 0);
    lv_obj_set_style_bg_color(t_bar, lv_color_hex(0x5A2226), 0);
    lv_obj_set_style_pad_all(t_bar, 0, 0);
    no_scroll(t_bar);
    // Scale -5..40 C over 208 px; safe band 2..30.
    auto xs = [](float c) { return static_cast<int>((c + 5.0f) / 45.0f * 208.0f); };
    t_safe = lv_obj_create(t_bar);
    lv_obj_set_pos(t_safe, xs(2), 0);
    lv_obj_set_size(t_safe, xs(30) - xs(2), 16);
    lv_obj_set_style_bg_color(t_safe, lv_color_hex(0x1F6B48), 0);
    lv_obj_set_style_border_width(t_safe, 0, 0);
    lv_obj_set_style_radius(t_safe, 0, 0);
    t_mark = lv_obj_create(tcard);
    lv_obj_set_size(t_mark, 10, 30);
    lv_obj_set_style_radius(t_mark, 5, 0);
    lv_obj_set_style_bg_color(t_mark, lv_color_hex(col::kText), 0);
    lv_obj_set_style_border_color(t_mark, lv_color_hex(col::kBar), 0);
    lv_obj_set_style_border_width(t_mark, 2, 0);
    lv_obj_t* l2 = label(tcard, f_16(), col::kMuted, "2\xC2\xB0");
    lv_obj_set_pos(l2, xs(2) - 8, 206);
    lv_obj_t* ls = label(tcard, f_16(), col::kMuted, "safe");
    lv_obj_set_pos(ls, (xs(2) + xs(30)) / 2 - 16, 206);
    lv_obj_t* l30 = label(tcard, f_16(), col::kMuted, "30\xC2\xB0");
    lv_obj_set_pos(l30, xs(30) - 14, 206);
    t_foot = label(tcard, f_16(), col::kMuted, "Sensor at the pen holder");
    lv_obj_align(t_foot, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    name(t_num, "home.temp");
    name(t_chip, "home.temp_status");

    // Doses card (teacher request: schedule, last injection, record button)
    dcard = card(root, 510, 8, 280, 344);
    label(dcard, f_20(), col::kMuted, "Doses today");
    d_opt = chip(dcard);
    lv_obj_align(d_opt, LV_ALIGN_TOP_RIGHT, 0, -4);
    for (int i = 0; i < 3; ++i) {
      d_lamp[i] = lamp(dcard, 22);
      lv_obj_set_pos(d_lamp[i], 0, 42 + i * 40);
      d_time[i] = label(dcard, f_20(), col::kText, "");
      lv_obj_set_pos(d_time[i], 30, 41 + i * 40);
      d_state[i] = label(dcard, f_16(), col::kMuted, "");
      lv_obj_set_pos(d_state[i], 126, 44 + i * 40);
      lv_obj_set_size(d_state[i], 130, 22);
      lv_label_set_long_mode(d_state[i], LV_LABEL_LONG_MODE_DOTS);
    }
    d_last1 = label(dcard, f_16(), col::kMuted, "");
    lv_obj_set_pos(d_last1, 0, 166);
    d_last2 = label(dcard, f_b22(), col::kText, "");
    lv_obj_set_pos(d_last2, 0, 188);
    d_btn = button(dcard, "Record injection", 256, 64, true, f_b22());
    lv_obj_align(d_btn, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_add_event_cb(d_btn, [](lv_event_t*) { open_record_dialog(); }, LV_EVENT_CLICKED, nullptr);
    name(d_btn, "home.record");
    for (int i = 0; i < 3; ++i) name(d_state[i], "home.dose" + std::to_string(i));
    name(d_last2, "home.last_injection");
  }

  void refresh() override {
    Hub& h = *ctx().hub;
    const Settings& s = h.settings();
    WallTime now = h.now();
    int ch = content_height() - 16;
    if (ch != last_h) {
      last_h = ch;
      lv_obj_set_height(gcard, ch);
      lv_obj_set_height(tcard, ch);
      lv_obj_set_height(dcard, ch);
      set_hidden(g_plot_box, ch < 330);
      set_hidden(t_foot, ch < 300);
      // With an alarm banner up there is no room for the last-injection lines;
      // the dose rows and the Record button matter more then.
      set_hidden(d_last1, ch < 300);
      set_hidden(d_last2, ch < 300);
    }

    // Glucose (R4.1.3)
    const GlucoseReading* r = h.latest_blood();
    int today = 0;
    for (const auto& x : h.readings())
      if (!x.control && h.clock_valid() && timeutil::day_start(x.meter_time) == timeutil::day_start(now)) ++today;
    set_text(g_count, std::to_string(today) + " today");
    if (r) {
      set_text(g_num, glucose_display(r->mgdl));
      GlucoseStatus st = glucose_status(r->mgdl, s.glucose_low, s.glucose_high);
      chip_set(g_chip, glucose_status_text(st), gtone(st));
      set_color(g_num, st == GlucoseStatus::Low ? col::kBad : col::kText);
      set_text(g_time, timeutil::when(r->meter_time, now));
      const GlucoseReading* p = h.previous_blood();
      if (p) {
        int d = r->mgdl - p->mgdl;
        set_text(g_delta, (d >= 0 ? "+" : "") + std::to_string(d) + " since " + timeutil::time12(p->meter_time));
      } else {
        set_text(g_delta, "");
      }
      set_hidden(g_chip, false);
    } else {
      set_text(g_num, "--");
      set_color(g_num, col::kMuted);
      set_hidden(g_chip, true);
      set_text(g_time, "No reading yet");
      set_text(g_delta, h.meter_bonded() ? "Test on the meter" : "Pair the meter in Settings");
    }
    align_beside(g_unit, g_num, LV_ALIGN_OUT_RIGHT_BOTTOM, 2, -18);
    std::string key = readings_key(h) + ":" + std::to_string(now / 600);
    if (key != plot_key && !lv_obj_has_flag(g_plot_box, LV_OBJ_FLAG_HIDDEN)) {
      plot_key = key;
      g_plot.set_range(now - kDay, now, 40, 350);
      g_plot.set_band(70, 180, col::kOk);
      g_plot.set_points(glucose_points(h, now - kDay, now, false), col::kInfo, true);
    }

    // Temperature (R4.1.3, R4.5.4, R4.5.6)
    const TempMonitor& t = h.temp();
    TempLabel tl = t.label();
    if (t.has_value()) {
      set_text(t_num, f1(t.value()));
      set_color(t_num, ttone(tl) == Tone::Bad ? col::kBad : col::kText);
      set_hidden(t_mark, false);
      float c = std::max(-5.0f, std::min(40.0f, t.value()));
      lv_obj_set_pos(t_mark, static_cast<int>((c + 5.0f) / 45.0f * 208.0f) - 5, 175);
    } else {
      set_text(t_num, "--");
      set_color(t_num, col::kMuted);
      set_hidden(t_mark, true);
    }
    align_beside(t_unit, t_num, LV_ALIGN_OUT_RIGHT_BOTTOM, 2, -18);
    chip_set(t_chip, temp_label_text(tl), ttone(tl));

    // Doses (teacher request, R4.1.3)
    chip_set(d_opt, std::string("Option ") + option_letter(s.schedule.option), Tone::Muted);
    std::vector<DoseOccurrence> ds = h.doses_today();
    std::vector<int> active = s.schedule.active_slots();
    for (int i = 0; i < 3; ++i) {
      bool on = std::find(active.begin(), active.end(), i) != active.end();
      set_text(d_time[i], timeutil::hm12(s.schedule.slot_min[i]));
      set_color(d_time[i], on ? col::kText : col::kDim);
      const DoseOccurrence* o = nullptr;
      for (const auto& d : ds)
        if (d.slot == i) o = &d;
      std::string st;
      uint32_t lc = col::kDim;
      bool fill = false;
      uint32_t tc = col::kMuted;
      if (!on) {
        st = "Off";
      } else if (!h.clock_valid()) {
        st = "Set the time";
      } else if (o) {
        switch (o->state) {
          case DoseState::Taken:
            st = "Taken " + timeutil::time12(o->taken_at);
            lc = col::kOk;
            fill = true;
            break;
          case DoseState::Later: st = "Later"; lc = col::kOk; break;
          case DoseState::Soon:
            st = "Next, " + std::to_string((o->time - now + 59) / 60) + " min";
            lc = col::kOk;
            break;
          case DoseState::Due:
            st = "Due now";
            lc = col::kInfo;
            fill = true;
            tc = col::kInfo;
            break;
          case DoseState::Missed:
            st = "Missed";
            lc = col::kWarn;
            fill = true;
            tc = col::kWarn;
            break;
        }
      }
      set_text(d_state[i], st);
      set_color(d_state[i], tc);
      lamp_set(d_lamp[i], lc, fill);
    }
    if (!h.injections().empty()) {
      WallTime li = h.injections().back();
      set_text(d_last1, "Last injection, " + timeutil::ago(li, now));
      set_text(d_last2, timeutil::when(li, now));
    } else {
      set_text(d_last1, "Last injection");
      set_text(d_last2, "None recorded");
    }
  }
};

// ------------------------------------------------------------------ Glucose list

struct Row {
  lv_obj_t* box;
  lv_obj_t* when;
  lv_obj_t* value;
  lv_obj_t* unit;
  lv_obj_t* chip;
};

struct GlucoseScreen : ScreenView {
  lv_obj_t *chart_card, *list_card, *list, *count, *band_lab, *empty;
  TimePlot plot;
  std::vector<Row> rows;
  std::string key;
  int last_h = 0;

  void build(lv_obj_t* parent) override {
    root = lv_obj_create(parent);
    lv_obj_set_size(root, kW, LV_PCT(100));
    lv_obj_set_style_bg_opa(root, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(root, 0, 0);
    lv_obj_set_style_pad_all(root, 0, 0);
    no_scroll(root);
    chart_card = card(root, 10, 8, 440, 344);
    label(chart_card, f_20(), col::kMuted, "Last 24 h");
    band_lab = label(chart_card, f_20(), col::kMuted, "");
    lv_obj_align(band_lab, LV_ALIGN_TOP_RIGHT, 0, 0);
    plot.create(chart_card, 0, 34, 416, 286, true);
    list_card = card(root, 460, 8, 330, 344);
    label(list_card, f_20(), col::kMuted, "Readings");
    count = label(list_card, f_20(), col::kMuted, "");
    lv_obj_align(count, LV_ALIGN_TOP_RIGHT, 0, 0);
    list = lv_obj_create(list_card);
    lv_obj_set_pos(list, 0, 32);
    lv_obj_set_size(list, 306, 288);
    lv_obj_set_style_bg_opa(list, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(list, 0, 0);
    lv_obj_set_style_pad_all(list, 0, 0);
    lv_obj_set_style_pad_row(list, 8, 0);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scroll_dir(list, LV_DIR_VER);
    empty = label(list, f_20(), col::kMuted, "No readings yet. Test on the meter and the result shows here.");
    lv_obj_set_width(empty, 300);
    lv_label_set_long_mode(empty, LV_LABEL_LONG_MODE_WRAP);
    name(list, "glucose.list");
  }

  Row make_row() {
    Row r;
    r.box = lv_obj_create(list);
    lv_obj_set_size(r.box, 300, 76);
    lv_obj_set_style_bg_color(r.box, lv_color_hex(col::kCard2), 0);
    lv_obj_set_style_border_width(r.box, 0, 0);
    lv_obj_set_style_radius(r.box, 12, 0);
    lv_obj_set_style_pad_all(r.box, 8, 0);
    no_scroll(r.box);
    lv_obj_remove_flag(r.box, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(r.box, LV_OBJ_FLAG_EVENT_BUBBLE);
    r.when = label(r.box, f_b22(), col::kText, "");
    lv_obj_set_pos(r.when, 4, 0);
    r.chip = chip(r.box);
    lv_obj_set_pos(r.chip, 0, 30);
    r.value = label(r.box, f_b30(), col::kText, "");
    lv_obj_align(r.value, LV_ALIGN_TOP_RIGHT, -4, -2);
    r.unit = label(r.box, f_16(), col::kMuted, "mg/dL");
    lv_obj_align(r.unit, LV_ALIGN_BOTTOM_RIGHT, -4, 0);
    return r;
  }

  void refresh() override {
    Hub& h = *ctx().hub;
    const Settings& s = h.settings();
    WallTime now = h.now();
    int ch = content_height() - 16;
    if (ch != last_h) {
      last_h = ch;
      lv_obj_set_height(chart_card, ch);
      lv_obj_set_height(list_card, ch);
      lv_obj_set_height(list, ch - 56);
      plot.create(chart_card, 0, 34, 416, ch - 58, true);
      key.clear();
    }
    std::string k = readings_key(h) + ":" + std::to_string(now / 60);
    if (k == key) return;
    key = k;
    set_text(count, std::to_string(h.readings().size()) + " saved");
    set_text(band_lab, "Shaded: 70 to 180");
    plot.set_range(now - kDay, now, 40, 400);
    plot.set_band(70, 180, col::kOk);
    plot.set_hlines({{static_cast<float>(s.glucose_low), col::kBad},
                     {180.0f, col::kOk},
                     {static_cast<float>(s.glucose_high), col::kWarn}});
    plot.set_points(glucose_points(h, now - kDay, now, true), col::kInfo, true);
    plot.set_xlabels(day_axis(now));

    const auto& rd = h.readings();
    size_t n = std::min<size_t>(rd.size(), 50);
    while (rows.size() < n) rows.push_back(make_row());
    set_hidden(empty, n > 0);
    for (size_t i = 0; i < rows.size(); ++i) {
      bool on = i < n;
      set_hidden(rows[i].box, !on);
      if (!on) continue;
      const GlucoseReading& r = rd[rd.size() - 1 - i];  // newest first
      set_text(rows[i].when, timeutil::when(r.meter_time, now));
      set_text(rows[i].value, glucose_display(r.mgdl));
      if (r.control) {
        chip_set(rows[i].chip, "Control", Tone::Muted);
        set_color(rows[i].value, col::kMuted);
      } else {
        GlucoseStatus st = glucose_status(r.mgdl, s.glucose_low, s.glucose_high);
        chip_set(rows[i].chip, glucose_status_text(st), gtone(st));
        set_color(rows[i].value, gcolor(r.mgdl, s));
      }
    }
  }
};

// ------------------------------------------------------------------ Insulin

struct InsulinScreen : ScreenView {
  lv_obj_t *list_card, *chart_card, *list, *count, *now_lab, *empty;
  TimePlot plot;
  std::vector<std::pair<lv_obj_t*, std::pair<lv_obj_t*, lv_obj_t*>>> rows;
  std::string key;
  int last_h = 0;

  void build(lv_obj_t* parent) override {
    root = lv_obj_create(parent);
    lv_obj_set_size(root, kW, LV_PCT(100));
    lv_obj_set_style_bg_opa(root, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(root, 0, 0);
    lv_obj_set_style_pad_all(root, 0, 0);
    no_scroll(root);
    list_card = card(root, 10, 8, 330, 344);
    label(list_card, f_20(), col::kMuted, "Injections");
    count = label(list_card, f_20(), col::kMuted, "");
    lv_obj_align(count, LV_ALIGN_TOP_RIGHT, 0, 0);
    list = lv_obj_create(list_card);
    lv_obj_set_pos(list, 0, 32);
    lv_obj_set_size(list, 306, 288);
    lv_obj_set_style_bg_opa(list, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(list, 0, 0);
    lv_obj_set_style_pad_all(list, 0, 0);
    lv_obj_set_style_pad_row(list, 8, 0);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scroll_dir(list, LV_DIR_VER);
    empty = label(list, f_20(), col::kMuted, "No injections yet. Tap Record injection on Home after each one.");
    lv_obj_set_width(empty, 300);
    lv_label_set_long_mode(empty, LV_LABEL_LONG_MODE_WRAP);
    chart_card = card(root, 350, 8, 440, 344);
    label(chart_card, f_20(), col::kMuted, "Insulin temp., last 24 h");
    now_lab = label(chart_card, f_20(), col::kMuted, "");
    lv_obj_align(now_lab, LV_ALIGN_TOP_RIGHT, 0, 0);
    plot.create(chart_card, 0, 34, 416, 286, true);
    name(list, "insulin.list");
  }

  void refresh() override {
    Hub& h = *ctx().hub;
    WallTime now = h.now();
    int ch = content_height() - 16;
    if (ch != last_h) {
      last_h = ch;
      lv_obj_set_height(chart_card, ch);
      lv_obj_set_height(list_card, ch);
      lv_obj_set_height(list, ch - 56);
      plot.create(chart_card, 0, 34, 416, ch - 58, true);
      key.clear();
    }
    const auto& hist = h.temp().history();
    std::string k = std::to_string(h.injections().size()) + ":" + std::to_string(hist.size()) + ":" +
                    std::to_string(now / 60);
    if (k == key) return;
    key = k;
    set_text(now_lab, h.temp().has_value() ? "Now " + f1(h.temp().value()) + " \xC2\xB0" "C" : "No reading");
    plot.set_range(now - kDay, now, -5, 40);
    plot.set_band(2, 30, col::kOk);
    plot.set_hlines({{2.0f, col::kBad}, {8.0f, col::kInfo}, {30.0f, col::kBad}});
    std::vector<TimePlot::Pt> pts;
    for (const auto& p : hist)
      if (p.t >= now - kDay) pts.push_back({p.t, p.c, col::kInfo, false, true});
    plot.set_points(pts, col::kInfo, false);
    plot.set_xlabels(day_axis(now));

    const auto& inj = h.injections();
    set_text(count, std::to_string(inj.size()) + " recorded");
    size_t n = std::min<size_t>(inj.size(), 30);
    while (rows.size() < n) {
      lv_obj_t* box = lv_obj_create(list);
      lv_obj_set_size(box, 300, 70);
      lv_obj_set_style_bg_color(box, lv_color_hex(col::kCard2), 0);
      lv_obj_set_style_border_width(box, 0, 0);
      lv_obj_set_style_radius(box, 12, 0);
      lv_obj_set_style_pad_all(box, 8, 0);
      no_scroll(box);
      lv_obj_remove_flag(box, LV_OBJ_FLAG_CLICKABLE);
      lv_obj_t* a = label(box, f_b22(), col::kText, "");
      lv_obj_set_pos(a, 4, 0);
      lv_obj_t* b = label(box, f_20(), col::kMuted, "");
      lv_obj_set_pos(b, 4, 30);
      rows.push_back({box, {a, b}});
    }
    set_hidden(empty, n > 0);
    for (size_t i = 0; i < rows.size(); ++i) {
      bool on = i < n;
      set_hidden(rows[i].first, !on);
      if (!on) continue;
      WallTime t = inj[inj.size() - 1 - i];
      set_text(rows[i].second.first, timeutil::when(t, now));
      set_text(rows[i].second.second, timeutil::ago(t, now));
    }
  }
};

}  // namespace

ScreenView* make_home() { return new Home(); }
ScreenView* make_glucose() { return new GlucoseScreen(); }
ScreenView* make_insulin() { return new InsulinScreen(); }

}  // namespace ui
