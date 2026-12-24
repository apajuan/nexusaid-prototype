// Event log storage (R5.1, R5.3, R5.4, R5.6, gap 5).
//
// Internal flash (LittleFS) is the main copy and is always written first.
// When an SD card is in, every new line is copied to sdcard/events.csv. When a
// card is missing, lines wait in flash and are copied over when a card comes
// back. A card that the kit has not seen before gets the full history.
//
// Files in internal flash:
//   events.csv           current log, with a header line
//   events.1.csv ...     older logs (rotated at 1 MB, 3 kept)
//   sync.txt             "<kit id> <card id> <file index> <byte offset>": next byte to copy
// Files on the card:
//   events.csv           everything, oldest first
//   nexusaid_id.txt      which kit/card pairing this is
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

// Small file system interface. Paths are relative to the file system root.
// The ESP32 version wraps VFS (LittleFS, FAT on SD); the PC version wraps a
// folder or memory.
class FileSystem {
 public:
  virtual ~FileSystem() = default;
  virtual bool available() = 0;
  // Append and, if sync, flush to the medium before returning (R5.4).
  virtual bool append(const std::string& path, const std::string& data, bool sync) = 0;
  // Read from offset. max < 0 reads to the end.
  virtual bool read(const std::string& path, std::string& out, long offset = 0, long max = -1) = 0;
  virtual long size(const std::string& path) = 0;  // -1 if missing
  // Write a whole small file so a power cut leaves either the old or the new one.
  virtual bool write_atomic(const std::string& path, const std::string& data) = 0;
  virtual bool remove(const std::string& path) = 0;
  virtual bool rename(const std::string& from, const std::string& to) = 0;
};

class KeyValueStore {
 public:
  virtual ~KeyValueStore() = default;
  virtual bool get_int(const char* key, int32_t& out) = 0;
  virtual bool set_int(const char* key, int32_t v) = 0;
  virtual bool erase(const char* key) = 0;
};

class LogStore {
 public:
  LogStore(FileSystem& internal, FileSystem* sd) : in_(internal), sd_(sd) {}
  // Repair a cut-off last line, add the header if new, read sync state.
  bool begin(uint32_t random_id);
  // Append one complete line ("...\n"). Returns false if internal flash failed.
  bool append(const std::string& line);
  // Copy waiting lines to the card. Call after append and every few seconds.
  void sync_to_sd();

  bool internal_ok() const { return internal_ok_; }
  bool sd_present();
  bool sd_ok() const { return sd_ok_; }
  long pending_bytes();  // bytes not on the card yet
  bool sd_error() const { return sd_error_; }

  // Hand every whole line in flash to fn, oldest first (R5.5). Reads in small
  // pieces: the log can grow to about 4 MB, which would not fit in memory
  // next to the two screen buffers.
  void for_each_line(const std::function<void(const std::string&)>& fn);
  // The last n lines. Reads only the end of the log.
  std::vector<std::string> tail(int n);
  // Copy the full log to the card under name (R5.6). False if no card.
  bool export_to_sd(const std::string& name, std::string& msg);
  // Write a small text file to the card, or to flash if no card (R6.3).
  bool write_report(const std::string& name, const std::string& text, bool& on_card);

  static std::string archive_name(int k);  // 0 -> events.csv, 1 -> events.1.csv
  int rotations() const { return rotations_; }
  // Notes the store wants logged (gaps on the card etc). Cleared on read.
  std::vector<std::string> take_notes();
  // Called between pieces of a long read or copy, to feed the watchdog.
  void set_busy_hook(std::function<void()> fn) { busy_ = std::move(fn); }

 private:
  void busy() {
    if (busy_) busy_();
  }
  void rotate();
  bool ensure_newline(FileSystem& fs, const std::string& path);
  void load_sync();
  void save_sync();
  bool start_new_card();

  FileSystem& in_;
  FileSystem* sd_;
  bool internal_ok_ = false;
  bool sd_ok_ = false;
  bool sd_error_ = false;
  bool sd_checked_ = false;  // newline check done since mount
  std::string kit_id_;
  std::string sync_card_;
  int sync_k_ = 0;
  long sync_off_ = 0;
  int rotations_ = 0;
  std::vector<std::string> notes_;
  std::function<void()> busy_;
};
