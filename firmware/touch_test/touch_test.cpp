// NexusAid touch test: the smallest check that the 7" board's screen and touch
// work. No LVGL, no sensors, no SD card, no Bluetooth. Only the parts already
// on the board: the RGB panel, the GT911 touch chip and the CH422G expander.
//
// What you should see:
//   * A border round the whole screen: GREEN if the touch chip answered,
//     RED if it did not.
//   * Eight colour bars along the top (red, green, blue, white, yellow, cyan,
//     magenta, grey). Wrong colours mean the colour pins are mixed up.
//   * A small white square in each corner. A missing or cut-off square means
//     the picture is shifted.
//   * A square in the top right that blinks once a second: the program is
//     running.
//   * A dot wherever you touch. Each finger (up to 5) gets its own colour.
//   * The last touch position as numbers in the bottom right (x then y).
//   * A grey box with an X in the bottom left: touch it to clear the dots.
//
// Everything is also printed on the USB serial port (115200 baud), so the
// test still tells you something if the screen stays dark.
//
// All pins come from hal/board_waveshare_lcd7.h, the same file the hub uses,
// so a pass here also checks that file.
#include <cstdint>
#include <cstring>
#include <initializer_list>

#include "board_waveshare_lcd7.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_heap_caps.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_rgb.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace {
const char* TAG = "touch_test";
constexpr int W = board::kLcdWidth;
constexpr int H = board::kLcdHeight;

