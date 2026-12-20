#include "esp_display.h"

#include <cstdio>
#include <string>

#include "board_zx7d00ce01.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_rgb.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

namespace display {
namespace {
const char* TAG = "display";

esp_lcd_panel_handle_t g_panel = nullptr;
SemaphoreHandle_t g_vsync = nullptr;
I2cDev g_aw, g_gt;
bool g_gt_ok = false;
std::function<bool(bool)> g_gate;
int g_raw_x = 0, g_raw_y = 0;
bool g_raw_down = false;

// ---------------------------------------------------------------- AW9523
bool aw9523_find(I2cBus& bus) {
  for (uint8_t a = board::kAw9523AddrFirst; a <= board::kAw9523AddrLast; ++a) {
    if (!bus.probe(a)) continue;
    uint8_t id = 0;
    I2cDev d;
    if (!d.attach(bus, a)) continue;
    if (d.reg_read(0x10, &id, 1) && id == 0x23) {  // ID register reads 0x23
      g_aw = d;
      return true;
    }
  }
  return false;
}

void aw9523_resets() {
  const uint8_t mask = static_cast<uint8_t>((1 << board::kAwLcdResetBit) | (1 << board::kAwTouchResetBit));
  uint8_t cfg = 0xFF, out = 0xFF;
  g_aw.reg_read(0x05, &cfg, 1);
  g_aw.reg_read(0x03, &out, 1);
  g_aw.reg_write8(0x03, static_cast<uint8_t>(out & ~mask));  // both resets low
  g_aw.reg_write8(0x05, static_cast<uint8_t>(cfg & ~mask));  // P1 bits as outputs
  vTaskDelay(pdMS_TO_TICKS(20));
  g_aw.reg_write8(0x03, static_cast<uint8_t>(out | mask));   // release
  vTaskDelay(pdMS_TO_TICKS(120));                            // GT911 needs >= 50 ms before I2C
}

// ---------------------------------------------------------------- GT911
bool gt911_begin(I2cBus& bus) {
  for (uint8_t a : {board::kGt911Addr, board::kGt911AltAddr}) {
    if (!bus.probe(a)) continue;
    I2cDev d;
    if (!d.attach(bus, a)) continue;
    uint8_t id[4] = {};
    if (d.reg16_read(0x8140, id, 4)) {
      ESP_LOGI(TAG, "touch chip %c%c%c at 0x%02X", id[0], id[1], id[2], a);
      g_gt = d;
      return true;
    }
  }
  return false;
}

bool gt911_read(int& x, int& y) {
  uint8_t st = 0;
  if (!g_gt.reg16_read(0x814E, &st, 1)) return g_raw_down;  // keep the last state on a glitch
  if (!(st & 0x80)) return g_raw_down;                         // no new data yet
  int n = st & 0x0F;
  bool down = false;
  if (n > 0 && n <= 5) {
    uint8_t p[6];
    if (g_gt.reg16_read(0x814F, p, 6)) {
      x = p[1] | (p[2] << 8);
      y = p[3] | (p[4] << 8);
      down = true;
    }
  }
  uint8_t zero = 0;
  g_gt.reg16_write(0x814E, &zero, 1);  // tell the chip we read it
  return down;
}

void touch_read_cb(lv_indev_t*, lv_indev_data_t* data) {
  int x = g_raw_x, y = g_raw_y;
  bool down = g_gt_ok && gt911_read(x, y);
  if (down) {
    g_raw_x = x;
    g_raw_y = y;
  }
  g_raw_down = down;
  int sx = x, sy = y;
  if (board::kTouchSwapXY) std::swap(sx, sy);
  if (board::kTouchMirrorX) sx = board::kLcdWidth - 1 - sx;
  if (board::kTouchMirrorY) sy = board::kLcdHeight - 1 - sy;
  if (sx < 0) sx = 0;
  if (sy < 0) sy = 0;
  if (sx >= board::kLcdWidth) sx = board::kLcdWidth - 1;
  if (sy >= board::kLcdHeight) sy = board::kLcdHeight - 1;
  bool pressed = g_gate ? g_gate(down) : down;
  data->point.x = sx;
  data->point.y = sy;
  data->state = pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

// ---------------------------------------------------------------- panel
bool IRAM_ATTR on_vsync(esp_lcd_panel_handle_t, const esp_lcd_rgb_panel_event_data_t*, void*) {
  BaseType_t woken = pdFALSE;
  xSemaphoreGiveFromISR(g_vsync, &woken);
  return woken == pdTRUE;
}

void flush_cb(lv_display_t* disp, const lv_area_t*, uint8_t* px) {
  if (lv_display_flush_is_last(disp)) {
    // Hand the finished frame buffer to the panel; it switches at the next
    // VSYNC. Wait for that, so LVGL never draws into the buffer on screen.
    xSemaphoreTake(g_vsync, 0);
    esp_lcd_panel_draw_bitmap(g_panel, 0, 0, board::kLcdWidth, board::kLcdHeight, px);
    xSemaphoreTake(g_vsync, pdMS_TO_TICKS(100));
  }
  lv_display_flush_ready(disp);
}

}  // namespace

bool begin(I2cBus& bus, std::string& detail) {
  if (aw9523_find(bus)) {
    aw9523_resets();
  } else {
    detail += "AW9523 not found (touch reset skipped). ";
    ESP_LOGW(TAG, "AW9523 not found");
  }
  g_gt_ok = gt911_begin(bus);
  if (!g_gt_ok) detail += "GT911 touch not found. ";

  esp_lcd_rgb_panel_config_t c = {};
  c.clk_src = LCD_CLK_SRC_DEFAULT;
  c.timings.pclk_hz = board::kLcdPclkHz;
  c.timings.h_res = board::kLcdWidth;
  c.timings.v_res = board::kLcdHeight;
  c.timings.hsync_pulse_width = board::kLcdHsyncPulse;
  c.timings.hsync_back_porch = board::kLcdHsyncBack;
  c.timings.hsync_front_porch = board::kLcdHsyncFront;
  c.timings.vsync_pulse_width = board::kLcdVsyncPulse;
  c.timings.vsync_back_porch = board::kLcdVsyncBack;
  c.timings.vsync_front_porch = board::kLcdVsyncFront;
  c.timings.flags.pclk_active_neg = board::kLcdPclkActiveNeg;
  c.data_width = 16;
  c.in_color_format = LCD_COLOR_FMT_RGB565;
  c.out_color_format = LCD_COLOR_FMT_RGB565;
  c.num_fbs = 2;
  c.bounce_buffer_size_px = static_cast<size_t>(board::kLcdWidth) * board::kLcdBounceLines;
  c.hsync_gpio_num = static_cast<gpio_num_t>(board::kLcdHsync);
  c.vsync_gpio_num = static_cast<gpio_num_t>(board::kLcdVsync);
  c.de_gpio_num = static_cast<gpio_num_t>(board::kLcdDe);
  c.pclk_gpio_num = static_cast<gpio_num_t>(board::kLcdPclk);
  c.disp_gpio_num = GPIO_NUM_NC;
  for (int i = 0; i < 16; ++i) c.data_gpio_nums[i] = static_cast<gpio_num_t>(board::kLcdData[i]);
  c.flags.fb_in_psram = 1;
  esp_err_t e = esp_lcd_new_rgb_panel(&c, &g_panel);
  if (e != ESP_OK) {
    detail += std::string("RGB panel failed: ") + esp_err_to_name(e);
    return false;
  }
  g_vsync = xSemaphoreCreateBinary();
  esp_lcd_rgb_panel_event_callbacks_t cbs = {};
  cbs.on_vsync = on_vsync;
  esp_lcd_rgb_panel_register_event_callbacks(g_panel, &cbs, nullptr);
  esp_lcd_panel_reset(g_panel);
  esp_lcd_panel_init(g_panel);

  void *fb0 = nullptr, *fb1 = nullptr;
  esp_lcd_rgb_panel_get_frame_buffer(g_panel, 2, &fb0, &fb1);
  lv_display_t* disp = lv_display_create(board::kLcdWidth, board::kLcdHeight);
  lv_display_set_color_format(disp, LV_COLOR_FORMAT_RGB565);
  // Direct mode with the panel's own two frame buffers: LVGL redraws only
  // what changed and copies those areas to the other buffer itself.
  lv_display_set_buffers(disp, fb0, fb1, static_cast<uint32_t>(board::kLcdWidth) * board::kLcdHeight * 2,
                         LV_DISPLAY_RENDER_MODE_DIRECT);
  lv_display_set_flush_cb(disp, flush_cb);

  lv_indev_t* tp = lv_indev_create();
  lv_indev_set_type(tp, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(tp, touch_read_cb);
  return true;
}

void set_touch_gate(std::function<bool(bool)> gate) { g_gate = std::move(gate); }

bool raw_touch(int* x, int* y) {
  *x = g_raw_x;
  *y = g_raw_y;
  return g_raw_down;
}

bool touched_now() {
  int x, y;
  return g_gt_ok && gt911_read(x, y);
}

}  // namespace display
