#include "virtual_board.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <deque>
#include <fstream>
#include <sstream>

#include "fake_idf/fake_idf.h"

namespace vb {

namespace {
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kVbe = 0.7;              // silicon base-emitter drop
constexpr double kWeakPullupOhm = 45000;  // ESP32-S3 internal pull-up, typical (datasheet)
constexpr double kGpioMaxMa = 20;         // ESP32-S3 GPIO drive we allow ourselves
constexpr double kHfeMin = 80;            // 2N5551 minimum gain at 10 mA (datasheet)
constexpr double kI2cSinkMaxMa = 3;       // I2C standard and fast mode: 3 mA sink
std::string fmt(const char* f, double a, double b = 0, double c = 0) {
  char buf[160];
  snprintf(buf, sizeof buf, f, a, b, c);
  return buf;
}

// days since 2000-01-01 <-> civil (H. Hinnant's algorithm, shifted to 2000)
int64_t days_from_civil(int y, int m, int d) {
  y -= m <= 2;
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + static_cast<int64_t>(doe) - 719468 - 10957;
}
void civil_from_days(int64_t z, int& y, int& m, int& d) {
  z += 719468 + 10957;
  const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
  const unsigned doe = static_cast<unsigned>(z - era * 146097);
  const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  y = static_cast<int>(yoe) + static_cast<int>(era) * 400;
  const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const unsigned mp = (5 * doy + 2) / 153;
  d = static_cast<int>(doy - (153 * mp + 2) / 5 + 1);
  m = static_cast<int>(mp < 10 ? mp + 3 : mp - 9);
  y += m <= 2;
}
uint8_t bcd(int v) { return static_cast<uint8_t>(((v / 10) << 4) | (v % 10)); }
int unbcd(uint8_t v) { return (v >> 4) * 10 + (v & 0x0F); }

uint8_t crc8(const uint8_t* d, int n) {  // Sensirion, written out again on purpose
  uint8_t c = 0xFF;
  for (int i = 0; i < n; ++i) {
    c ^= d[i];
    for (int b = 0; b < 8; ++b) c = (c & 0x80) ? static_cast<uint8_t>((c << 1) ^ 0x31) : static_cast<uint8_t>(c << 1);
  }
  return c;
}
}  // namespace

static bool is_sht(const Part& p) { return p.model == "sht4x_module" || p.model == "sht31_module"; }

Board& board() {
  static Board b;
  return b;
}

void Board::fault(const std::string& msg) {
  if (fault_set_.insert(msg).second) faults_.push_back(msg);
}

bool Board::load(const std::string& path) {
  std::ifstream f(path);
  if (!f) return false;
  std::string line;
  while (std::getline(f, line)) {
    std::istringstream s(line);
    std::string rec;
    s >> rec;
    if (rec == "PART") {
      Part p;
      s >> p.name >> p.model;
      parts_.push_back(p);
    } else if (rec == "PARAM" || rec == "PIN") {
      std::string name;
      s >> name;
      auto it = std::find_if(parts_.begin(), parts_.end(), [&](const Part& p) { return p.name == name; });
      if (it == parts_.end()) continue;
      if (rec == "PARAM") {
        std::string k;
        double v;
        s >> k >> v;
        it->param[k] = v;
      } else {
        std::string pin, net, kind, vmax, vout;
        s >> pin >> net >> kind >> vmax >> vout;
        it->net[pin] = net;
        it->kind[pin] = kind;
        if (vmax != "-") it->vmax[pin] = std::stod(vmax);
        if (!vout.empty() && vout != "-") it->vout[pin] = std::stod(vout);
      }
    } else if (rec == "WIRE") {
      Wire w;
      s >> w.cable >> w.pin >> w.a >> w.b >> w.signal;
      wires_.push_back(w);
    } else if (rec == "CABLE") {
      std::string n;
      double len, pf, ohm;
      s >> n >> len >> pf >> ohm;
      cable_len_[n] = len;
      cable_pf_[n] = pf;
      cable_ohm_[n] = ohm;
    } else if (rec == "BUSPF") {
      std::string n;
      double pf;
      s >> n >> pf;
      bus_pf_[n] = pf;
    }
  }
  // A new DS3231 module: oscillator-stopped flag set, 32 kHz output on.
  rtc.reg[0x0E] = 0x1C;
  rtc.reg[0x0F] = 0x88;
  rtc.secs = 0;
  evaluate();
  return !parts_.empty();
}

const Part* Board::part(const std::string& name) const {
  for (auto& p : parts_)
    if (p.name == name) return &p;
  return nullptr;
}

std::vector<const Part*> Board::parts_of(const std::string& model) const {
  std::vector<const Part*> v;
  for (auto& p : parts_)
    if (p.model == model) v.push_back(&p);
  return v;
}

std::string Board::find(std::map<std::string, std::string>& uf, const std::string& n) {
  auto it = uf.find(n);
  if (it == uf.end()) {
    uf[n] = n;
    return n;
  }
  std::string r = n;
  while (uf[r] != r) r = uf[r];
  return r;
}

void Board::join(std::map<std::string, std::string>& uf, const std::string& a, const std::string& b) {
  if (a == "NC" || b == "NC") return;
  std::string ra = find(uf, a), rb = find(uf, b);
  if (ra != rb) uf[rb] = ra;
}

std::string Board::node(const std::string& net) {
  if (net.empty() || net == "NC") return "";
  return find(uf_node_, net);
}
std::string Board::pnode(const std::string& net) {
  if (net.empty() || net == "NC") return "";
  return find(uf_pnode_, net);
}

double Board::volts(const std::string& net) {
  std::string n = pnode(net);
  if (n.empty()) return kNaN;
  if (n == gnd_) return 0;
  auto it = v_.find(n);
  return it == v_.end() ? kNaN : it->second;
}

bool Board::grounded(const std::string& net) { return !net.empty() && net != "NC" && pnode(net) == gnd_; }

std::string Board::hub_net(int gpio) const {
  for (auto& p : parts_)
    if (p.model == "esp32s3_board") {
      auto it = p.net.find("GPIO" + std::to_string(gpio));
      if (it != p.net.end() && it->second != "NC") return it->second;
    }
  return "";
}

std::set<int> Board::hub_wired_gpios() const {
  std::set<int> s;
  for (auto& p : parts_)
    if (p.model == "esp32s3_board")
      for (auto& [pin, net] : p.net)
        if (pin.rfind("GPIO", 0) == 0 && net != "NC") s.insert(std::stoi(pin.substr(4)));
  return s;
}

bool Board::powered(const Part& p) {
  double v = kNaN;
  bool gnd = false, has_gnd = false;
  for (auto& [pin, kind] : p.kind) {
    if (kind == "power_in") v = volts(p.net.at(pin));
    if (kind == "ground") {
      has_gnd = true;
      gnd = grounded(p.net.at(pin));
      if (!gnd) break;
    }
  }
  if (std::isnan(v) || !has_gnd || !gnd) return false;
  if (p.param.count("vrange.0") && (v < p.p("vrange.0") || v > p.p("vrange.1"))) return false;
  return true;
}

void Board::evaluate() {
  uf_node_.clear();
  for (auto& w : wires_)
    if (!unplugged.count(w.cable)) join(uf_node_, w.a, w.b);
  uf_pnode_ = uf_node_;
  for (auto& p : parts_) {
    bool conductor = p.model == "fuse" || p.model == "shunt" || (p.model == "switch" && switch_on);
    if (conductor && p.has("1") && p.has("2")) join(uf_pnode_, p.net.at("1"), p.net.at("2"));
    if (p.model == "protector" && p.has("B+") && p.has("OUT+") && p.has("B-") && p.has("OUT-")) {
      // Cell at B+/B-, kit at OUT+/OUT-: the board then passes current both ways.
      join(uf_pnode_, p.net.at("B+"), p.net.at("OUT+"));
      join(uf_pnode_, p.net.at("B-"), p.net.at("OUT-"));
      if (node(p.net.at("B-")) == node(p.net.at("OUT-")))
        fault("Protection bypassed: " + p.name + " B- and OUT- are joined by a wire");
      if (node(p.net.at("B+")) == node(p.net.at("OUT+")))
        fault(p.name + " B+ and OUT+ are on the same wire");
      for (auto* b : parts_of("battery"))
        if (b->has("-") && node(b->net.at("-")) != node(p.net.at("B-")))
          fault("Protection bypassed: cell minus is not on " + p.name + " B-");
    }
  }
  v_.clear();
  hub_on_ = false;
  gnd_ = pnode("GND");
  for (auto* b : parts_of("battery"))
    if (b->has("-")) gnd_ = pnode(b->net.at("-"));

  auto source = [&](const std::string& net, double v, const std::string& who) {
    std::string n = pnode(net);
    if (n.empty()) return;
    if (n == gnd_) {
      fault("Short circuit: " + who + " is wired straight to ground");
      return;
    }
    auto it = v_.find(n);
    if (it != v_.end() && std::fabs(it->second - v) > 0.05)
      fault("Short circuit: " + who + " (" + fmt("%.1f V", v) + ") meets another supply (" +
            fmt("%.1f V", it->second) + ")");
    else
      v_[n] = v;
  };
  for (int pass = 0; pass < 4; ++pass) {
    for (auto* b : parts_of("battery"))
      if (b->has("+") && grounded(b->net.at("-"))) source(b->net.at("+"), pack_v, b->name + " +");
    for (auto* p : parts_of("ip5306")) {
      double vin = volts(p->net.at("BAT+"));
      if (!std::isnan(vin) && vin >= p->p("uvlo_v", 3.0) && grounded(p->net.at("BAT-")) && grounded(p->net.at("GND")))
        source(p->net.at("VOUT"), 5.1, p->name + " 5 V output");
    }
    for (auto* h : parts_of("esp32s3_board")) {
      double vb = volts(h->net.at("VBUS"));
      if (!std::isnan(vb) && vb > h->vmax.at("VBUS")) fault(h->name + " VBUS gets " + fmt("%.1f V", vb) + ": board damaged");
      bool gnd = false;
      for (auto& [pin, kind] : h->kind)
        if (kind == "ground" && grounded(h->net.at(pin))) gnd = true;
      if (!std::isnan(vb) && vb >= 4.4 && vb <= h->vmax.at("VBUS") && gnd) {
        hub_on_ = true;
        for (auto& [pin, kind] : h->kind)
          if (kind == "power_out") {
            double vo = h->vout.count(pin) ? h->vout.at(pin) : 3.3;
            source(h->net.at(pin), vo, h->name + " " + pin + " pin");
          }
      }
    }
  }

  // Voltage limits on every pin, and on every GPIO we wire.
  for (auto& p : parts_)
    for (auto& [pin, vm] : p.vmax) {
      double v = volts(p.net.at(pin));
      if (!std::isnan(v) && v > vm + 0.01)
        fault(p.name + "." + pin + " gets " + fmt("%.1f V", v) + " (its limit is " + fmt("%.1f V", vm) + ")");
    }
  for (auto* h : parts_of("esp32s3_board"))
    for (int g : hub_wired_gpios()) {
      std::string who;
      std::string net = hub_net(g);
      if (!std::isnan(volts(net)) || grounded(net)) fault("GPIO" + std::to_string(g) + " is wired straight to a supply or ground");
      double v = max_pull_volts(net, &who);
      if (v > h->p("gpio_max_v", 3.6) + 0.01)
        fault("GPIO" + std::to_string(g) + " is pulled up to " + fmt("%.1f V", v) + " by " + who + " (ESP32-S3 limit " +
              fmt("%.1f V", h->p("gpio_max_v", 3.6)) + ")");
    }
  // Modules outside their supply range.
  for (auto& p : parts_)
    if (p.param.count("vrange.0"))
      for (auto& [pin, kind] : p.kind)
        if (kind == "power_in") {
          double v = volts(p.net.at(pin));
          if (!std::isnan(v) && (v < p.p("vrange.0") - 0.01 || v > p.p("vrange.1") + 0.01))
            fault(p.name + " supply is " + fmt("%.1f V", v) + ", outside " + fmt("%.1f", p.p("vrange.0")) + " to " +
                  fmt("%.1f V", p.p("vrange.1")));
        }
}

double Board::max_pull_volts(const std::string& net, std::string* who) {
  std::string n = node(net);
  double best = 0;
  if (n.empty()) return 0;
  for (auto& p : parts_) {
    if (p.param.count("pullup_ohm")) {
      for (auto& [pin, kind] : p.kind)
        if ((kind == "i2c_sda" || kind == "i2c_scl") && node(p.net.at(pin)) == n) {
          for (auto& [pp, kk] : p.kind)
            if (kk == "power_in") {
              double v = volts(p.net.at(pp));
              if (!std::isnan(v) && v > best) {
                best = v;
                if (who) *who = p.name + "'s own pull-up";
              }
            }
        }
    }
    if (p.model == "resistor" && p.has("1") && p.has("2")) {
      for (int k = 0; k < 2; ++k) {
        std::string a = p.net.at(k ? "2" : "1"), b = p.net.at(k ? "1" : "2");
        if (node(a) == n) {
          double v = volts(b);
          if (!std::isnan(v) && v > best) {
            best = v;
            if (who) *who = p.name;
          }
        }
      }
    }
  }
  return best;
}

// ---------------------------------------------------------------- I2C

I2cHealth Board::i2c_health(int sda, int scl, uint32_t hz, bool internal_pu) {
  I2cHealth h;
  h.ok = true;
  const double rise_limit = hz <= 100000 ? 1000 : 300;
  for (int line = 0; line < 2; ++line) {
    int g = line ? scl : sda;
    const char* name = line ? "SCL" : "SDA";
    std::string net = hub_net(g);
    std::string n = net.empty() ? "" : node(net);
    double G = 0, Gfar = 0, I = 0, C = bus_pf_.count("HUB") ? bus_pf_["HUB"] : 10;
    if (internal_pu && hub_on_) {
      G += 1 / kWeakPullupOhm;
      I += 3.3 / kWeakPullupOhm;
    }
    if (shared_gpio(g) && hub_on_) {  // the board's own pull-up on its I2C bus
      for (auto* hp : parts_of("esp32s3_board")) {
        double r = hp->p("board_pullup_ohm", 0);
        if (r > 0) {
          G += 1 / r;
          I += 3.3 / r;
        }
      }
    }
    if (!n.empty()) {
      for (auto& p : parts_) {
        bool on_line = false;
        for (auto& [pin, pn] : p.net)
          if (pn != "NC" && node(pn) == n) on_line = true;
        if (on_line && p.model != "esp32s3_board" && bus_pf_.count(p.name)) C += bus_pf_[p.name];
        if (p.param.count("pullup_ohm")) {
          for (auto& [pin, kind] : p.kind)
            if ((kind == "i2c_sda" || kind == "i2c_scl") && node(p.net.at(pin)) == n) {
              double v = kNaN;
              bool gnd = false;
              for (auto& [pp, kk] : p.kind) {
                if (kk == "power_in") v = volts(p.net.at(pp));
                if (kk == "ground") gnd = grounded(p.net.at(pp));
              }
              if (std::isnan(v) && !gnd) continue;  // module fully cut off: its pull-up floats
              if (std::isnan(v)) v = 0;             // unpowered module: its pull-up drags the line down
              G += 1 / p.p("pullup_ohm");
              if (v > 0 && p.p("pullup_chip_ohm") > 0) Gfar += 1 / p.p("pullup_chip_ohm");  // behind its level shifter
              I += v / p.p("pullup_ohm");
            }
        }
        if (p.model == "resistor" && p.has("1") && p.has("2"))
          for (int k = 0; k < 2; ++k) {
            std::string a = p.net.at(k ? "2" : "1"), b = p.net.at(k ? "1" : "2");
            if (node(a) == n) {
              double v = volts(b);
              if (!std::isnan(v)) {
                G += 1 / p.p("value_ohm");
                I += v / p.p("value_ohm");
              }
            }
          }
      }
      for (auto& w : wires_)
        if (!unplugged.count(w.cable) && w.a != "NC" && node(w.a) == n) C += cable_pf_[w.cable] * cable_len_[w.cable];
    }
    if (G == 0) {
      h.ok = false;
      h.why = std::string(name) + " (GPIO" + std::to_string(g) + ") has no pull-up resistor";
      return h;
    }
    double R = 1 / G, V = I / G;
    double rise = 0.8473 * R * C * 1e-3;  // ns: 30 % to 70 %, R in ohm, C in pF
    h.pull_r = std::max(h.pull_r, R);
    h.cap_pf = std::max(h.cap_pf, C);
    h.rise_ns = std::max(h.rise_ns, rise);
    h.high_v = line == 0 ? V : std::min(h.high_v, V);
    const double sink = (V - 0.4) * (G + Gfar) * 1000;  // at the 0.4 V the I2C spec allows for a low
    h.sink_ma = std::max(h.sink_ma, sink);
    if (V < 0.75 * 3.3) {
      h.ok = false;
      h.why = std::string(name) + " only rises to " + fmt("%.2f V", V) +
              " (ESP32 needs 2.48 V to read high); something unpowered is dragging it down";
      return h;
    }
    if (rise > rise_limit) {
      h.ok = false;
      h.why = std::string(name) + " rise time " + fmt("%.0f ns", rise) + " is over the " + fmt("%.0f ns", rise_limit) + " limit";
      return h;
    }
    if (sink > kI2cSinkMaxMa) {
      h.ok = false;
      h.why = std::string(name) + " pull-ups too strong: " + fmt("%.1f mA", sink) + " to pull low (I2C limit 3 mA)";
      return h;
    }
  }
  return h;
}

int Board::sht_addr(const Part& p) { return static_cast<int>(p.p("i2c.0", 0x44)); }

std::vector<uint8_t> Board::i2c_responders(int sda, int scl) {
  std::vector<uint8_t> v;
  if (shared_gpio(sda) && shared_gpio(scl) && hub_on_)  // touch chip and expander on the board
    for (auto* hp : parts_of("esp32s3_board"))
      for (int i = 0; hp->param.count("board_i2c." + std::to_string(i)); ++i) {
        int a = static_cast<int>(hp->p("board_i2c." + std::to_string(i)));
        if (a != 0x14) v.push_back(static_cast<uint8_t>(a));  // GT911 picks 0x5D at reset
      }
  std::string ns = node(hub_net(sda)), nc = node(hub_net(scl));
  if (ns.empty() || nc.empty()) {
    std::sort(v.begin(), v.end());
    return v;
  }
  for (auto& p : parts_) {
    bool i2c = p.model == "ds3231_module" || is_sht(p) || p.model == "ina219_module";
    if (!i2c) continue;
    std::string ms, mc;
    for (auto& [pin, kind] : p.kind) {
      if (kind == "i2c_sda") ms = node(p.net.at(pin));
      if (kind == "i2c_scl") mc = node(p.net.at(pin));
    }
    if (ms == nc && mc == ns) {
      fault(p.name + ": SDA and SCL are crossed");
      continue;
    }
    if ((ms == ns) != (mc == nc)) {
      if (ms == ns || mc == nc) fault(p.name + ": only one of SDA/SCL reaches the ESP32");
      continue;
    }
    if (ms != ns) continue;
    if (!powered(p)) continue;
    if (p.model == "ds3231_module") {
      v.push_back(static_cast<uint8_t>(p.p("i2c.0", 0x68)));
      v.push_back(static_cast<uint8_t>(p.p("i2c.1", 0x57)));
    } else if (is_sht(p)) {
      v.push_back(static_cast<uint8_t>(sht_addr(p)));
    } else {
      v.push_back(static_cast<uint8_t>(p.p("i2c.0", 0x40)));
    }
  }
  std::sort(v.begin(), v.end());
  for (size_t i = 1; i < v.size(); ++i)
    if (v[i] == v[i - 1]) fault(fmt("Two parts answer at I2C address 0x%02X", v[i]));
  return v;
}

// ---- DS3231 model
void Board::rtc_tick() {
  rtc.secs += static_cast<double>(now_us - rtc.secs_at_us) / 1e6;
  rtc.secs_at_us = now_us;
}
void Board::rtc_load_regs() {
  int64_t t = static_cast<int64_t>(std::floor(rtc.secs));
  int64_t days = t / 86400, sod = t % 86400;
  int y, m, d;
  civil_from_days(days, y, m, d);
  rtc.reg[0] = bcd(static_cast<int>(sod % 60));
  rtc.reg[1] = bcd(static_cast<int>(sod / 60 % 60));
  rtc.reg[2] = bcd(static_cast<int>(sod / 3600));  // 24-hour mode
  rtc.reg[3] = static_cast<uint8_t>((days + 5) % 7 + 1);  // 2000-01-01 was a Saturday
  rtc.reg[4] = bcd(d);
  rtc.reg[5] = static_cast<uint8_t>(bcd(m) | (y >= 2100 ? 0x80 : 0));
  rtc.reg[6] = bcd(y % 100);
}
void Board::rtc_store_time() {
  int s = unbcd(rtc.reg[0] & 0x7F), mi = unbcd(rtc.reg[1] & 0x7F);
  int h = (rtc.reg[2] & 0x40) ? (unbcd(rtc.reg[2] & 0x1F) % 12 + ((rtc.reg[2] & 0x20) ? 12 : 0)) : unbcd(rtc.reg[2] & 0x3F);
  int d = unbcd(rtc.reg[4] & 0x3F), m = unbcd(rtc.reg[5] & 0x1F);
  int y = 2000 + unbcd(rtc.reg[6]) + ((rtc.reg[5] & 0x80) ? 100 : 0);
  rtc.secs = static_cast<double>(days_from_civil(y, m, d) * 86400 + h * 3600 + mi * 60 + s);
  rtc.secs_at_us = now_us;
}

// ---- INA219 model
double Board::pack_current_a() {
  // The blue board's charger feeds the cell before the INA219, so with the hub
  // on the INA219 still reads the hub's load, charger plugged in or not.
  if (!hub_on_) return 0;
  double ihub = 0, eff = 0.88;
  for (auto* h : parts_of("esp32s3_board")) ihub = h->p("current_5v_ma." + load_case) / 1000.0;
  for (auto* p : parts_of("ip5306")) eff = p->p("boost_eff", 0.88);
  return 5.1 * ihub / eff / pack_v;
}

// Voltage at a net on the battery's series path (cell -> fuse -> blue board -> shunt ->
// IP5306) with current i_a flowing; NaN if the net is not on that path.
double Board::path_volts(const std::string& net, double i_a) {
  const Part* bat = nullptr;
  const Part* pwr = nullptr;
  for (auto* b : parts_of("battery")) bat = b;
  for (auto* p : parts_of("ip5306")) pwr = p;
  if (!bat || !pwr || !bat->has("+")) return kNaN;
  std::string start = node(bat->net.at("+")), goal = node(pwr->net.at("BAT+")), want = node(net);
  if (want.empty()) return kNaN;
  double v = pack_v - i_a * bat->p("cell_ir_ohm", 0.07) / std::max(1.0, bat->p("cells", 1));
  // breadth-first search over fuse and shunt parts
  std::map<std::string, std::pair<std::string, double>> prev;  // node -> (from, ohms)
  std::deque<std::string> q{start};
  prev[start] = {"", 0};
  while (!q.empty()) {
    std::string a = q.front();
    q.pop_front();
    if (a == goal) break;
    for (auto& p : parts_) {
      const bool prot = p.model == "protector";
      const std::string t1 = prot ? "B+" : "1", t2 = prot ? "OUT+" : "2";
      if (!(prot || p.model == "fuse" || p.model == "shunt") || !p.has(t1) || !p.has(t2)) continue;
      double r = prot ? p.p("fet_ohm", 0.05) : p.model == "fuse" ? p.p("resistance_ohm", 0.025) : p.p("value_ohm", 0.1);
      for (int k = 0; k < 2; ++k) {
        std::string x = node(p.net.at(k ? t2 : t1)), y = node(p.net.at(k ? t1 : t2));
        if (x == a && !prev.count(y)) {
          prev[y] = {a, r};
          q.push_back(y);
        }
      }
    }
  }
  if (!prev.count(goal)) return kNaN;
  std::vector<std::pair<std::string, double>> path;
  for (std::string n = goal; !n.empty(); n = prev[n].first) path.push_back({n, prev[n].second});
  std::reverse(path.begin(), path.end());
  for (auto& [n, r] : path) {
    v -= i_a * r;
    if (n == want) return v;
  }
  return kNaN;
}

uint16_t Board::ina_shunt_reg(bool* ovf) {
  const Part* ip = nullptr;
  for (auto* p : parts_of("ina219_module")) ip = p;
  double i = pack_current_a();
  double a = path_volts(ip->net.at("VIN+"), i), b = path_volts(ip->net.at("VIN-"), i);
  double vsh = (std::isnan(a) || std::isnan(b)) ? 0 : a - b;
  int pga = (ina.reg[0] >> 11) & 3;
  double range = 0.040 * (1 << pga);
  *ovf = std::fabs(vsh) > range;
  vsh = std::clamp(vsh, -range, range);
  return static_cast<uint16_t>(static_cast<int16_t>(std::lround(vsh / 10e-6)));
}

uint16_t Board::ina_bus_reg(bool ovf) {
  const Part* ip = nullptr;
  for (auto* p : parts_of("ina219_module")) ip = p;
  double v = path_volts(ip->net.at("VIN-"), pack_current_a());
  if (std::isnan(v)) v = 0;
  double range = (ina.reg[0] & 0x2000) ? 32 : 16;
  v = std::clamp(v, 0.0, range);
  return static_cast<uint16_t>((std::lround(v / 0.004) << 3) | 0x2 | (ovf ? 1 : 0));
}

int Board::i2c_xfer(int sda, int scl, bool internal_pu, uint32_t hz, uint8_t addr, const uint8_t* w, size_t wn,
                    uint8_t* r, size_t rn) {
  evaluate();
  if (!hub_on_) return ESP_ERR_TIMEOUT;
  I2cHealth h = i2c_health(sda, scl, hz, internal_pu);
  if (!h.ok) {
    fault("I2C bus on GPIO" + std::to_string(sda) + "/" + std::to_string(scl) + ": " + h.why);
    return ESP_ERR_TIMEOUT;
  }
  auto who = i2c_responders(sda, scl);
  int n = static_cast<int>(std::count(who.begin(), who.end(), addr));
  if (n == 0) return ESP_ERR_NOT_FOUND;
  if (n > 1) return ESP_FAIL;
  // On-board chips (GT911, CH422G): acknowledge, read zeros.
  for (auto* hp : parts_of("esp32s3_board"))
    for (int i = 0; hp->param.count("board_i2c." + std::to_string(i)); ++i)
      if (addr == static_cast<int>(hp->p("board_i2c." + std::to_string(i))) && shared_gpio(sda)) {
        for (size_t k = 0; k < rn; ++k) r[k] = 0;
        return ESP_OK;
      }
  // Which part is it?
  const Part* dev = nullptr;
  for (auto& p : parts_) {
    if (p.model == "ds3231_module" && (addr == p.p("i2c.0", 0x68) || addr == p.p("i2c.1", 0x57))) dev = &p;
    if (is_sht(p) && addr == sht_addr(p)) dev = &p;
    if (p.model == "ina219_module" && addr == p.p("i2c.0", 0x40)) dev = &p;
  }
  if (!dev) return ESP_ERR_NOT_FOUND;

  if (dev->model == "ds3231_module") {
    if (addr != dev->p("i2c.0", 0x68)) {  // AT24C32 EEPROM: acknowledge, read blank
      for (size_t i = 0; i < rn; ++i) r[i] = 0xFF;
      return ESP_OK;
    }
    rtc_tick();
    rtc_load_regs();
    bool time_written = false;
    if (wn > 0) {
      rtc.ptr = static_cast<uint8_t>(w[0] % 0x13);
      for (size_t i = 1; i < wn; ++i) {
        if (rtc.ptr <= 6) time_written = true;
        rtc.reg[rtc.ptr] = w[i];
        rtc.ptr = static_cast<uint8_t>((rtc.ptr + 1) % 0x13);
      }
    }
    if (time_written) rtc_store_time();
    for (size_t i = 0; i < rn; ++i) {
      r[i] = rtc.reg[rtc.ptr];
      rtc.ptr = static_cast<uint8_t>((rtc.ptr + 1) % 0x13);
    }
    return ESP_OK;
  }

  if (dev->model == "sht4x_module") {  // one-byte commands; a second byte is not taken
    if (wn > 0) {
      sht.cmd = w[0];
      sht.started_us = now_us;
      for (uint8_t heat : {0x39, 0x32, 0x2F, 0x24, 0x1E, 0x15})
        if (w[0] == heat) fault("SHT4x: the firmware turned the sensor's heater on, so it reads too warm");
    }
    if (rn > 0) {
      const int64_t need = sht.cmd == 0xFD ? 8300 : sht.cmd == 0x89 ? 1000 : -1;  // longest time in the data sheet
      if (need < 0 || sht.started_us < 0 || now_us - sht.started_us < need) return ESP_ERR_NOT_FOUND;  // NACK
      double st = (temp_c + 45.0) / 175.0 * 65535.0, srh = (rh + 6.0) / 125.0 * 65535.0;
      uint16_t t = static_cast<uint16_t>(std::lround(std::clamp(st, 0.0, 65535.0)));
      uint16_t h2 = static_cast<uint16_t>(std::lround(std::clamp(srh, 0.0, 65535.0)));
      if (sht.cmd == 0x89) t = 0x1234, h2 = 0x5678;  // serial number
      uint8_t d[6] = {static_cast<uint8_t>(t >> 8), static_cast<uint8_t>(t), 0, static_cast<uint8_t>(h2 >> 8),
                      static_cast<uint8_t>(h2), 0};
      d[2] = crc8(d, 2);
      d[5] = crc8(d + 3, 2);
      for (size_t i = 0; i < rn; ++i) r[i] = i < 6 ? d[i] : 0xFF;
      sht.started_us = -1;
    }
    return ESP_OK;
  }

  if (dev->model == "sht31_module") {
    if (wn == 2 && w[0] == 0xF3 && w[1] == 0x2D && rn == 3) {  // status register
      r[0] = 0x80, r[1] = 0x10;
      r[2] = crc8(r, 2);
      return ESP_OK;
    }
    if (wn == 2 && w[0] == 0x24 && w[1] == 0x00) {
      sht.started_us = now_us;
      if (rn == 0) return ESP_OK;
    } else if (wn > 0 && rn == 0) {
      return ESP_OK;  // other commands (reset, heater): acknowledged
    }
    if (rn > 0) {
      if (sht.started_us < 0 || now_us - sht.started_us < 15000) return ESP_ERR_NOT_FOUND;  // NACK: not ready
      double st = (temp_c + 45.0) / 175.0 * 65535.0, srh = rh / 100.0 * 65535.0;
      uint16_t t = static_cast<uint16_t>(std::lround(std::clamp(st, 0.0, 65535.0)));
      uint16_t h2 = static_cast<uint16_t>(std::lround(std::clamp(srh, 0.0, 65535.0)));
      uint8_t d[6] = {static_cast<uint8_t>(t >> 8), static_cast<uint8_t>(t), 0, static_cast<uint8_t>(h2 >> 8),
                      static_cast<uint8_t>(h2), 0};
      d[2] = crc8(d, 2);
      d[5] = crc8(d + 3, 2);
      for (size_t i = 0; i < rn; ++i) r[i] = i < 6 ? d[i] : 0xFF;
      sht.started_us = -1;
    }
    return ESP_OK;
  }

  // INA219
  if (wn > 0) {
    ina.ptr = static_cast<uint8_t>(w[0] % 6);
    if (wn >= 3 && (ina.ptr == 0 || ina.ptr == 5)) ina.reg[ina.ptr] = static_cast<uint16_t>(w[1] << 8 | w[2]);
  }
  if (rn > 0) {
    bool ovf = false;
    uint16_t sh = ina_shunt_reg(&ovf);
    uint16_t val = ina.ptr == 1 ? sh : ina.ptr == 2 ? ina_bus_reg(ovf) : ina.reg[ina.ptr];
    for (size_t i = 0; i < rn; ++i) r[i] = static_cast<uint8_t>(i % 2 == 0 ? val >> 8 : val);
  }
  return ESP_OK;
}

// ---------------------------------------------------------------- buzzer

BuzzerCheck Board::buzzer(int gpio) {
  BuzzerCheck c;
  evaluate();
  std::string net = hub_net(gpio);
  if (net.empty()) {
    c.why = "GPIO" + std::to_string(gpio) + " is not wired to anything";
    return c;
  }
  std::string d = node(net);
  for (auto& rb : parts_) {
    if (rb.model != "resistor" || !rb.has("1") || !rb.has("2")) continue;
    for (int k = 0; k < 2; ++k) {
      if (node(rb.net.at(k ? "2" : "1")) != d) continue;
      std::string b = node(rb.net.at(k ? "1" : "2"));
      for (auto& q : parts_) {
        if (q.model != "npn" || !q.has("B") || node(q.net.at("B")) != b) continue;
        c.found = true;
        double rbase = rb.p("value_ohm");
        double rpd = 0;
        for (auto& r2 : parts_)
          if (r2.model == "resistor" && &r2 != &rb && r2.has("1") && r2.has("2")) {
            std::string x = node(r2.net.at("1")), y = node(r2.net.at("2"));
            if ((x == b && grounded(r2.net.at("2"))) || (y == b && grounded(r2.net.at("1")))) rpd = r2.p("value_ohm");
          }
        c.gpio_ma = (3.3 - kVbe) / rbase * 1000;
        c.base_ma = c.gpio_ma - (rpd > 0 ? kVbe / rpd * 1000 : 0);
        double rtot = rbase + kWeakPullupOhm;
        c.boot_base_v = rpd > 0 ? 3.3 * rpd / (rpd + rtot) : 3.3;
        c.boot_silent = c.boot_base_v < 0.6;
        if (!q.has("E") || !grounded(q.net.at("E"))) {
          c.why = q.name + " emitter is not on ground";
          return c;
        }
        std::string col = q.has("C") ? node(q.net.at("C")) : "";
        const Part* bz = nullptr;
        for (auto& z : parts_)
          if ((z.model == "active_buzzer" || z.model == "piezo") && z.has("+") && z.has("-") &&
              (node(z.net.at("-")) == col || node(z.net.at("+")) == col))
            bz = &z;
        if (!bz) {
          c.why = "no buzzer on " + q.name + "'s collector";
          return c;
        }
        if (bz->model == "piezo") {
          c.why = bz->name + " is a passive piezo: it only clicks when switched on and off";
          return c;
        }
        if (node(bz->net.at("+")) == col) {
          c.why = bz->name + " is in backwards: its red wire must go to the supply, its black wire to the transistor";
          return c;
        }
        const std::string rail = bz->net.at("+");
        double vr = volts(rail);
        if (std::isnan(vr) || vr < 1) {
          c.why = bz->name + " has no supply on its red wire";
          return c;
        }
        double ic = bz->p("on_ma");
        for (auto& r3 : parts_)
          if (r3.model == "resistor" && r3.has("1") && r3.has("2")) {
            std::string x = node(r3.net.at("1")), y = node(r3.net.at("2"));
            if ((x == col && y == node(rail)) || (y == col && x == node(rail))) ic += vr / r3.p("value_ohm") * 1000;
          }
        double cap_uf = 0;
        for (auto& cp : parts_)
          if (cp.model == "capacitor" && cp.has("1") && cp.has("2")) {
            if ((node(cp.net.at("1")) == node(rail) && grounded(cp.net.at("2"))) ||
                (node(cp.net.at("2")) == node(rail) && grounded(cp.net.at("1"))))
              cap_uf += cp.p("value_uf");
          }
        c.collector_ma = ic;
        c.buzzer_v = vr - 0.2;  // transistor fully on
        if (c.base_ma * kHfeMin < ic) {
          c.why = fmt("base current %.2f mA is too small to switch the transistor fully", c.base_ma);
          return c;
        }
        if (cap_uf < 10) {
          c.why = fmt("only %.1f uF from the buzzer supply to ground (the design has 10 uF)", cap_uf);
          return c;
        }
        c.audible = true;
        return c;
      }
    }
  }
  c.why = "no transistor stage on GPIO" + std::to_string(gpio);
  return c;
}

void Board::drive(int gpio, bool on) {
  firmware_gpios.insert(gpio);
  bool audible = false;
  if (!hub_net(gpio).empty()) {
    BuzzerCheck c = buzzer(gpio);
    if (c.found && !c.boot_silent)
      fault(fmt("Buzzer sounds at power-up: base sits at %.2f V while GPIO%.0f is not driven (needs a stronger pull-down)",
                c.boot_base_v, gpio));
    if (c.gpio_ma > kGpioMaxMa) fault(fmt("GPIO%.0f would source %.1f mA (limit 20 mA)", gpio, c.gpio_ma));
    audible = on && c.audible;
    if (on && !c.audible) fault("GPIO" + std::to_string(gpio) + " is on but nothing sounds: " + c.why);
  }
  beeps_.push_back({now_us / 1000, gpio, on, audible});
}

// ---------------------------------------------------------------- SD

std::string Board::sd_check(int clk, int cmd, int d0, int width) {
  evaluate();
  auto sds = parts_of("microsd_breakout");
  if (sds.empty()) return "there is no SD breakout in the wiring";
  const Part& sd = *sds[0];
  if (!powered(sd)) return "SD breakout has no 3.3 V supply or no ground";
  const std::pair<const char*, int> lines[] = {{"CLK", clk}, {"CMD", cmd}, {"D0", d0}};
  for (auto& [sig, g] : lines) {
    std::string hn = hub_net(g);
    if (hn.empty() || !sd.has(sig) || node(sd.net.at(sig)) != node(hn))
      return std::string("SD ") + sig + " is not wired to GPIO" + std::to_string(g);
  }
  auto pulled_up = [&](const char* sig) {
    if (!sd.has(sig)) return false;
    std::string n = node(sd.net.at(sig));
    for (auto& r : parts_)
      if (r.model == "resistor" && r.has("1") && r.has("2"))
        for (int k = 0; k < 2; ++k)
          if (node(r.net.at(k ? "2" : "1")) == n) {
            double v = volts(r.net.at(k ? "1" : "2"));
            if (!std::isnan(v) && v >= 2.7) return true;
          }
    return false;
  };
  if (!pulled_up("CMD")) return "SD CMD has no pull-up resistor";
  if (!pulled_up("D0")) return "SD D0 has no pull-up resistor";
  if (width == 1 && !pulled_up("D3")) return "SD D3 has no pull-up: the card starts in SPI mode and ignores SD commands";
  if (width == 1 && (!pulled_up("D1") || !pulled_up("D2"))) fault("SD D1 or D2 is floating (needs a 10k pull-up)");
  return "";
}

bool Board::shared_gpio(int g) const {
  for (auto& p : parts_)
    if (p.model == "esp32s3_board")
      for (int i = 0; p.param.count("shared_gpio." + std::to_string(i)); ++i)
        if (static_cast<int>(p.p("shared_gpio." + std::to_string(i))) == g) return true;
  return false;
}

// The Waveshare board's TF slot: SPI on GPIO11/12/13, chip select on the
// expander. Nothing of ours may be wired to those pins.
std::set<int> Board::board_only_gpios() const { return {11, 12, 13}; }

std::string Board::tf_check(int mosi, int sck, int miso) {
  std::set<int> want = board_only_gpios(), got = {mosi, sck, miso};
  if (want != got) return "firmware looks for the TF slot on the wrong pins";
  for (int g : got)
    if (!hub_net(g).empty()) return "GPIO" + std::to_string(g) + " belongs to the TF slot but something is wired to it";
  return "";
}

int Board::tf_mount(int mosi, int sck, int miso) {
  for (int g : {mosi, sck, miso}) firmware_gpios.insert(g);
  evaluate();
  if (!hub_on_) return ESP_ERR_TIMEOUT;
  std::string why = tf_check(mosi, sck, miso);
  if (!why.empty()) {
    fault(why);
    return ESP_ERR_TIMEOUT;
  }
  return ESP_OK;
}

int Board::sd_mount(int clk, int cmd, int d0, int width) {
  for (int g : {clk, cmd, d0}) firmware_gpios.insert(g);
  if (!hub_on_) return ESP_ERR_TIMEOUT;
  std::string why = sd_check(clk, cmd, d0, width);
  if (!why.empty()) {
    fault(why);
    return ESP_ERR_TIMEOUT;
  }
  return ESP_OK;
}

}  // namespace vb

