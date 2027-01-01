// Virtual bench run: the real hub drivers (hal/esp/esp_i2c.cpp,
// esp_sensors.cpp, esp_outputs.cpp, esp_storage.cpp) against the wiring in
// hardware/design.toml. Usage: bench <netlist.txt>
//
// Prints one PASS/FAIL line per check and exits 0 only if all pass.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>
#include <string>

#include "board_waveshare_lcd7.h"
#include "esp_i2c.h"
#include "esp_outputs.h"
#include "esp_sensors.h"
#include "esp_storage.h"
#include "sound_patterns.h"
#include "virtual_board.h"

namespace {
int g_pass = 0, g_fail = 0;
std::string g_section;

void section(const char* s) {
  g_section = s;
  printf("\n## %s\n\n", s);
}
bool check(bool ok, const std::string& what) {
  printf("- %s: %s\n", ok ? "PASS" : "FAIL", what.c_str());
  (ok ? g_pass : g_fail)++;
  return ok;
}
void note(const std::string& what) { printf("- Note: %s\n", what.c_str()); }
std::string f(const char* fmt, double a = 0, double b = 0, double c = 0) {
  char buf[200];
  snprintf(buf, sizeof buf, fmt, a, b, c);
  return buf;
}
std::string hexlist(const std::vector<uint8_t>& v) {
  std::string s;
  for (auto a : v) {
    char b[8];
    snprintf(b, sizeof b, "0x%02X ", a);
    s += b;
  }
  return s.empty() ? "nothing" : s.substr(0, s.size() - 1);
}
// Faults the board model raised since the last call become FAIL lines.
void faults_so_far() {
  for (auto& m : vb::board().faults()) check(false, "wiring fault: " + m);
  vb::board().clear_faults();
}
}  // namespace

