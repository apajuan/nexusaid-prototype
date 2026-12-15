#include "glucose.h"

#include <cmath>
#include <cstdio>

#include "config_defaults.h"

bool sfloat_to_double(uint16_t raw, double& out) {
  // Special values (IEEE 11073-20601): NaN 0x07FF, NRes 0x0800, +INF 0x07FE,
  // -INF 0x0802, reserved 0x0801.
  if (raw == 0x07FF || raw == 0x0800 || raw == 0x07FE || raw == 0x0802 || raw == 0x0801) return false;
  int mantissa = raw & 0x0FFF;
  int exponent = (raw >> 12) & 0x0F;
  if (mantissa >= 0x0800) mantissa -= 0x1000;
  if (exponent >= 0x08) exponent -= 0x10;
  out = mantissa * std::pow(10.0, exponent);
  return true;
}

static uint16_t make_sfloat(int mantissa, int exponent) {
  return static_cast<uint16_t>(((exponent & 0x0F) << 12) | (mantissa & 0x0FFF));
}

uint16_t mgdl_to_sfloat_kgl(int mgdl) {
  // mg/dL = kg/L * 100000, so kg/L = mgdl * 10^-5. Mantissa must fit 12 bits signed.
  int m = mgdl, e = -5;
  while (m > 2047) {
    m = (m + 5) / 10;
    ++e;
  }
  return make_sfloat(m, e);
}

uint16_t mmol_to_sfloat_moll(double mmol) {
  // mol/L = mmol * 10^-3, keep one decimal: mantissa = mmol*10, exponent -4.
  int m = static_cast<int>(std::lround(mmol * 10.0));
  return make_sfloat(m, -4);
}

namespace {
uint16_t u16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
}  // namespace

bool parse_glucose_measurement(const uint8_t* p, size_t n, GlucoseMeasurement& m, std::string* err) {
  auto fail = [&](const char* why) {
    if (err) *err = why;
    return false;
  };
  if (n < 10) return fail("too short");
  m = GlucoseMeasurement{};
  const uint8_t flags = p[0];
  const bool has_offset = flags & 0x01;
  const bool has_conc = flags & 0x02;
  m.unit_mol = flags & 0x04;
  m.has_status = flags & 0x08;
  m.context_follows = flags & 0x10;
  size_t i = 1;
  m.seq = u16(p + i);
  i += 2;
  m.base_time.year = u16(p + i);
  m.base_time.month = p[i + 2];
  m.base_time.day = p[i + 3];
  m.base_time.hour = p[i + 4];
  m.base_time.minute = p[i + 5];
  m.base_time.second = p[i + 6];
  i += 7;
  if (!timeutil::valid_civil(m.base_time)) return fail("bad base time");
  if (has_offset) {
    if (n < i + 2) return fail("missing time offset");
    m.time_offset_min = static_cast<int16_t>(u16(p + i));
    i += 2;
  }
  m.meter_time = timeutil::from_civil(m.base_time) + static_cast<WallTime>(m.time_offset_min) * kMinute;
  if (has_conc) {
    if (n < i + 3) return fail("missing concentration");
    double v;
    if (sfloat_to_double(u16(p + i), v)) {
      m.has_value = true;
      m.raw_value = v;
      m.mgdl = m.unit_mol ? v * 1000.0 * kMgdlPerMmol : v * 100000.0;
    }
    m.type = p[i + 2] & 0x0F;
    m.location = (p[i + 2] >> 4) & 0x0F;
    i += 3;
  }
  if (m.has_status) {
    if (n < i + 2) return fail("missing status");
    m.status = u16(p + i);
    i += 2;
  }
  return true;
}

std::vector<uint8_t> build_glucose_measurement(uint16_t seq, const Civil& t, int mgdl, bool control,
                                               int16_t offset_min, bool as_mol) {
  std::vector<uint8_t> b;
  uint8_t flags = 0x02;  // concentration + type present
  if (offset_min) flags |= 0x01;
  if (as_mol) flags |= 0x04;
  b.push_back(flags);
  b.push_back(seq & 0xFF);
  b.push_back(seq >> 8);
  b.push_back(t.year & 0xFF);
  b.push_back(t.year >> 8);
  b.push_back(static_cast<uint8_t>(t.month));
  b.push_back(static_cast<uint8_t>(t.day));
  b.push_back(static_cast<uint8_t>(t.hour));
  b.push_back(static_cast<uint8_t>(t.minute));
  b.push_back(static_cast<uint8_t>(t.second));
  if (offset_min) {
    b.push_back(static_cast<uint16_t>(offset_min) & 0xFF);
    b.push_back(static_cast<uint16_t>(offset_min) >> 8);
  }
  uint16_t sf = as_mol ? mmol_to_sfloat_moll(mgdl / kMgdlPerMmol) : mgdl_to_sfloat_kgl(mgdl);
  b.push_back(sf & 0xFF);
  b.push_back(sf >> 8);
  const uint8_t type = control ? 0x0A : 0x01;  // control solution / capillary whole blood
  const uint8_t loc = control ? 0x0F : 0x01;   // not available / finger
  b.push_back(static_cast<uint8_t>((loc << 4) | type));
  return b;
}