// ================================================================ fake ESP-IDF

struct vb_i2c_bus {
  int sda, scl;
  bool pu;
};
struct vb_i2c_dev {
  vb_i2c_bus* bus;
  uint8_t addr;
  uint32_t hz;
};

const char* esp_err_to_name(esp_err_t e) {
  switch (e) {
    case ESP_OK: return "ESP_OK";
    case ESP_ERR_TIMEOUT: return "ESP_ERR_TIMEOUT";
    case ESP_ERR_NOT_FOUND: return "ESP_ERR_NOT_FOUND";
    default: return "ESP_FAIL";
  }
}
int64_t esp_timer_get_time() { return vb::board().now_us; }
void vb_delay_ms(uint32_t ms) { vb::board().advance_ms(ms); }

esp_err_t i2c_new_master_bus(const i2c_master_bus_config_t* c, i2c_master_bus_handle_t* out) {
  vb::board().firmware_gpios.insert(c->sda_io_num);
  vb::board().firmware_gpios.insert(c->scl_io_num);
  *out = new vb_i2c_bus{c->sda_io_num, c->scl_io_num, c->flags.enable_internal_pullup != 0};
  return ESP_OK;
}
esp_err_t i2c_master_probe(i2c_master_bus_handle_t b, uint16_t addr, int) {
  return vb::board().i2c_xfer(b->sda, b->scl, b->pu, 100000, static_cast<uint8_t>(addr), nullptr, 0, nullptr, 0);
}
esp_err_t i2c_master_bus_add_device(i2c_master_bus_handle_t b, const i2c_device_config_t* c, i2c_master_dev_handle_t* out) {
  *out = new vb_i2c_dev{b, static_cast<uint8_t>(c->device_address), c->scl_speed_hz};
  return ESP_OK;
}
esp_err_t i2c_master_transmit(i2c_master_dev_handle_t d, const uint8_t* w, size_t n, int) {
  return vb::board().i2c_xfer(d->bus->sda, d->bus->scl, d->bus->pu, d->hz, d->addr, w, n, nullptr, 0);
}
esp_err_t i2c_master_receive(i2c_master_dev_handle_t d, uint8_t* r, size_t n, int) {
  return vb::board().i2c_xfer(d->bus->sda, d->bus->scl, d->bus->pu, d->hz, d->addr, nullptr, 0, r, n);
}
esp_err_t i2c_master_transmit_receive(i2c_master_dev_handle_t d, const uint8_t* w, size_t wn, uint8_t* r, size_t rn, int) {
  return vb::board().i2c_xfer(d->bus->sda, d->bus->scl, d->bus->pu, d->hz, d->addr, w, wn, r, rn);
}