int main(int argc, char** argv) {
  vb::Board& B = vb::board();
  if (argc < 2 || !B.load(argv[1])) {
    fprintf(stderr, "usage: bench netlist.txt\n");
    return 2;
  }

  // ---------------------------------------------------------------- power
  section("Power-up");
  B.switch_on = true;
  B.evaluate();
  check(B.hub_on(), "switch on: the hub gets 5 V through the USB-C lead and starts");
  double v33 = B.volts("+3V3");
  for (const char* mod : {"RTC"}) {
    const vb::Part* p = B.part(mod);
    if (p) check(B.powered(*p), std::string(mod) + " has power and ground in the lid");
  }
  const vb::Part* sensor = nullptr;
  for (const char* m : {"sht4x_module", "sht31_module"})
    for (auto* p : B.parts_of(m)) sensor = p;
  if (!sensor) return 2;
  if (auto* p = sensor) check(B.powered(*p), p->name + " has power and ground through the hinge cable");
  for (auto* p : B.parts_of("ina219_module")) check(B.powered(*p), p->name + " has power and ground through the hinge cable");
  (void)v33;
  B.switch_on = false;
  B.evaluate();
  check(!B.hub_on(), "switch off: the hub goes dark");
  B.switch_on = true;
  B.evaluate();
  faults_so_far();

  // ---------------------------------------------------------------- buzzer at boot
  section("Buzzer at power-up (before the firmware drives the buzzer pin)");
  {
    vb::BuzzerCheck c = B.buzzer(board::kBuzzerGpio);
    check(c.found, "GPIO" + std::to_string(board::kBuzzerGpio) + " reaches a transistor stage");
    check(c.boot_silent, f("with GPIO%.0f's weak pull-up on, the base sits at %.2f V (transistor stays off below 0.6 V)", board::kBuzzerGpio, c.boot_base_v));
  }

  // ---------------------------------------------------------------- bring-up, same calls as main/main.cpp
  section("Firmware bring-up (same calls and pins as main/main.cpp)");
  I2cBus sensor_bus;
  check(sensor_bus.begin(board::kSensorI2cPort, board::kSensorSda, board::kSensorScl, board::kSensorI2cHz, false),
        f("sensor I2C bus on GPIO%.0f (SDA) and GPIO%.0f (SCL), %.0f kHz", board::kSensorSda, board::kSensorScl,
          board::kSensorI2cHz / 1000.0));
  {
    vb::I2cHealth h = B.i2c_health(board::kSensorSda, board::kSensorScl, board::kSensorI2cHz, false);
    check(h.ok, h.ok ? f("bus idles at %.2f V with %.0f ohm of pull-up in total", h.high_v, h.pull_r)
                     : "bus electrical check: " + h.why);
    check(h.rise_ns <= 1000, f("rise time %.0f ns with %.0f pF on the line (100 kHz limit 1000 ns)", h.rise_ns, h.cap_pf));
    check(h.sink_ma <= 3, f("the ESP32 sinks %.2f mA to pull a line low (I2C limit 3 mA)", h.sink_ma));
  }
  std::vector<uint8_t> found = sensor_bus.scan();
  std::vector<uint8_t> want = {board::kIna219Addr, static_cast<uint8_t>(sensor->p("i2c.0")), board::kAt24c32Addr, board::kDs3231Addr};
  if (board::kSensorsOnTouchBus)  // the touch chip and the expander share the bus
    for (uint8_t a : {board::kGt911Addr, board::kCh422gOcAddr, board::kCh422gModeAddr, board::kCh422gInAddr,
                      board::kCh422gOutAddr})
      want.push_back(a);
  std::sort(want.begin(), want.end());
  check(found == want, "I2C scan finds " + hexlist(found) + " (expected " + hexlist(want) + ")");
  ShtSensor sht;
  Ds3231 rtc;
  Ina219 ina;
  sht.attach(sensor_bus, board::kTempSensorAddrs);
  rtc.attach(sensor_bus, board::kDs3231Addr);
  ina.attach(sensor_bus, board::kIna219Addr, board::kIna219ShuntOhm);
  BuzzerSound buzzer;
  check(buzzer.begin(board::kBuzzerGpio), f("buzzer output set up on GPIO%.0f", board::kBuzzerGpio));
  SdCard sd;
  sd.begin();
  faults_so_far();

  // ---------------------------------------------------------------- RTC
  section("DS3231 clock (driver: Ds3231)");
  {
    Civil c;
    bool lost = false;
    bool ok = rtc.read(c, lost);
    check(ok, "a new module answers a time read");
    check(ok && lost, "a new module reports 'lost power' (OSF), so the hub asks for the time");
    Civil set;
    set.year = 2026, set.month = 12, set.day = 20, set.hour = 21, set.minute = 30, set.second = 0;
    check(rtc.write(set), "setting 2026-12-20 21:30:00 is acknowledged");
    B.advance_ms(61000);
    ok = rtc.read(c, lost);
    check(ok && !lost && c.year == 2026 && c.month == 12 && c.day == 20 && c.hour == 21 && c.minute == 31 && c.second == 1,
          f("61 s later it reads %02.0f:%02.0f:%02.0f and the lost-power flag is clear", c.hour, c.minute, c.second));
    B.unplugged.insert("USBC_LEAD");
    B.evaluate();
    B.advance_ms(3600 * 1000);
    B.unplugged.erase("USBC_LEAD");
    B.evaluate();
    ok = rtc.read(c, lost);
    check(ok && c.hour == 22 && c.minute == 31, f("after an hour unplugged (coin cell) it reads %02.0f:%02.0f", c.hour, c.minute));
  }
  faults_so_far();

  // ---------------------------------------------------------------- temperature sensor
  section("Temperature sensor through the hinge cable (driver: ShtSensor)");
  for (double t : {5.0, 2.0, 8.0, 30.0, -2.0}) {
    B.temp_c = t;
    float c = 0, rh = 0;
    bool ok = sht.read(c, rh);
    check(ok && std::fabs(c - t) < 0.05, f("pen holder at %.1f C: firmware reads %.2f C", t, c));
    check(ok && std::fabs(rh - B.rh) < 0.1, f("humidity %.0f %%: firmware reads %.1f %%", B.rh, rh));
  }
  check(sht.chip().rfind(sensor->model == "sht4x_module" ? "SHT4x" : "SHT31", 0) == 0, "the firmware found out by itself: " + sht.chip());
  faults_so_far();

  // ---------------------------------------------------------------- INA219
  section("INA219 battery current and voltage (driver: Ina219)");
  {
    struct Case {
      const char* load;
      bool charging;
      double pack;
    } cases[] = {{"screen_on", false, 3.7}, {"screen_dim", false, 3.7}, {"screen_off", false, 3.3}, {"screen_on", true, 3.9}};
    for (auto& k : cases) {
      B.load_case = k.load;
      B.charging = k.charging;
      B.pack_v = k.pack;
      B.evaluate();
      double want_ma = B.pack_current_a() * 1000;
      float bus_v = 0, ma = 0;
      bool ok = ina.read(bus_v, ma);
      std::string what = k.charging ? f("charging at %.1f A", -want_ma / 1000) : std::string(k.load) + f(", pack at %.1f V", k.pack);
      check(ok && std::fabs(ma - want_ma) < std::max(5.0, std::fabs(want_ma) * 0.02) && ((ma > 0) == (want_ma > 0)),
            what + f(": pack current %.0f mA, firmware reads %.0f mA (+ means discharging)", want_ma, ma));
      check(ok && std::fabs(bus_v - k.pack) < 0.35, what + f(": firmware reads the pack at %.3f V", bus_v));
    }
    B.load_case = "screen_on";
    B.charging = false;
    B.pack_v = 3.7;
  }
  faults_so_far();

  // ---------------------------------------------------------------- hinge unplug and replug
  section("Hinge cable unplugged and plugged back");
  {
    B.unplugged.insert("HINGE");
    B.evaluate();
    float c, rh, v, ma;
    Civil t;
    bool lost;
    check(!sht.read(c, rh) && !ina.read(v, ma), "with the 6-pin cable out, temperature and INA219 reads fail (no crash, no stale value)");
    check(rtc.read(t, lost), "the clock in the lid still answers");
    B.unplugged.erase("HINGE");
    B.evaluate();
    B.temp_c = 4.0;
    bool ok_t = sht.read(c, rh);
    bool ok_b = ina.read(v, ma);
    check(ok_t && std::fabs(c - 4.0) < 0.05 && ok_b && ma > 0, f("plugged back: reads resume (%.2f C, %.0f mA)", c, ma));
  }
  faults_so_far();

  // ---------------------------------------------------------------- buzzer
  section("Active buzzer (driver: BuzzerSound on the Sensor AD plug)");
  {
    vb::BuzzerCheck c = B.buzzer(board::kBuzzerGpio);
    check(c.audible, c.audible ? f("driver stage complete: the GPIO gives %.1f mA, the transistor switches %.0f mA [est], the buzzer gets %.1f V",
                                   c.gpio_ma, c.collector_ma, c.buzzer_v)
                               : "driver stage: " + c.why);
    // True if the buzzer followed the pattern. Nothing but the timer runs
    // meanwhile: the beeps must not depend on the main loop.
    auto follows = [&](AlarmLevel lvl, int64_t t0) {
      int n = 0;
      const BeepStep* steps = sound::pattern(lvl, n);
      std::vector<vb::BeepEvent> ev;
      for (auto& e : B.beeps())
        if (e.gpio == board::kBuzzerGpio) ev.push_back(e);
      bool ok = static_cast<int>(ev.size()) == n + 1;
      for (int i = 0; ok && i < n; ++i) {
        ok = ev[i].on == steps[i].on && (!steps[i].on || ev[i].audible) && std::llabs(ev[i].t_ms - t0) <= 1;
        t0 += steps[i].ms;
      }
      return ok && !ev.back().on && std::llabs(ev.back().t_ms - t0) <= 1 && !buzzer.playing();
    };
    for (AlarmLevel lvl : {AlarmLevel::High, AlarmLevel::Medium, AlarmLevel::Low}) {
      B.clear_beeps();
      int64_t t0 = B.now_us / 1000;
      buzzer.play(lvl);
      B.advance_ms(3000);
      int beeps = 0;
      for (auto& e : B.beeps()) beeps += e.on;
      check(follows(lvl, t0), std::string(level_name(lvl)) + f(" alarm: %.0f beep(s) with the right timing, then silence", beeps));
    }
    buzzer.play(AlarmLevel::Low);
    B.advance_ms(100);
    B.clear_beeps();
    int64_t t0 = B.now_us / 1000;
    buzzer.play(AlarmLevel::High);
    B.advance_ms(3000);
    check(follows(AlarmLevel::High, t0), "a high alarm cuts into a low beep and plays in full");
    buzzer.play(AlarmLevel::Low);
    B.advance_ms(100);
    B.clear_beeps();
    buzzer.stop();
    B.advance_ms(3000);
    check(!buzzer.playing() && B.beeps().size() == 1 && !B.beeps()[0].on, "stop ends a beep at once, and it stays off");
  }
  faults_so_far();

  // ---------------------------------------------------------------- SD
  section("microSD card (driver: SdCard, the board's own TF slot)");
  {
    B.now_us += 20LL * 1000000;  // past the retry timer
    bool ok = sd.check();
    check(ok && sd.mounted(), f("card mounts over SPI on MOSI GPIO%.0f, SCK GPIO%.0f, MISO GPIO%.0f, nothing of ours on those pins",
                                board::kSdMosi, board::kSdSck, board::kSdMiso));
  }
  faults_so_far();

  // ---------------------------------------------------------------- pins
  section("Pins: firmware and wiring agree");
  {
    std::set<int> fw, wired = B.hub_wired_gpios();
    for (int g : B.firmware_gpios)
      if (!B.board_only_gpios().count(g)) fw.insert(g);
    std::string missing, unused;
    for (int g : fw)
      if (!wired.count(g)) missing += " GPIO" + std::to_string(g);
    for (int g : wired)
      if (!fw.count(g)) unused += " GPIO" + std::to_string(g);
    check(missing.empty(), missing.empty() ? "every pin the firmware drives (other than the TF slot) is wired"
                                           : "firmware drives unwired pins:" + missing);
    check(unused.empty(), unused.empty() ? "every wired pin is used by the firmware" : "wired pins the firmware never sets up:" + unused);
  }
  faults_so_far();

  printf("\n%d of %d bench checks pass\n", g_pass, g_pass + g_fail);
  return g_fail ? 1 : 0;
}
