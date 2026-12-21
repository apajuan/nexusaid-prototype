#include "esp_storage.h"

#include <cstdio>

#include "board_waveshare_lcd7.h"
#include "config_defaults.h"
#include "driver/sdmmc_host.h"
#include "driver/sdspi_host.h"
#include "esp_littlefs.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_vfs_fat.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "sdmmc_cmd.h"

namespace {
const char* TAG = "storage";
constexpr const char* kSdRoot = "/sdcard";
}  // namespace

bool mount_internal_flash(std::string& detail) {
  esp_vfs_littlefs_conf_t c = {};
  c.base_path = "/flash";
  c.partition_label = "storage";
  c.format_if_mount_failed = true;  // first boot: an empty partition
  c.dont_mount = false;
  esp_err_t e = esp_vfs_littlefs_register(&c);
  if (e != ESP_OK) {
    detail = std::string("LittleFS mount failed: ") + esp_err_to_name(e);
    ESP_LOGE(TAG, "%s", detail.c_str());
    return false;
  }
  size_t total = 0, used = 0;
  esp_littlefs_info("storage", &total, &used);
  char b[96];
  snprintf(b, sizeof b, "LittleFS %u kB, %u kB used", static_cast<unsigned>(total / 1024),
           static_cast<unsigned>(used / 1024));
  detail = b;
  return true;
}

// ---------------------------------------------------------------- SD
void SdCard::begin() { next_try_us_ = 0; }

bool SdCard::mount() {
  if (board::kSdMode == board::SdMode::None) return false;
  esp_vfs_fat_sdmmc_mount_config_t mc = {};
  mc.format_if_mount_failed = false;  // never wipe a card someone put in
  mc.max_files = 4;
  mc.allocation_unit_size = 16 * 1024;
  sdmmc_card_t* card = nullptr;
  esp_err_t e;
  if (board::kSdMode == board::SdMode::Sdmmc1Bit) {
    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    host.max_freq_khz = board::kSdFreqKhz;
    sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
    slot.width = 1;
    slot.clk = static_cast<gpio_num_t>(board::kSdClk);
    slot.cmd = static_cast<gpio_num_t>(board::kSdCmd);
    slot.d0 = static_cast<gpio_num_t>(board::kSdD0);
    slot.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;  // backup only; use 10k externals
    e = esp_vfs_fat_sdmmc_mount(kSdRoot, &host, &slot, &mc, &card);
  } else {
    // SPI mode: the Waveshare board's own TF slot. Its chip select sits on the
    // CH422G and is held low, so the driver gets no CS pin.
    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.max_freq_khz = board::kSdFreqKhz;
    static bool bus_ready = false;
    if (!bus_ready) {
      spi_bus_config_t bus = {};
      bus.mosi_io_num = board::kSdMosi;
      bus.miso_io_num = board::kSdMiso;
      bus.sclk_io_num = board::kSdSck;
      bus.quadwp_io_num = -1;
      bus.quadhd_io_num = -1;
      bus.max_transfer_sz = 4000;
      esp_err_t be = spi_bus_initialize(static_cast<spi_host_device_t>(host.slot), &bus, SDSPI_DEFAULT_DMA);
      if (be != ESP_OK && be != ESP_ERR_INVALID_STATE) {
        ESP_LOGW(TAG, "SPI bus for SD failed (%s)", esp_err_to_name(be));
        return false;
      }
      bus_ready = true;
    }
    sdspi_device_config_t dev = SDSPI_DEVICE_CONFIG_DEFAULT();
    dev.gpio_cs = static_cast<gpio_num_t>(board::kSdCs);  // -1: no CS pin
    dev.host_id = static_cast<spi_host_device_t>(host.slot);
    e = esp_vfs_fat_sdspi_mount(kSdRoot, &host, &dev, &mc, &card);
  }
  if (e != ESP_OK) {
    ESP_LOGI(TAG, "no card (%s)", esp_err_to_name(e));
    return false;
  }
  card_ = card;
  ESP_LOGI(TAG, "card mounted: %s", info().c_str());
  return true;
}

void SdCard::unmount() {
  if (!card_) return;
  esp_vfs_fat_sdcard_unmount(kSdRoot, static_cast<sdmmc_card_t*>(card_));
  card_ = nullptr;
  ESP_LOGW(TAG, "card gone, unmounted");
}

bool SdCard::check() {
  const int64_t now = esp_timer_get_time();
  if (card_) {
    if (sdmmc_get_status(static_cast<sdmmc_card_t*>(card_)) == ESP_OK) return true;
    unmount();
    next_try_us_ = now + static_cast<int64_t>(cfg::kSdRetrySec) * 1000000;
    return false;
  }
  if (now < next_try_us_) return false;
  next_try_us_ = now + static_cast<int64_t>(cfg::kSdRetrySec) * 1000000;
  return mount();
}

std::string SdCard::info() const {
  if (!card_) return "no card";
  const sdmmc_card_t* c = static_cast<const sdmmc_card_t*>(card_);
  char b[96];
  unsigned long long mb = static_cast<unsigned long long>(c->csd.capacity) * c->csd.sector_size / (1024 * 1024);
  snprintf(b, sizeof b, "%s %llu MB", c->cid.name, mb);
  return b;
}

// ---------------------------------------------------------------- NVS
bool NvsKv::begin() {
  esp_err_t e = nvs_flash_init();
  if (e == ESP_ERR_NVS_NO_FREE_PAGES || e == ESP_ERR_NVS_NEW_VERSION_FOUND) {
    // Only happens after a partition layout change. Settings go back to
    // defaults; the log on LittleFS is not touched.
    nvs_flash_erase();
    e = nvs_flash_init();
  }
  if (e != ESP_OK) return false;
  nvs_handle_t h;
  if (nvs_open("nexusaid", NVS_READWRITE, &h) != ESP_OK) return false;
  h_ = h;
  ok_ = true;
  return true;
}

bool NvsKv::get_int(const char* key, int32_t& out) { return ok_ && nvs_get_i32(h_, key, &out) == ESP_OK; }

bool NvsKv::set_int(const char* key, int32_t v) {
  if (!ok_) return false;
  int32_t old;
  if (nvs_get_i32(h_, key, &old) == ESP_OK && old == v) return true;  // spare the flash
  return nvs_set_i32(h_, key, v) == ESP_OK && nvs_commit(h_) == ESP_OK;
}

bool NvsKv::erase(const char* key) {
  if (!ok_) return false;
  esp_err_t e = nvs_erase_key(h_, key);
  if (e == ESP_ERR_NVS_NOT_FOUND) return true;
  return e == ESP_OK && nvs_commit(h_) == ESP_OK;
}
