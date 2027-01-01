#include "esp_console_io.h"

#include <cstdio>
#include <deque>
#include <mutex>

#include "driver/uart.h"
#include "driver/usb_serial_jtag.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace console_io {
namespace {
std::mutex g_mu;
std::deque<std::string> g_lines;
bool g_uart = false, g_usb = false;

struct LineBuf {
  std::string cur;
  void feed(const uint8_t* d, int n) {
    for (int i = 0; i < n; ++i) {
      char c = static_cast<char>(d[i]);
      if (c == '\r' || c == '\n') {
        if (!cur.empty()) {
          std::lock_guard<std::mutex> l(g_mu);
          if (g_lines.size() < 16) g_lines.push_back(cur);
        }
        cur.clear();
      } else if (c == 0x08 || c == 0x7F) {
        if (!cur.empty()) cur.pop_back();
      } else if (cur.size() < 200 && c >= 0x20) {
        cur.push_back(c);
      }
    }
  }
};

void reader(void*) {
  LineBuf u, j;
  uint8_t b[64];
  for (;;) {
    bool any = false;
    if (g_uart) {
      int n = uart_read_bytes(UART_NUM_0, b, sizeof b, 0);
      if (n > 0) {
        u.feed(b, n);
        any = true;
      }
    }
    if (g_usb) {
      int n = usb_serial_jtag_read_bytes(b, sizeof b, 0);
      if (n > 0) {
        j.feed(b, n);
        any = true;
      }
    }
    if (!any) vTaskDelay(pdMS_TO_TICKS(20));
  }
}
}  // namespace

void begin() {
  // UART0 is the console on boards with a USB-serial chip.
  g_uart = uart_driver_install(UART_NUM_0, 512, 0, 0, nullptr, 0) == ESP_OK;
  // Native USB (USB-Serial-JTAG) on boards without one.
  usb_serial_jtag_driver_config_t c = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
  g_usb = usb_serial_jtag_driver_install(&c) == ESP_OK;
  xTaskCreate(reader, "console", 3072, nullptr, 2, nullptr);
}

bool take_line(std::string& out) {
  std::lock_guard<std::mutex> l(g_mu);
  if (g_lines.empty()) return false;
  out = g_lines.front();
  g_lines.pop_front();
  return true;
}

void print(const std::string& s) {
  fwrite(s.data(), 1, s.size(), stdout);
  fflush(stdout);
}

}  // namespace console_io
