#include "esp_board.h"

#include <cstdio>
#include <cstring>

#include "esp_chip_info.h"
#include "esp_heap_caps.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

std::vector<uint8_t> EspBoard::i2c_scan_sensors() { return sensor_bus ? sensor_bus->scan() : std::vector<uint8_t>{}; }
std::vector<uint8_t> EspBoard::i2c_scan_touch() { return touch_bus ? touch_bus->scan() : std::vector<uint8_t>{}; }

bool EspBoard::sd_selftest(std::string& detail) {
  if (!sd || !sd->check()) {
    detail = "No card found (check it is pushed in, FAT32, 32 GB or less)";
    return false;
  }
  const char* path = "/sdcard/selftest.tmp";
  const char* text = "NexusAid SD self-test 0123456789\n";
  FILE* f = fopen(path, "wb");
  if (!f) {
    detail = "Card found but could not create a file (write-protected or full?)";
    return false;
  }
  bool ok = fputs(text, f) >= 0 && fflush(f) == 0;
  fclose(f);
  char back[64] = {};
  f = fopen(path, "rb");
  if (f) {
    size_t n = fread(back, 1, sizeof back - 1, f);
    back[n] = 0;
    fclose(f);
  }
  ok = ok && strcmp(back, text) == 0;
  bool removed = remove(path) == 0;
  detail = sd->info() + (ok && removed ? ": wrote, read back and deleted a test file" : ": read-back did not match");
  return ok && removed;
}

std::string EspBoard::reset_reason() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON: return "poweron";
    case ESP_RST_SW: return "software";
    case ESP_RST_PANIC: return "crash";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT: return "watchdog";
    case ESP_RST_BROWNOUT: return "brownout";
    case ESP_RST_EXT: return "reset_pin";
    case ESP_RST_DEEPSLEEP: return "deepsleep";
    default: return "other";
  }
}

std::string EspBoard::chip_info() {
  esp_chip_info_t c;
  esp_chip_info(&c);
  char b[128];
  snprintf(b, sizeof b, "ESP32-S3 rev %d.%d, %d cores, PSRAM %u kB free, RAM %u kB free", c.revision / 100,
           c.revision % 100, c.cores, static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024),
           static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
  return b;
}

void EspBoard::reboot() {
  vTaskDelay(pdMS_TO_TICKS(100));  // let the last log line reach the serial port
  esp_restart();
}

MonoMs EspBoard::mono_ms() { return esp_timer_get_time() / 1000; }
