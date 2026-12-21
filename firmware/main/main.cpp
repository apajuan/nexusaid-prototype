// NexusAid hub firmware entry point (D1).
//
// One task runs everything that touches LVGL or the hub: LVGL timers, the
// runtime step (sensors, alarms, storage), Bluetooth events and console
// lines. Other tasks (NimBLE host, console reader) only queue work for it,
// so no locks are needed around the app code.
#include <cstdio>
#include <memory>
#include <string>

#include "board_waveshare_lcd7.h"
#include "esp_board.h"
#include "esp_ch422g.h"
#include "esp_console_io.h"
#include "esp_display.h"
#include "esp_log.h"
#include "esp_meter_ble.h"
#include "esp_outputs.h"
#include "esp_random.h"
#include "esp_sensors.h"
#include "esp_storage.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lvgl.h"
#include "posix_fs.h"
#include "runtime.h"
#include "ui.h"

namespace {
const char* TAG = "main";

I2cBus g_touch_bus, g_sensor_bus_own;
Sht31 g_sht;
Ds3231 g_rtc;
Ina219 g_ina;
PiezoSound g_piezo;
Ch422g g_ex;
ExpanderBacklight g_bl;
BleMeter g_meter;
EspBoard g_board;
SdCard g_sd;
NvsKv g_kv;
std::unique_ptr<PosixFs> g_flash_fs, g_sd_fs;
std::unique_ptr<Runtime> g_rt;

uint32_t tick_ms() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }
void print(const std::string& s) { console_io::print(s); }

void main_task(void*) {
  esp_task_wdt_add(nullptr);  // a hang here restarts the hub; the log is safe in flash

  // ---- storage first, so the boot can be logged
  bool kv_ok = g_kv.begin();
  std::string flash_detail;
  bool flash_ok = mount_internal_flash(flash_detail);
  ESP_LOGI(TAG, "NVS %s, %s", kv_ok ? "ok" : "FAILED", flash_detail.c_str());
  g_flash_fs = std::make_unique<PosixFs>("/flash");
  g_flash_fs->set_mounted(flash_ok);
  g_sd.begin();
  g_sd_fs = std::make_unique<PosixFs>("/sdcard");
  g_sd_fs->set_available_hook([] { return g_sd.check(); });

  // ---- buses and parts
  g_touch_bus.begin(board::kTouchI2cPort, board::kTouchSda, board::kTouchScl, board::kTouchI2cHz, false);
  I2cBus* sensors = &g_touch_bus;
  if (!board::kSensorsOnTouchBus) {
    g_sensor_bus_own.begin(board::kSensorI2cPort, board::kSensorSda, board::kSensorScl, board::kSensorI2cHz, false);
    sensors = &g_sensor_bus_own;
  }
  g_sht.attach(*sensors, board::kSht31Addr);
  g_rtc.attach(*sensors, board::kDs3231Addr);
  g_ina.attach(*sensors, board::kIna219Addr, board::kIna219ShuntOhm);
  g_board.touch_bus = &g_touch_bus;
  g_board.sensor_bus = sensors;
  g_board.sd = &g_sd;
  g_piezo.begin(board::kPiezoGpio);
  // The CH422G holds the resets, backlight and SD chip select: start it
  // before the display and before the first SD mount.
  if (!g_ex.begin(g_touch_bus)) ESP_LOGE(TAG, "CH422G expander not answering");
  g_bl.attach(g_ex, board::kExBacklightBit);
  g_bl.set_percent(0);  // dark until the first frame is drawn

  // ---- display
  lv_init();
  lv_tick_set_cb(tick_ms);
  std::string disp_detail;
  if (!display::begin(g_touch_bus, g_ex, disp_detail)) ESP_LOGE(TAG, "display: %s", disp_detail.c_str());
  else if (!disp_detail.empty()) ESP_LOGW(TAG, "display: %s", disp_detail.c_str());

  // ---- app
  Platform p;
  p.rtc = &g_rtc;
  p.temp = &g_sht;
  p.battery = &g_ina;
  p.sound = &g_piezo;
  p.backlight = &g_bl;
  p.meter = &g_meter;
  p.board = &g_board;
  p.flash = g_flash_fs.get();
  p.sd = g_sd_fs.get();
  p.kv = &g_kv;
  p.random_id = esp_random();
  p.print = print;
  console_io::begin();
  g_rt = std::make_unique<Runtime>(p);
  g_rt->begin();
  display::set_touch_gate([](bool down) { return g_rt->touch_gate(down); });
  ui::set_touch_raw_source(display::raw_touch);
  ui::init(g_rt->hub(), g_rt->selftest());
  g_rt->step();
  ui::refresh();
  ui::play_splash();  // opening animation; the hub runs underneath it
  lv_timer_handler();

  // R6.1: hold a finger on the screen while switching on (3 s) to open the
  // self-test, even if the normal screens would not work.
  {
    int64_t t0 = esp_timer_get_time();
    bool held = true;
    while (esp_timer_get_time() - t0 < 3000000) {
      if (!display::touched_now()) {
        held = false;
        break;
      }
      vTaskDelay(pdMS_TO_TICKS(50));
      esp_task_wdt_reset();
    }
    if (held) {
      ESP_LOGI(TAG, "boot touch held: self-test");
      ui::end_splash();
      ui::show(ui::Screen::SelfTest);
    }
  }

  int64_t next_ui = 0;
  std::string line;
  for (;;) {
    esp_task_wdt_reset();
    while (console_io::take_line(line)) g_rt->console_line(line);
    g_rt->step();
    if (g_rt->reboot_requested()) g_board.reboot();
    const int64_t now = esp_timer_get_time();
    if (now >= next_ui) {
      ui::refresh();
      next_ui = now + 250000;  // 4 times a second
    }
    uint32_t wait = lv_timer_handler();
    if (wait > 10) wait = 10;
    vTaskDelay(pdMS_TO_TICKS(wait ? wait : 1));
  }
}
}  // namespace

extern "C" void app_main(void) {
  // Big stack: LVGL drawing plus std::string work in the hub.
  xTaskCreatePinnedToCore(main_task, "hub", 16384, nullptr, 5, nullptr, 1);
}