namespace racp {
std::vector<uint8_t> request_from(uint32_t from_seq) {
  if (from_seq == 0) return {kReportStored, kOpAll};
  uint16_t s = static_cast<uint16_t>(from_seq > 0xFFFF ? 0xFFFF : from_seq);
  return {kReportStored, kOpGreaterEq, kFilterSeq, static_cast<uint8_t>(s & 0xFF), static_cast<uint8_t>(s >> 8)};
}
bool parse_response(const uint8_t* p, size_t n, Response& r) {
  if (n < 2) return false;
  r = Response{};
  r.opcode = p[0];
  if (r.opcode == kResponse) {
    if (n < 4) return false;
    r.req_opcode = p[2];
    r.code = p[3];
    return true;
  }
  if (r.opcode == kNumberResponse) {
    if (n < 4) return false;
    r.count = u16(p + 2);
    return true;
  }
  return false;
}
}  // namespace racp

GlucoseReading reading_from_measurement(const GlucoseMeasurement& m, WallTime rx_time, bool rx_valid,
                                        MonoMs rx_mono) {
  GlucoseReading r;
  r.seq = m.seq;
  r.mgdl = static_cast<int>(std::lround(m.mgdl));
  r.control = m.is_control();
  r.meter_time = m.meter_time;
  r.rx_time = rx_valid ? rx_time : 0;
  r.rx_time_valid = rx_valid;
  r.rx_mono = rx_mono;
  // Without a hub clock we cannot judge; prefer raising the alarm.
  r.stale_on_arrival = rx_valid && (rx_time - m.meter_time) > cfg::kGlucoseMaxAgeMin * kMinute;
  if (m.unit_mol) {
    char b[32];
    snprintf(b, sizeof b, "%.1f mmol/L", m.raw_value * 1000.0);
    r.src = b;
  }
  return r;
}

std::string glucose_display(int mgdl) {
  if (mgdl < cfg::kDisplayLoBelow) return "LO";
  if (mgdl > cfg::kDisplayHiAbove) return "HI";
  return std::to_string(mgdl);
}

GlucoseStatus glucose_status(int v, int lo, int hi) {
  if (v < lo) return GlucoseStatus::Low;
  if (v > hi) return GlucoseStatus::High;
  if (v > cfg::kAboveTargetMgdl) return GlucoseStatus::AboveTarget;
  return GlucoseStatus::InTarget;
}

const char* glucose_status_text(GlucoseStatus s) {
  switch (s) {
    case GlucoseStatus::Low: return "Low";
    case GlucoseStatus::High: return "High";
    case GlucoseStatus::AboveTarget: return "Above target";
    default: return "In target";
  }
}

const GlucoseReading* alarm_reading(const std::vector<GlucoseReading>& v, WallTime now, bool now_valid,
                                    MonoMs now_mono, bool test_mode) {
  const int64_t max_s = cfg::kGlucoseMaxAgeMin * kMinute;
  for (auto it = v.rbegin(); it != v.rend(); ++it) {
    // A control reading only counts if it came in while test mode was on and
    // test mode is still on. One taken before test mode never alarms later.
    if (it->control && !(test_mode && it->test_mode)) continue;
    // Newest eligible-type reading decides. An older one never stands in for it.
    int64_t age_s;
    if (it->rx_mono >= 0)
      age_s = (now_mono - it->rx_mono) / 1000;
    else if (now_valid && it->rx_time_valid)
      age_s = now - it->rx_time;
    else
      return nullptr;
    if (age_s < 0 || age_s >= max_s) return nullptr;
    if (cfg::kRejectStaleOnArrival && it->stale_on_arrival) return nullptr;
    return &*it;
  }
  return nullptr;
}