// Plain output pins.
esp_err_t gpio_config(const gpio_config_t*) { return ESP_OK; }
esp_err_t gpio_set_level(gpio_num_t gpio, uint32_t level) {
  vb::board().drive(gpio, level != 0);
  return ESP_OK;
}

// One-shot timers, run by Board::advance_ms().
struct vb_timer {
  esp_timer_create_args_t args;
  int64_t due_us = -1;  // -1 = not running
};
namespace {
std::vector<vb_timer*> g_timers;
}
esp_err_t esp_timer_create(const esp_timer_create_args_t* a, esp_timer_handle_t* out) {
  *out = new vb_timer{*a};
  g_timers.push_back(*out);
  return ESP_OK;
}
esp_err_t esp_timer_start_once(esp_timer_handle_t t, uint64_t us) {
  if (t->due_us >= 0) return ESP_ERR_INVALID_STATE;
  t->due_us = vb::board().now_us + static_cast<int64_t>(us);
  return ESP_OK;
}
esp_err_t esp_timer_stop(esp_timer_handle_t t) {
  if (t->due_us < 0) return ESP_ERR_INVALID_STATE;
  t->due_us = -1;
  return ESP_OK;
}
void vb::Board::advance_ms(int64_t ms) {
  const int64_t end = now_us + ms * 1000;
  for (;;) {
    vb_timer* next = nullptr;
    for (auto* t : g_timers)
      if (t->due_us >= 0 && t->due_us <= end && (!next || t->due_us < next->due_us)) next = t;
    if (!next) break;
    if (next->due_us > now_us) now_us = next->due_us;
    next->due_us = -1;
    next->args.callback(next->args.arg);
  }
  now_us = end;
}

