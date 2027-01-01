// Virtual bench: the kit's wiring netlist (from hardware/design.toml) with a
// behaviour model for every part, driven by the real firmware drivers.
//
// The firmware's ESP-IDF calls (I2C, LEDC, SD) land here (see fake_idf/).
// For each call the board looks up what the netlist joins to that GPIO and
// answers the way the real parts would: a sensor answers only if its SDA and
// SCL reach the right GPIOs, it has power and ground, and its address strap is
// right; the INA219 reads the current that really flows through its shunt in
// the direction it is wired; the buzzer sounds only if the transistor stage
// is complete. Anything electrically wrong is recorded in faults().
#pragma once
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace vb {

struct Part {
  std::string name, model;
  std::map<std::string, double> param;
  std::map<std::string, std::string> net;   // pin -> net
  std::map<std::string, std::string> kind;  // pin -> kind
  std::map<std::string, double> vmax;       // pin -> max volts (if given)
  std::map<std::string, double> vout;       // pin -> volts it supplies (power_out pins)
  double p(const std::string& k, double def = 0) const {
    auto it = param.find(k);
    return it == param.end() ? def : it->second;
  }
  bool has(const std::string& pin) const { return net.count(pin) && net.at(pin) != "NC"; }
};

struct Wire {
  std::string cable, a, b, signal;
  int pin = 0;
};

struct BeepEvent {
  int64_t t_ms;
  int gpio;
  bool on;
  bool audible;
};

struct BuzzerCheck {
  bool found = false;      // a transistor stage hangs off this GPIO
  bool audible = false;    // it makes sound when driven
  double gpio_ma = 0;      // current out of the GPIO while high
  double base_ma = 0;      // base current after the pull-down takes its share
  double boot_base_v = 0;  // base voltage at power-up with the GPIO's weak pull-up on
  bool boot_silent = false;
  double buzzer_v = 0;     // across the buzzer while the transistor is on
  double collector_ma = 0;
  std::string why;         // reason when not audible
};

struct I2cHealth {
  bool ok = false;
  double pull_r = 0, high_v = 0, rise_ns = 0, cap_pf = 0, sink_ma = 0;
  std::string why;
};

class Board {
 public:
  bool load(const std::string& path);

  // ---- scenario knobs
  bool switch_on = true;
  std::set<std::string> unplugged;  // cable names
  double pack_v = 3.7;              // battery resting voltage
  std::string load_case = "screen_on";   // hub current case (design.toml current_5v_ma)
  bool charging = false;
  double temp_c = 5.0, rh = 50.0;

  // ---- time
  int64_t now_us = 0;
  void advance_ms(int64_t ms);  // also runs esp_timer callbacks that come due

  // ---- results
  const std::vector<std::string>& faults() const { return faults_; }
  void clear_faults() { faults_.clear(); fault_set_.clear(); }
  const std::vector<BeepEvent>& beeps() const { return beeps_; }
  void clear_beeps() { beeps_.clear(); }
  std::set<int> firmware_gpios;  // every GPIO the firmware configured

  // ---- topology and power
  void evaluate();  // call after changing a knob
  bool hub_on() const { return hub_on_; }
  double volts(const std::string& net);  // NaN if not powered
  bool grounded(const std::string& net);
  std::string hub_net(int gpio) const;   // net on HUB.GPIOn, "" if unwired
  std::set<int> hub_wired_gpios() const;
  const Part* part(const std::string& name) const;
  std::vector<const Part*> parts_of(const std::string& model) const;
  bool powered(const Part& p);  // VCC in range and GND on ground
  double pack_current_a();      // + = leaving the pack

  // ---- checks used by the bench report
  I2cHealth i2c_health(int sda, int scl, uint32_t hz, bool internal_pu);
  std::vector<uint8_t> i2c_responders(int sda, int scl);
  BuzzerCheck buzzer(int gpio);
  std::string sd_check(int clk, int cmd, int d0, int width);  // "" = card mounts (SD breakout)
  std::string tf_check(int mosi, int sck, int miso);           // "" = board's own TF slot mounts
  std::set<int> board_only_gpios() const;  // GPIOs that only go to parts on the hub board
  double max_pull_volts(const std::string& net, std::string* who);

  // ---- called from fake_idf
  int i2c_xfer(int sda, int scl, bool internal_pu, uint32_t hz, uint8_t addr, const uint8_t* w, size_t wn,
               uint8_t* r, size_t rn);
  void drive(int gpio, bool on);  // a plain output pin
  int sd_mount(int clk, int cmd, int d0, int width);
  int tf_mount(int mosi, int sck, int miso);
  bool shared_gpio(int g) const;

  void fault(const std::string& msg);

  // device state (public so the bench can look and poke)
  struct Ds3231State {
    uint8_t reg[0x13] = {};
    uint8_t ptr = 0;
    double secs = 0;        // seconds since 2000-01-01 00:00:00
    int64_t secs_at_us = 0; // virtual time when secs was set
    bool coin = true;
  } rtc;
  struct Sht31State {
    int64_t started_us = -1;
    uint8_t cmd = 0;
  } sht;
  struct Ina219State {
    uint16_t reg[6] = {0x399F, 0, 0, 0, 0, 0};
    uint8_t ptr = 0;
  } ina;

 private:
  std::string find(std::map<std::string, std::string>& uf, const std::string& n);
  void join(std::map<std::string, std::string>& uf, const std::string& a, const std::string& b);
  std::string node(const std::string& net);   // nets joined by plugged cables
  std::string pnode(const std::string& net);  // also through fuse, shunt, closed switch
  int sht_addr(const Part& p);
  void rtc_tick();
  void rtc_load_regs();
  void rtc_store_time();
  uint16_t ina_shunt_reg(bool* ovf);
  uint16_t ina_bus_reg(bool ovf);
  double path_volts(const std::string& net, double i_a);

  std::vector<Part> parts_;
  std::vector<Wire> wires_;
  std::map<std::string, double> cable_len_, cable_pf_, cable_ohm_;
  std::map<std::string, double> bus_pf_;
  std::map<std::string, std::string> uf_node_, uf_pnode_;
  std::map<std::string, double> v_;  // pnode -> volts
  std::string gnd_;
  bool hub_on_ = false;
  std::vector<std::string> faults_;
  std::set<std::string> fault_set_;
  std::vector<BeepEvent> beeps_;
};

Board& board();

}  // namespace vb
