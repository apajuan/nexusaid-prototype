// Home, Glucose and Insulin pages (R4.1.3 to R4.1.5).
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "config_defaults.h"
#include "ui_internal.h"

namespace ui {

namespace {

const char* kDegC = " \xC2\xB0" "C";

// "Yesterday 10:39 PM" or "14 Dec, 10:39 PM": short enough for a list row.
std::string list_when(WallTime t, WallTime now) {
  std::string s = timeutil::when(t, now);
  if (s.find(',') != std::string::npos) s.erase(0, s.find(' ') + 1);  // older days lose the weekday
  return s;
}

std::string f1(float v) {
  char b[16];
  snprintf(b, sizeof b, "%.1f", v);
  return b;
}

Pal glucose_pal(GlucoseStatus s) {
  switch (s) {
    case GlucoseStatus::Low: return pal::kLightRed;
    case GlucoseStatus::High: return pal::kLightOrange;
    case GlucoseStatus::AboveTarget: return pal::kAmber;
    default: return pal::kGreen;
  }
}

std::vector<TimePlot::Pt> glucose_points(const Hub& h, WallTime t0, WallTime t1) {
  std::vector<TimePlot::Pt> pts;
  const Settings& s = h.settings();
  for (const auto& r : h.readings()) {
    if (r.meter_time < t0 || r.meter_time > t1) continue;
    const uint32_t c = r.control                  ? 0x7A808A
                       : r.mgdl < s.glucose_low   ? col::kBad
                       : r.mgdl > s.glucose_high  ? col::kMedium
                                                  : col::kPrimary;
    pts.push_back({r.meter_time, static_cast<float>(r.mgdl), c, r.control, !r.control});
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

lv_obj_t* tile_head(lv_obj_t* t, const char* ic, const char* title, int y = 19) {
  icon_at(t, &nx_i24, 0, 22, y, ic);
  return text(t, &nx_s20, 0, 54, y + 18, title);
}

// ------------------------------------------------------------------ Home

struct Home : ScreenView {
  // glucose
  lv_obj_t *gt, *g_ic, *g_head, *g_num, *g_unit, *g_sub;
  // temperature
  lv_obj_t *tt, *t_ic, *t_head, *t_num, *t_state, *t_track, *t_dot;
  // the dose that matters now, and the two others
  lv_obj_t *dt, *d_ic, *d_head, *d_big, *d_sub, *d_rec, *d_set;
  lv_obj_t *row[2], *r_ic[2], *r_name[2], *r_val[2];
  int banner_ = -1;
  std::string key;

  void build(lv_obj_t* parent) override {
    root = box(parent, 0, 0, kPanelW, kH);
    gt = tile(root, 24, kTop, 320, 224, pal::kGrey.bg);
    g_head = tile_head(gt, icon::drop, "Glucose");
    g_ic = lv_obj_get_child(gt, 0);
    g_num = text(gt, &nx_m112, 0, 22, 143, "--");
    lv_obj_set_style_text_letter_space(g_num, -4, 0);
    g_unit = text(gt, &nx_r20, 0, 0, 143, "mg/dL");
    g_sub = text(gt, &nx_r20, 0, 22, 188);

    tt = tile(root, 24, 300, 320, 156, pal::kGrey.bg);
    t_head = tile_head(tt, icon::temp, "Insulin temperature");
    t_ic = lv_obj_get_child(tt, 0);
    t_num = text(tt, &nx_m48, 0, 22, 92, "--");
    t_state = text(tt, &nx_r20, 0, 22, 92, "", At::Right);
    t_track = tile(tt, 22, 113, 276, 12, 0, LV_RADIUS_CIRCLE);
    t_dot = tile(tt, 22, 111, 16, 16, 0, LV_RADIUS_CIRCLE);
    lv_obj_set_style_border_width(t_dot, 2, 0);
    lv_obj_set_style_border_color(t_dot, lv_color_hex(0xFFFFFF), 0);

    dt = tile(root, 356, kTop, 320, 224, pal::kGrey.bg);
    d_head = tile_head(dt, icon::pen, "Next dose");
    d_ic = lv_obj_get_child(dt, 0);
    d_big = text(dt, &nx_m40, 0, 22, 92);
    d_sub = text(dt, &nx_r18, 0, 22, 120);
    d_rec = button(dt, "Record injection", 22, 140, 276, 64);
    d_set = button(dt, "Set time", 22, 140, 276, 64, Kind::Primary);
    lv_obj_add_event_cb(d_rec, [](lv_event_t*) { open_record_dialog(); }, LV_EVENT_CLICKED, nullptr);
    lv_obj_add_event_cb(d_set, [](lv_event_t*) { show_settings(SettingsPage::Date); }, LV_EVENT_CLICKED, nullptr);

    for (int i = 0; i < 2; ++i) {
      row[i] = tile(root, 356, 300 + i * 84, 320, 72, pal::kGrey.bg);
      r_ic[i] = icon_at(row[i], &nx_i28, 0, 19, 22, icon::ring);
      r_name[i] = text(row[i], &nx_s20, 0, 58, 43);
      r_val[i] = text(row[i], &nx_r20, 0, 20, 43, "", At::Right);
      const std::string id = "home.row" + std::to_string(i);
      name(r_ic[i], id + ".icon");
      name(r_name[i], id);
      name(r_val[i], id + ".value");
    }
    name(g_num, "home.glucose");
    name(g_sub, "home.glucose_status");
    name(t_num, "home.temp");
    name(t_state, "home.temp_status");
    name(d_head, "home.dose");
    name(d_big, "home.dose.state");
    name(d_sub, "home.dose.detail");
    name(d_rec, "home.record");
    name(d_set, "home.settime");
  }

  // Under an alarm bar the tiles get shorter; the big numbers stay big.
  void layout(bool ban) {
    const int y = ban ? kTopBanner : kTop, h = ban ? 168 : 224;
    const int y2 = ban ? 340 : 300, h2 = ban ? 116 : 156, rh = ban ? 52 : 72;
    const int hy = ban ? 17 : 19;
    auto frame = [](lv_obj_t* o, int yy, int hh) {
      lv_obj_set_y(o, yy);
      lv_obj_set_height(o, hh);
    };
    frame(gt, y, h);
    frame(dt, y, h);
    frame(tt, y2, h2);
    for (lv_obj_t* o : {g_ic, d_ic}) place(o, 22, hy + 24);
    for (lv_obj_t* o : {g_head, d_head}) place(o, 54, hy + 18);
    place(t_ic, 22, ban ? 37 : 43);
    place(t_head, 54, ban ? 31 : 37);
    set_font(g_num, ban ? &nx_m88 : &nx_m112);
    place(g_num, 22, ban ? 112 : 143);
    place(g_unit, 0, ban ? 112 : 143);
    place(g_sub, 22, ban ? 146 : 188);
    lv_obj_set_y(t_track, ban ? 89 : 113);
    lv_obj_set_y(t_dot, ban ? 87 : 111);
    for (lv_obj_t* o : {d_rec, d_set}) frame(o, ban ? 98 : 140, ban ? 56 : 64);
    set_font(d_big, ban ? &nx_m32 : &nx_m40);
    place(d_big, 22, ban ? 77 : 92);
    lv_obj_set_style_align(d_sub, ban ? LV_ALIGN_TOP_RIGHT : LV_ALIGN_TOP_LEFT, 0);
    place(d_sub, ban ? -22 : 22, ban ? 77 : 120);
    for (int i = 0; i < 2; ++i) {
      frame(row[i], y2 + i * (rh + 12), rh);
      place(r_ic[i], 19, rh / 2 + 14);
      place(r_name[i], 58, rh / 2 + 7);
      place(r_val[i], -20, rh / 2 + 7);
    }
  }

  void refresh_glucose(const Hub& h, bool ban) {
    const Settings& s = h.settings();
    const WallTime now = h.now();
    const GlucoseReading* r = h.latest_blood();
    Pal p = pal::kGrey;
    std::string num = "- -", sub = h.meter_bonded() ? "No reading yet. Test on the meter." : "No reading yet. Pair the meter.";
    if (r) {
      const GlucoseStatus st = glucose_status(r->mgdl, s.glucose_low, s.glucose_high);
      p = glucose_pal(st);
      num = glucose_display(r->mgdl);
      // Today needs only the time. Older readings keep their day.
      const bool today = h.clock_valid() && timeutil::day_start(r->meter_time) == timeutil::day_start(now);
      sub = std::string(glucose_status_text(st)) + ", " +
            (today ? timeutil::time12(r->meter_time) : timeutil::when(r->meter_time, now));
    }
    set_bg(gt, p.bg);
    for (lv_obj_t* o : {g_ic, g_head, g_num, g_unit, g_sub}) set_color(o, p.fg);
    set_text(g_num, num);
    set_hidden(g_unit, !r);
    lv_obj_set_x(g_unit, 22 + text_width(g_num) + (ban ? 8 : 10));
    set_text(g_sub, sub);
    set_font(g_sub, text_width(&nx_r20, sub) > 284 ? &nx_r18 : &nx_r20);
  }

  void refresh_temp(const Hub& h, bool ban) {
    const TempMonitor& t = h.temp();
    const TempLabel l = t.label();
    Pal p = pal::kBlue;
    uint32_t track = 0xA9C9F2;
    if (l == TempLabel::TooWarm || l == TempLabel::NearFreezing) {
      p = pal::kLightRed;
      track = 0xFDE6E3;
    } else if (l == TempLabel::WarmSwap || t.getting_cold()) {
      p = pal::kAmber;
      track = 0xF2C468;
    } else if (l == TempLabel::SensorError) {
      p = pal::kNotice;
    } else if (!t.has_value()) {
      p = pal::kGrey;
    }
    const bool has = t.has_value() && l != TempLabel::SensorError;
    set_bg(tt, p.bg);
    for (lv_obj_t* o : {t_ic, t_head, t_num, t_state}) set_color(o, p.fg);
    const std::string num = has ? f1(t.value()) + kDegC : "--", state = temp_label_text(l);
    set_text(t_num, num);
    set_text(t_state, state);
    // A long word needs room: the number gives a little.
    const lv_font_t* nf = ban ? &nx_m40 : &nx_m48;
    const lv_font_t* sf = &nx_r20;
    if (text_width(nf, num) + text_width(sf, state) > 262) {
      sf = &nx_r18;
      nf = text_width(&nx_m40, num) + text_width(sf, state) > 268 ? &nx_m32 : &nx_m40;
    }
    set_font(t_num, nf);
    set_font(t_state, sf);
    const int base = ban ? 71 : 92;
    place(t_num, 22, base);
    place(t_state, -22, base);
    set_hidden(t_track, !has);
    set_hidden(t_dot, !has);
    if (has) {
      // The bar runs over the safe range, 2 to 30 degrees.
      const float f = (t.value() - 2.0f) / 28.0f;
      const int x = std::max(8, std::min(268, static_cast<int>(f * 276)));
      set_bg(t_track, track);
      set_bg(t_dot, p.fg);
      lv_obj_set_x(t_dot, 22 + x - 8);
    }
  }

  void set_row(int i, int slot, const char* ic, uint32_t c, const std::string& v, bool off) {
    set_text(r_ic[i], ic);
    set_color(r_ic[i], c);
    set_text(r_name[i], std::string(slot_name(slot)) + " dose");
    set_color(r_name[i], off ? col::kDim : col::kText);
    set_text(r_val[i], v);
    set_color(r_val[i], off ? col::kDim : col::kMuted);
  }

  void refresh_doses(const Hub& h, bool ban) {
    const Settings& s = h.settings();
    const ScheduleConfig& sc = s.schedule;
    const WallTime now = h.now();
    const bool clock = h.clock_valid();

    // 1. The dose in the big tile: due or missed first, else the next one.
    Pal p = pal::kGrey;
    std::string head = "Next dose", big, sub;
    Kind kind = Kind::Second;
    int focus = -1;           // slot shown in the tile
    bool focus_today = true;  // the tile shows today's dose of that slot
    WallTime focus_time = 0;
    if (!clock) {
      big = "Set the time";
      sub = "Reminders are off until then";
    } else {
      const DoseOccurrence* al = nullptr;
      const std::vector<DoseOccurrence> alarms = dose_alarms(sc, h.injections(), now);
      for (const auto& o : alarms)
        if (!al || o.due_alarm) al = &o;
      if (al) {
        focus = al->slot;
        focus_time = al->time;
        focus_today = timeutil::day_start(al->time) == timeutil::day_start(now);
        head = std::string(slot_name(al->slot)) + " dose";
        big = al->due_alarm ? "Due now" : "Missed";
        p = al->due_alarm ? pal::kAmber : pal::kOrange;
        kind = al->due_alarm ? Kind::Amber : Kind::OnOrange;
        sub = "Set for " + timeutil::time12(al->time) + (focus_today ? "" : " yesterday");
        // No Silence button here: "due" beeps once, and a missed dose has the bar.
      } else {
        for (const auto& o : dose_occurrences(sc, h.injections(), now, now, now + 2 * kDay)) {
          if (o.taken || o.time <= now) continue;
          focus = o.slot;
          focus_time = o.time;
          focus_today = timeutil::day_start(o.time) == timeutil::day_start(now);
          big = timeutil::time12(o.time);
          sub = std::string(slot_name(o.slot)) + " dose";
          const int m = static_cast<int>((o.time - now + 59) / 60);
          if (!focus_today)
            sub += ", tomorrow";
          else if (!ban)
            sub += ", in " + (m >= 60 ? std::to_string(m / 60) + " h " : std::string()) + std::to_string(m % 60) + " min";
          break;
        }
      }
    }
    set_bg(dt, p.bg);
    for (lv_obj_t* o : {d_ic, d_head, d_big, d_sub}) set_color(o, p.fg);
    set_text(d_head, head);
    set_text(d_big, big);
    set_text(d_sub, sub);
    if (ban) set_hidden(d_sub, text_width(d_big) + text_width(d_sub) > 268);
    else set_hidden(d_sub, false);
    set_hidden(d_set, clock);
    set_hidden(d_rec, !clock);
    button_set_kind(d_rec, kind);

    // 2. The other doses of today, two rows. Slots that are off fill up.
    const std::vector<DoseOccurrence> today = h.doses_today();
    const std::vector<int> active = sc.active_slots();
    std::vector<int> show;
    for (int k : active)
      if (!(k == focus && focus_today)) show.push_back(k);
    // Three left over: the tile shows tomorrow's first dose or last night's missed
    // one. Keep the two doses closest to now.
    const bool tomorrow = clock && !focus_today && timeutil::day_start(focus_time) > timeutil::day_start(now);
    while (show.size() > 2) show.erase(tomorrow ? show.begin() : show.end() - 1);
    for (int k = 0; k < 3 && show.size() < 2; ++k)
      if (std::find(active.begin(), active.end(), k) == active.end()) show.push_back(k);
    std::sort(show.begin(), show.end());
    for (int i = 0; i < 2; ++i) {
      set_hidden(row[i], i >= static_cast<int>(show.size()));
      if (i >= static_cast<int>(show.size())) continue;
      const int k = show[i];
      const std::string at = timeutil::hm12(sc.slot_min[k]);
      if (std::find(active.begin(), active.end(), k) == active.end()) {
        set_row(i, k, icon::ring, col::kDim, "Off", true);
        continue;
      }
      const DoseOccurrence* o = nullptr;
      for (const auto& d : today)
        if (d.slot == k) o = &d;
      if (!o)
        set_row(i, k, icon::ring, col::kMuted, at, false);
      else if (o->state == DoseState::Taken)
        set_row(i, k, icon::okc, col::kOk, timeutil::time12(o->taken_at), false);
      else if (o->state == DoseState::Missed)
        set_row(i, k, icon::err, col::kMedium, "Missed", false);
      else
        set_row(i, k, icon::clock, col::kMuted, at, false);
    }
  }

  void refresh() override {
    Hub& h = *ctx().hub;
    const bool ban = banner_on();
    if (banner_ != static_cast<int>(ban)) {
      banner_ = ban;
      layout(ban);
    }
    refresh_glucose(h, ban);
    refresh_temp(h, ban);
    refresh_doses(h, ban);
  }
};

// ------------------------------------------------------------------ lists

// The column on the right of the Glucose and Insulin pages.
struct SideList {
  lv_obj_t *head, *count, *list, *empty;
  void create(lv_obj_t* root, const char* title, const char* none) {
    head = text(root, &nx_s20, col::kText, 426, 0, title);
    count = text(root, &nx_r18, col::kMuted, 30, 0, "", At::Right);
    list = box(root, 420, 0, 256, 100);
    scroll_y(list);
    empty = para(root, &nx_r18, col::kMuted, 426, 0, 244, none, 25);
  }
  void layout(int y, int bottom) {
    place(head, 426, y + 27);
    place(count, -30, y + 26);
    lv_obj_set_y(list, y + 40);
    lv_obj_set_height(list, bottom - y - 40);
    place(empty, 426, y + 62);
  }
  lv_obj_t* row(int i) {
    lv_obj_t* r = tile(list, 0, i * 70, 256, 62, pal::kGrey.bg, kRadiusIn);
    return r;
  }
};

struct GlucoseScreen : ScreenView {
  struct Row {
    lv_obj_t *box, *when, *state, *pill, *value;
  };
  lv_obj_t *data, *chart, *none, *n_text, *n_btn, *n_icon, *n_head;
  SideList side;
  TimePlot plot;
  std::vector<Row> rows;
  std::string key;
  int banner_ = -1;

  void build(lv_obj_t* parent) override {
    root = box(parent, 0, 0, kPanelW, kH);
    data = box(root, 0, 0, kPanelW, kH);
    chart = tile(data, 24, kTop, 384, 392, pal::kGrey.bg);
    text(chart, &nx_s20, col::kText, 20, 35, "Last 24 hours");
    text(chart, &nx_r18, col::kMuted, 20, 34, "Target 70 to 180", At::Right);
    side.create(data, "Readings", "");
    name(side.list, "glucose.list");
    // Before the first reading.
    none = tile(root, 24, kTop, 652, 392, pal::kGrey.bg);
    n_icon = icon_at(none, &nx_i48, 0x7C93B2, 302, 78, icon::drop);
    n_head = text(none, &nx_s28, col::kText, 0, 166, "No readings yet", At::Center);
    n_text = para(none, &nx_r20, col::kMuted, 0, 209, 440, "", 28);
    lv_obj_set_style_align(n_text, LV_ALIGN_TOP_MID, 0);
    lv_obj_set_style_text_align(n_text, LV_TEXT_ALIGN_CENTER, 0);
    n_btn = button(none, "Pair meter", 216, 259, 220, 64, Kind::Primary);
    lv_obj_add_event_cb(n_btn, [](lv_event_t*) {
      show_settings(SettingsPage::Meter);
      ctx().hub->pair_start();
      open_pair_list();
    }, LV_EVENT_CLICKED, nullptr);
    name(n_btn, "glucose.pair");
  }

  void layout(bool ban) {
    const int y = ban ? kTopBanner : kTop, h = kBottom - y;
    lv_obj_set_y(chart, y);
    lv_obj_set_height(chart, h);
    plot.create(chart, 16, 47, 352, h - 64, col::kText, col::kPrimary, 2);
    side.layout(y, kBottom);
    lv_obj_set_y(none, y);
    lv_obj_set_height(none, h);
    const int up = ban ? 58 : 0;
    place(n_icon, 302, 126 - up);
    place(n_head, 0, 166 - up);
    place(n_text, 0, 209 - up);
    lv_obj_set_y(n_btn, 259 - up);
    key.clear();
  }

  void refresh() override {
    Hub& h = *ctx().hub;
    const Settings& s = h.settings();
    const WallTime now = h.now();
    if (banner_ != static_cast<int>(banner_on())) {
      banner_ = banner_on();
      layout(banner_);
    }
    const std::string k = readings_key(h) + ":" + std::to_string(now / 60) + (h.meter_bonded() ? "b" : "-");
    if (k == key) return;
    key = k;
    const auto& rd = h.readings();
    set_hidden(none, !rd.empty());
    set_hidden(data, rd.empty());
    if (rd.empty()) {
      set_hidden(n_btn, h.meter_bonded());
      set_text(n_text, h.meter_bonded() ? "Test on the meter and the result shows here."
                                        : "Test on the meter and the result shows here. If the meter is new, pair it first.");
      return;
    }
    set_text(side.count, std::to_string(rd.size()) + " saved");
    plot.set_range(now, 40, 400);
    plot.set_band(70, 180, pal::kGreen.bg);
    plot.set_limits({{static_cast<float>(s.glucose_low), 0xC4372C},
                     {180.0f, 0x5C9E58},
                     {static_cast<float>(s.glucose_high), 0xE08A1E}});
    plot.set_points(glucose_points(h, now - kDay, now), true);

    const size_t n = std::min<size_t>(rd.size(), 50);
    while (rows.size() < n) {
      Row r;
      r.box = side.row(static_cast<int>(rows.size()));
      r.when = text(r.box, &nx_s18, col::kText, 12, 26);
      r.state = text(r.box, &nx_r18, col::kMuted, 12, 48);
      r.pill = tile(r.box, 184, 10, 64, 42, 0, 6);
      r.value = text(r.pill, &nx_s26, 0, 0, 30, "", At::Center);
      rows.push_back(r);
    }
    for (size_t i = 0; i < rows.size(); ++i) {
      set_hidden(rows[i].box, i >= n);
      if (i >= n) continue;
      const GlucoseReading& r = rd[rd.size() - 1 - i];  // newest first
      const GlucoseStatus st = glucose_status(r.mgdl, s.glucose_low, s.glucose_high);
      const Pal p = r.control ? pal::kNotice : glucose_pal(st);
      set_text(rows[i].when, list_when(r.meter_time, now));
      set_text(rows[i].state, r.control ? "Control solution" : glucose_status_text(st));
      set_text(rows[i].value, glucose_display(r.mgdl));
      set_color(rows[i].value, p.fg);
      set_bg(rows[i].pill, p.bg);
    }
  }
};

// ------------------------------------------------------------------ Insulin

struct InsulinScreen : ScreenView {
  struct Row {
    lv_obj_t *box, *when, *ago;
  };
  lv_obj_t *chart, *now_lab;
  SideList side;
  TimePlot plot;
  std::vector<Row> rows;
  std::string key;
  int banner_ = -1;

  void build(lv_obj_t* parent) override {
    root = box(parent, 0, 0, kPanelW, kH);
    chart = tile(root, 24, kTop, 384, 392, pal::kBlue.bg);
    icon_at(chart, &nx_i24, pal::kBlue.fg, 20, 15, icon::temp);
    text(chart, &nx_s20, pal::kBlue.fg, 52, 33, "Insulin temperature");
    text(chart, &nx_r18, pal::kBlue.fg, 20, 59, "Last 24 hours");
    now_lab = text(chart, &nx_m32, pal::kBlue.fg, 20, 50, "", At::Right);
    side.create(root, "Injections", "None yet. Tap Record injection on Home after each one.");
    name(side.list, "insulin.list");
    name(now_lab, "insulin.temp");
  }

  void layout(bool ban) {
    const int y = ban ? kTopBanner : kTop, h = kBottom - y;
    lv_obj_set_y(chart, y);
    lv_obj_set_height(chart, h);
    plot.create(chart, 16, 75, 352, h - 92, pal::kBlue.fg, col::kPrimary, 3);
    side.layout(y, kBottom);
    key.clear();
  }

  void refresh() override {
    Hub& h = *ctx().hub;
    const WallTime now = h.now();
    if (banner_ != static_cast<int>(banner_on())) {
      banner_ = banner_on();
      layout(banner_);
    }
    const auto& hist = h.temp().history();
    const std::string val = h.temp().has_value() ? f1(h.temp().value()) + kDegC : "--";
    set_text(now_lab, val);
    const std::string k = std::to_string(h.injections().size()) + ":" + std::to_string(hist.size()) + ":" +
                          std::to_string(now / 60);
    if (k == key) return;
    key = k;
    std::vector<TimePlot::Pt> pts;
    float lo = 0, hi = 34;  // wider if it was colder or hotter than that
    for (const auto& p : hist)
      if (p.t >= now - kDay) {
        pts.push_back({p.t, p.c, col::kPrimary, false, true});
        lo = std::min(lo, p.c - 2);
        hi = std::max(hi, p.c + 2);
      }
    plot.set_range(now, lo, hi);
    plot.set_band(2, 30, 0xEAF3FE);
    plot.set_limits({{2.0f, 0xC4372C}, {30.0f, 0xC4372C}});
    plot.set_points(pts, false);

    const auto& inj = h.injections();
    set_text(side.count, std::to_string(inj.size()) + " recorded");
    set_hidden(side.empty, !inj.empty());
    const size_t n = std::min<size_t>(inj.size(), 30);
    while (rows.size() < n) {
      Row r;
      r.box = side.row(static_cast<int>(rows.size()));
      icon_at(r.box, &nx_i28, col::kOk, 15, 17, icon::okc);
      r.when = text(r.box, &nx_s18, col::kText, 54, 26);
      r.ago = text(r.box, &nx_r18, col::kMuted, 54, 48);
      rows.push_back(r);
    }
    for (size_t i = 0; i < rows.size(); ++i) {
      set_hidden(rows[i].box, i >= n);
      if (i >= n) continue;
      const WallTime t = inj[inj.size() - 1 - i];
      set_text(rows[i].when, list_when(t, now));
      set_text(rows[i].ago, timeutil::ago(t, now));
    }
  }
};

}  // namespace

ScreenView* make_home() { return new Home(); }
ScreenView* make_glucose() { return new GlucoseScreen(); }
ScreenView* make_insulin() { return new InsulinScreen(); }

}  // namespace ui
