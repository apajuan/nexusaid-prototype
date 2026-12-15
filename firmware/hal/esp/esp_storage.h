// Internal flash (LittleFS), SD card (FAT) and NVS key-value store.
#pragma once
#include <string>

#include "posix_fs.h"
#include "storage.h"

// LittleFS on the "storage" partition at /flash. LittleFS is copy-on-write,
// so a power cut during a write leaves the old data whole (gap 5).
bool mount_internal_flash(std::string& detail);

// SD card at /sdcard. Mounted on demand and unmounted when it stops
// answering, so the card can be taken out and put back while running.
class SdCard {
 public:
  void begin();
  // Called through PosixFs::available(). Cheap when mounted (one CMD13).
  bool check();
  bool mounted() const { return card_ != nullptr; }
  std::string info() const;

 private:
  bool mount();
  void unmount();
  void* card_ = nullptr;  // sdmmc_card_t*
  int64_t next_try_us_ = 0;
};

class NvsKv : public KeyValueStore {
 public:
  bool begin();  // nvs_flash_init (erases and retries if the layout changed)
  bool get_int(const char* key, int32_t& out) override;
  bool set_int(const char* key, int32_t v) override;
  bool erase(const char* key) override;

 private:
  uint32_t h_ = 0;
  bool ok_ = false;
};