// The backlight PWM class is compiled but not used on this board.
esp_err_t ledc_timer_config(const ledc_timer_config_t*) { return ESP_OK; }
esp_err_t ledc_channel_config(const ledc_channel_config_t*) { return ESP_OK; }
esp_err_t ledc_set_duty(ledc_mode_t, ledc_channel_t, uint32_t) { return ESP_OK; }
esp_err_t ledc_update_duty(ledc_mode_t, ledc_channel_t) { return ESP_OK; }

namespace {
sdmmc_card_t g_card = {{"VBSIM"}, {31116288, 512}};  // a 16 GB card
}
esp_err_t esp_vfs_fat_sdmmc_mount(const char*, const sdmmc_host_t*, const sdmmc_slot_config_t* s,
                                  const esp_vfs_fat_sdmmc_mount_config_t*, sdmmc_card_t** out) {
  esp_err_t e = vb::board().sd_mount(s->clk, s->cmd, s->d0, s->width);
  if (e == ESP_OK) *out = &g_card;
  return e;
}
namespace {
int g_spi_mosi = -1, g_spi_sck = -1, g_spi_miso = -1;
}
esp_err_t spi_bus_initialize(spi_host_device_t, const spi_bus_config_t* c, int) {
  g_spi_mosi = c->mosi_io_num;
  g_spi_sck = c->sclk_io_num;
  g_spi_miso = c->miso_io_num;
  return ESP_OK;
}
esp_err_t esp_vfs_fat_sdspi_mount(const char*, const sdmmc_host_t*, const sdspi_device_config_t*,
                                  const esp_vfs_fat_sdmmc_mount_config_t*, sdmmc_card_t** out) {
  esp_err_t e = vb::board().tf_mount(g_spi_mosi, g_spi_sck, g_spi_miso);
  if (e == ESP_OK) *out = &g_card;
  return e;
}
esp_err_t esp_vfs_fat_sdcard_unmount(const char*, sdmmc_card_t*) { return ESP_OK; }
esp_err_t sdmmc_get_status(sdmmc_card_t*) { return vb::board().hub_on() ? ESP_OK : ESP_ERR_TIMEOUT; }