// ---------------------------------------------------------------- colours (RGB565)
constexpr uint16_t rgb(int r, int g, int b) {
  return static_cast<uint16_t>(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}
constexpr uint16_t kBlack = rgb(0, 0, 0);
constexpr uint16_t kWhite = rgb(255, 255, 255);
constexpr uint16_t kRed = rgb(255, 0, 0);
constexpr uint16_t kGreen = rgb(0, 255, 0);
constexpr uint16_t kBlue = rgb(0, 0, 255);
constexpr uint16_t kYellow = rgb(255, 255, 0);
constexpr uint16_t kCyan = rgb(0, 255, 255);
constexpr uint16_t kMagenta = rgb(255, 0, 255);
constexpr uint16_t kGrey = rgb(128, 128, 128);
constexpr uint16_t kDark = rgb(40, 40, 40);
constexpr uint16_t kBars[8] = {kRed, kGreen, kBlue, kWhite, kYellow, kCyan, kMagenta, kGrey};
constexpr uint16_t kFinger[5] = {kYellow, kCyan, kMagenta, kGreen, kWhite};

// ---------------------------------------------------------------- layout
constexpr int kBorder = 6;
constexpr int kBarTop = kBorder, kBarH = 50;
constexpr int kClearX = kBorder + 10, kClearW = 110, kClearH = 70;
constexpr int kClearY = H - kBorder - 10 - kClearH;
constexpr int kBeatSize = 24;
constexpr int kBeatX = W - kBorder - 10 - kBeatSize, kBeatY = kBarTop + kBarH + 10;
constexpr int kNumScale = 6;  // digits are 3x5 cells, each cell 6 px
constexpr int kNumW = 9 * 4 * kNumScale, kNumH = 5 * kNumScale;
constexpr int kNumX = W - kBorder - 10 - kNumW, kNumY = H - kBorder - 10 - kNumH;
constexpr int kDotR = 10;

// ---------------------------------------------------------------- frame buffer
esp_lcd_panel_handle_t g_panel = nullptr;
uint16_t* g_fb = nullptr;

void show(int x0, int y0, int x1, int y1) {
  // Passing the panel's own frame buffer makes the driver only write back the
  // CPU cache for that area; nothing is copied.
  if (x0 < 0) x0 = 0;
  if (y0 < 0) y0 = 0;
  if (x1 > W) x1 = W;
  if (y1 > H) y1 = H;
  if (x0 >= x1 || y0 >= y1) return;
  esp_lcd_panel_draw_bitmap(g_panel, x0, y0, x1, y1, g_fb);
}

void fill(int x, int y, int w, int h, uint16_t c) {
  int x1 = x + w, y1 = y + h;
  if (x < 0) x = 0;
  if (y < 0) y = 0;
  if (x1 > W) x1 = W;
  if (y1 > H) y1 = H;
  for (int j = y; j < y1; ++j)
    for (int i = x; i < x1; ++i) g_fb[j * W + i] = c;
}

void fill_show(int x, int y, int w, int h, uint16_t c) {
  fill(x, y, w, h, c);
  show(x, y, x + w, y + h);
}

void dot(int cx, int cy, uint16_t c) {
  for (int j = -kDotR; j <= kDotR; ++j)
    for (int i = -kDotR; i <= kDotR; ++i) {
      int x = cx + i, y = cy + j;
      if (i * i + j * j <= kDotR * kDotR && x >= 0 && y >= 0 && x < W && y < H) g_fb[y * W + x] = c;
    }
  show(cx - kDotR, cy - kDotR, cx + kDotR + 1, cy + kDotR + 1);
}

// Digits 0-9 as 3x5 bitmaps, one row per 3 bits.
constexpr uint8_t kDigits[10][5] = {
    {7, 5, 5, 5, 7}, {2, 6, 2, 2, 7}, {7, 1, 7, 4, 7}, {7, 1, 7, 1, 7}, {5, 5, 7, 1, 1},
    {7, 4, 7, 1, 7}, {7, 4, 7, 5, 7}, {7, 1, 1, 1, 1}, {7, 5, 7, 5, 7}, {7, 5, 7, 1, 7},
};

void digit(int x, int y, int d, uint16_t c) {
  for (int r = 0; r < 5; ++r)
    for (int k = 0; k < 3; ++k)
      if (kDigits[d][r] & (4 >> k)) fill(x + k * kNumScale, y + r * kNumScale, kNumScale, kNumScale, c);
}

void number(int x, int y, int v) {  // 4 digits, zero padded
  for (int i = 3; i >= 0; --i) {
    digit(x + i * 4 * kNumScale, y, v % 10, kWhite);
    v /= 10;
  }
}

void show_xy(int x, int y) {
  fill(kNumX, kNumY, kNumW, kNumH, kBlack);
  number(kNumX, kNumY, x);
  number(kNumX + 5 * 4 * kNumScale, kNumY, y);
  show(kNumX, kNumY, kNumX + kNumW, kNumY + kNumH);
}

void draw_clear_box() {
  fill(kClearX, kClearY, kClearW, kClearH, kGrey);
  for (int i = 0; i < kClearH; ++i) {  // an X, 3 px thick
    int a = kClearX + i * kClearW / kClearH, b = kClearX + kClearW - 1 - i * kClearW / kClearH;
    fill(a - 1, kClearY + i, 3, 1, kWhite);
    fill(b - 1, kClearY + i, 3, 1, kWhite);
  }
}

void draw_screen(bool touch_ok) {
  fill(0, 0, W, H, kBlack);
  uint16_t frame = touch_ok ? kGreen : kRed;
  fill(0, 0, W, kBorder, frame);
  fill(0, H - kBorder, W, kBorder, frame);
  fill(0, 0, kBorder, H, frame);
  fill(W - kBorder, 0, kBorder, H, frame);
  int inner = W - 2 * kBorder;
  for (int i = 0; i < 8; ++i) {
    int x0 = kBorder + i * inner / 8, x1 = kBorder + (i + 1) * inner / 8;
    fill(x0, kBarTop, x1 - x0, kBarH, kBars[i]);
  }
  // Corner markers sit on the very edge pixels, over the border.
  fill(0, 0, 12, 12, kWhite);
  fill(W - 12, 0, 12, 12, kWhite);
  fill(0, H - 12, 12, 12, kWhite);
  fill(W - 12, H - 12, 12, 12, kWhite);
  draw_clear_box();
  show(0, 0, W, H);
  show_xy(0, 0);
}

void clear_drawing(bool touch_ok) {
  draw_screen(touch_ok);
  ESP_LOGI(TAG, "cleared");
}

// ---------------------------------------------------------------- I2C, CH422G, GT911
i2c_master_bus_handle_t g_bus = nullptr;
i2c_master_dev_handle_t g_gt = nullptr;

i2c_master_dev_handle_t add_dev(uint8_t addr) {
  i2c_device_config_t c = {};
  c.dev_addr_length = I2C_ADDR_BIT_LEN_7;
  c.device_address = addr;
  c.scl_speed_hz = board::kTouchI2cHz;
  i2c_master_dev_handle_t d = nullptr;
  if (i2c_master_bus_add_device(g_bus, &c, &d) != ESP_OK) return nullptr;
  return d;
}

// The CH422G has one I2C address per command: 0x24 sets the mode, 0x38 sets
// the eight outputs.
bool ch422g_write(uint8_t outputs) {
  static i2c_master_dev_handle_t mode = nullptr, out = nullptr;
  if (!mode) mode = add_dev(board::kCh422gModeAddr);
  if (!out) out = add_dev(board::kCh422gOutAddr);
  if (!mode || !out) return false;
  const uint8_t m = 0x01;  // IO0-7 are outputs
  if (i2c_master_transmit(mode, &m, 1, 50) != ESP_OK) return false;
  return i2c_master_transmit(out, &outputs, 1, 50) == ESP_OK;
}

uint8_t ex_bits(bool touch_rst, bool lcd_rst, bool backlight) {
  // EXIO5 (USB select) stays LOW so the USB-C port marked USB stays connected
  // to the chip. High would switch those pins to the CAN transceiver.
  uint8_t v = 1 << board::kExSdCsBit;  // SD card not selected
  if (touch_rst) v |= 1 << board::kExTouchResetBit;
  if (lcd_rst) v |= 1 << board::kExLcdResetBit;
  if (backlight) v |= 1 << board::kExBacklightBit;
  return v;
}

bool gt_read(uint16_t reg, uint8_t* d, size_t n) {
  uint8_t r[2] = {static_cast<uint8_t>(reg >> 8), static_cast<uint8_t>(reg)};
  return i2c_master_transmit_receive(g_gt, r, 2, d, n, 50) == ESP_OK;
}

bool gt_write1(uint16_t reg, uint8_t v) {
  uint8_t b[3] = {static_cast<uint8_t>(reg >> 8), static_cast<uint8_t>(reg), v};
  return i2c_master_transmit(g_gt, b, 3, 50) == ESP_OK;
}

bool gt911_begin() {
  for (uint8_t a : {board::kGt911Addr, board::kGt911AltAddr}) {
    if (i2c_master_probe(g_bus, a, 50) != ESP_OK) continue;
    g_gt = add_dev(a);
    if (!g_gt) continue;
    uint8_t id[4] = {};
    uint8_t res[4] = {};
    if (!gt_read(0x8140, id, 4)) continue;
    gt_read(0x8048, res, 4);
    ESP_LOGI(TAG, "touch chip '%c%c%c%c' at 0x%02X, says screen is %d x %d", id[0], id[1], id[2],
             id[3] ? id[3] : ' ', a, res[0] | (res[1] << 8), res[2] | (res[3] << 8));
    return true;
  }
  return false;
}

struct Point {
  int id, x, y;
};

// Returns the number of fingers down (0-5), or -1 if nothing new.
int gt911_points(Point* pts) {
  uint8_t st = 0;
  if (!gt_read(0x814E, &st, 1) || !(st & 0x80)) return -1;
  int n = st & 0x0F;
  if (n > 5) n = 0;
  uint8_t buf[5 * 8];
  if (n > 0 && !gt_read(0x814F, buf, n * 8)) n = 0;
  for (int i = 0; i < n; ++i) {
    const uint8_t* p = buf + i * 8;
    int x = p[1] | (p[2] << 8), y = p[3] | (p[4] << 8);
    if (board::kTouchSwapXY) {
      int t = x;
      x = y;
      y = t;
    }
    if (board::kTouchMirrorX) x = W - 1 - x;
    if (board::kTouchMirrorY) y = H - 1 - y;
    pts[i] = {p[0], x, y};
  }
  gt_write1(0x814E, 0);  // tell the chip we have read it
  return n;
}

// ---------------------------------------------------------------- panel
bool panel_begin() {
  esp_lcd_rgb_panel_config_t c = {};
  c.clk_src = LCD_CLK_SRC_DEFAULT;
  c.timings.pclk_hz = board::kLcdPclkHz;
  c.timings.h_res = W;
  c.timings.v_res = H;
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
  c.num_fbs = 1;
  c.bounce_buffer_size_px = static_cast<size_t>(W) * board::kLcdBounceLines;
  c.hsync_gpio_num = static_cast<gpio_num_t>(board::kLcdHsync);
  c.vsync_gpio_num = static_cast<gpio_num_t>(board::kLcdVsync);
  c.de_gpio_num = static_cast<gpio_num_t>(board::kLcdDe);
  c.pclk_gpio_num = static_cast<gpio_num_t>(board::kLcdPclk);
  c.disp_gpio_num = GPIO_NUM_NC;
  for (int i = 0; i < 16; ++i) c.data_gpio_nums[i] = static_cast<gpio_num_t>(board::kLcdData[i]);
  c.flags.fb_in_psram = 1;
  esp_err_t e = esp_lcd_new_rgb_panel(&c, &g_panel);
  if (e != ESP_OK) {
    ESP_LOGE(TAG, "RGB panel failed: %s", esp_err_to_name(e));
    return false;
  }
  esp_lcd_panel_reset(g_panel);
  esp_lcd_panel_init(g_panel);
  void* fb = nullptr;
  esp_lcd_rgb_panel_get_frame_buffer(g_panel, 1, &fb);
  g_fb = static_cast<uint16_t*>(fb);
  return g_fb != nullptr;
}

}  // namespace

