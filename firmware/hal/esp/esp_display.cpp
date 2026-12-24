#include "esp_display.h"

#include <cstdio>
#include <string>

#include "board_waveshare_lcd7.h"
#include "driver/gpio.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_rgb.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

namespace display {
namespace {
const char* TAG = "display";

esp_lcd_panel_handle_t g_panel = nullptr;
SemaphoreHandle_t g_fb_free = nullptr;
I2cBus* g_bus = nullptr;
I2cDev g_gt;
bool g_gt_ok = false;
std::function<bool(bool)> g_gate;
int g_raw_x = 0, g_raw_y = 0;
bool g_raw_down = false;
int g_gt_fails = 0;  // failed touch reads in a row
Perf g_perf;
int64_t g_render_t0 = 0;

// ---------------------------------------------------------------- resets
// Waveshare's sequence: LCD and touch resets low through the CH422G, touch
// INT (GPIO4) low so the GT911 picks address 0x5D, release, wait, then let
// INT float as an input again.
void reset_lcd_and_touch(Ch422g& ex) {
  gpio_config_t io = {};
  io.pin_bit_mask = 1ULL << board::kTouchIntGpio;
  io.mode = GPIO_MODE_OUTPUT;
  gpio_config(&io);
  gpio_set_level(static_cast<gpio_num_t>(board::kTouchIntGpio), 0);
  ex.set(board::kExTouchResetBit, false);
  ex.set(board::kExLcdResetBit, false);
  vTaskDelay(pdMS_TO_TICKS(100));
  ex.set(board::kExTouchResetBit, true);
  ex.set(board::kExLcdResetBit, true);
  vTaskDelay(pdMS_TO_TICKS(200));  // GT911 needs >= 50 ms before I2C
  io.mode = GPIO_MODE_INPUT;
  gpio_config(&io);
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

// Reads in a row that may fail before a held finger counts as lifted.
// Without a limit, a loose I2C cable during a tap would leave the screen
// "pressed" for good, and it would never go to sleep.
constexpr int kMaxTouchFails = 5;

bool gt911_read(int& x, int& y) {
  uint8_t st = 0;
  if (!g_gt.reg16_read(0x814E, &st, 1)) {
    if (g_gt_fails < kMaxTouchFails) ++g_gt_fails;
    return g_gt_fails < kMaxTouchFails && g_raw_down;  // keep the last state on a short glitch
  }
  g_gt_fails = 0;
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
  const int64_t t0 = esp_timer_get_time();
  if (!g_gt_ok) {  // not found at boot: look again every 3 s
    static int64_t next = 0;
    if (t0 >= next) {
      next = t0 + 3000000;
      g_gt_ok = g_bus && gt911_begin(*g_bus);
    }
  }
  bool down = g_gt_ok && gt911_read(x, y);
  g_perf.touch_us += static_cast<uint32_t>(esp_timer_get_time() - t0);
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
// Runs when the driver has copied the last line of a frame out of PSRAM and
// has picked the frame buffer for the next one. From here on the other buffer
// is free to draw into.
//
// Do not use on_vsync for this. With bounce buffers the driver reads ahead of
// the panel, so it picks the next buffer about two bounce buffers (40 lines)
// before VSYNC. A frame handed over in that gap is not shown until the frame
// after, but VSYNC would already say "done". LVGL then drew into the buffer
// still on screen, which showed as flicker while scrolling (up to v0.2.7).
bool IRAM_ATTR on_fb_complete(esp_lcd_panel_handle_t, const esp_lcd_rgb_panel_event_data_t*, void*) {
  BaseType_t woken = pdFALSE;
  xSemaphoreGiveFromISR(g_fb_free, &woken);
  return woken == pdTRUE;
}

void flush_cb(lv_display_t* disp, const lv_area_t*, uint8_t* px) {
  if (lv_display_flush_is_last(disp)) {
    // Hand over the finished frame buffer, then wait until the driver has
    // really switched to it. The order matters: an event from before the
    // hand-over says nothing about this frame, so it is thrown away after it.
    esp_lcd_panel_draw_bitmap(g_panel, 0, 0, board::kLcdWidth, board::kLcdHeight, px);
    xSemaphoreTake(g_fb_free, 0);
    xSemaphoreTake(g_fb_free, pdMS_TO_TICKS(100));
    ++g_perf.frames;
  }
  lv_display_flush_ready(disp);
}

}  // namespace

bool begin(I2cBus& bus, Ch422g& ex, std::string& detail) {
  if (ex.ok()) {
    reset_lcd_and_touch(ex);
  } else {
    detail += "CH422G expander not found (LCD and touch reset skipped). ";
    ESP_LOGW(TAG, "CH422G not found");
  }
  g_bus = &bus;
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
  // Create the panel from a task on core 0: its interrupt (which copies the
  // picture from PSRAM through the bounce buffers) then runs on core 0, and
  // core 1 is left for LVGL and the hub.
  struct Job {
    const esp_lcd_rgb_panel_config_t* c;
    esp_err_t e;
    SemaphoreHandle_t done;
  } job = {&c, ESP_FAIL, xSemaphoreCreateBinary()};
  xTaskCreatePinnedToCore(
      [](void* arg) {
        Job* j = static_cast<Job*>(arg);
        j->e = esp_lcd_new_rgb_panel(j->c, &g_panel);
        xSemaphoreGive(j->done);
        vTaskDelete(nullptr);
      },
      "lcd_init", 4096, &job, 5, nullptr, 0);
  xSemaphoreTake(job.done, portMAX_DELAY);
  if (job.e == ESP_ERR_NO_MEM && board::kLcdBounceLinesFallback < board::kLcdBounceLines) {
    // Not enough internal RAM for the big bounce buffers: use the small ones.
    ESP_LOGW(TAG, "bounce buffers: no room for %d lines, using %d", board::kLcdBounceLines,
             board::kLcdBounceLinesFallback);
    c.bounce_buffer_size_px = static_cast<size_t>(board::kLcdWidth) * board::kLcdBounceLinesFallback;
    xTaskCreatePinnedToCore(
        [](void* arg) {
          Job* j = static_cast<Job*>(arg);
          j->e = esp_lcd_new_rgb_panel(j->c, &g_panel);
          xSemaphoreGive(j->done);
          vTaskDelete(nullptr);
        },
        "lcd_init", 4096, &job, 5, nullptr, 0);
    xSemaphoreTake(job.done, portMAX_DELAY);
  }
  vSemaphoreDelete(job.done);
  esp_err_t e = job.e;
  ESP_LOGI(TAG, "RGB panel: bounce buffers %u lines, internal RAM free %uk",
           static_cast<unsigned>(c.bounce_buffer_size_px / board::kLcdWidth),
           static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
  if (e != ESP_OK) {
    detail += std::string("RGB panel failed: ") + esp_err_to_name(e);
    return false;
  }
  g_fb_free = xSemaphoreCreateBinary();
  esp_lcd_rgb_panel_event_callbacks_t cbs = {};
  cbs.on_frame_buf_complete = on_fb_complete;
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
  lv_display_add_event_cb(disp, [](lv_event_t*) { g_render_t0 = esp_timer_get_time(); }, LV_EVENT_RENDER_START,
                          nullptr);
  lv_display_add_event_cb(disp, [](lv_event_t*) {
    if (!g_render_t0) return;
    uint32_t us = static_cast<uint32_t>(esp_timer_get_time() - g_render_t0);
    g_render_t0 = 0;
    g_perf.render_us += us;
    if (us > g_perf.render_max_us) g_perf.render_max_us = us;
  }, LV_EVENT_RENDER_READY, nullptr);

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

Perf take_perf() {
  Perf p = g_perf;
  g_perf = Perf{};
  return p;
}

bool touched_now() {
  int x, y;
  return g_gt_ok && gt911_read(x, y);
}

}  // namespace display