extern "C" void app_main(void) {
  ESP_LOGI(TAG, "NexusAid touch test, board: %s", board::kName);
  ESP_LOGI(TAG, "PSRAM free: %u bytes", static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)));

  // I2C bus shared by touch and the expander.
  i2c_master_bus_config_t bc = {};
  bc.i2c_port = static_cast<i2c_port_num_t>(board::kTouchI2cPort);
  bc.sda_io_num = static_cast<gpio_num_t>(board::kTouchSda);
  bc.scl_io_num = static_cast<gpio_num_t>(board::kTouchScl);
  bc.clk_source = I2C_CLK_SRC_DEFAULT;
  bc.glitch_ignore_cnt = 7;
  bc.flags.enable_internal_pullup = true;
  if (i2c_new_master_bus(&bc, &g_bus) != ESP_OK) ESP_LOGE(TAG, "I2C bus failed");

  if (g_bus) {
    for (uint8_t a = 0x08; a < 0x78; ++a)
      if (i2c_master_probe(g_bus, a, 20) == ESP_OK) ESP_LOGI(TAG, "I2C device at 0x%02X", a);
  }

  // Reset LCD and touch through the expander. GPIO4 (touch INT) is held low
  // during the reset so the GT911 takes address 0x5D (Waveshare's sequence).
  gpio_config_t io = {};
  io.pin_bit_mask = 1ULL << board::kTouchIntGpio;
  io.mode = GPIO_MODE_OUTPUT;
  gpio_config(&io);
  gpio_set_level(static_cast<gpio_num_t>(board::kTouchIntGpio), 0);
  bool ex_ok = g_bus && ch422g_write(ex_bits(false, false, false));
  if (!ex_ok) ESP_LOGE(TAG, "CH422G expander did not answer: no reset, no backlight");
  vTaskDelay(pdMS_TO_TICKS(100));
  if (ex_ok) ch422g_write(ex_bits(true, true, false));
  vTaskDelay(pdMS_TO_TICKS(200));
  io.mode = GPIO_MODE_INPUT;
  gpio_config(&io);

  bool touch_ok = g_bus && gt911_begin();
  if (!touch_ok) ESP_LOGE(TAG, "GT911 touch chip not found: border will be RED");

  if (!panel_begin()) {
    ESP_LOGE(TAG, "screen could not start; touch still printed below");
  } else {
    draw_screen(touch_ok);
    ESP_LOGI(TAG, "screen drawn");
  }
  if (ex_ok) ch422g_write(ex_bits(true, true, true));  // backlight on after the first picture
  ESP_LOGI(TAG, "ready: touch the screen");

  bool beat = false;
  int64_t next_beat = 0;
  bool was_down = false;
  int last_x = -1, last_y = -1;
  for (;;) {
    int64_t now = esp_timer_get_time();
    if (g_fb && now >= next_beat) {
      beat = !beat;
      fill_show(kBeatX, kBeatY, kBeatSize, kBeatSize, beat ? kWhite : kDark);
      next_beat = now + 500000;
    }
    if (touch_ok) {
      Point pts[5];
      int n = gt911_points(pts);
      if (n >= 0) {
        bool down = n > 0;
        if (down && !was_down) {
          int x = pts[0].x, y = pts[0].y;
          bool in_clear = x >= kClearX && x < kClearX + kClearW && y >= kClearY && y < kClearY + kClearH;
          if (in_clear && g_fb) clear_drawing(touch_ok);
        }
        for (int i = 0; i < n; ++i) {
          const Point& p = pts[i];
          if (g_fb && p.x >= 0 && p.y >= 0 && p.x < W && p.y < H) dot(p.x, p.y, kFinger[p.id % 5]);
          if (p.x != last_x || p.y != last_y || !was_down) {
            ESP_LOGI(TAG, "finger %d: x=%d y=%d (%d down)", p.id, p.x, p.y, n);
          }
        }
        if (n > 0) {
          if ((pts[0].x != last_x || pts[0].y != last_y) && g_fb) show_xy(pts[0].x, pts[0].y);
          last_x = pts[0].x;
          last_y = pts[0].y;
        }
        if (!down && was_down) ESP_LOGI(TAG, "lifted");
        was_down = down;
      }
    }
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}
