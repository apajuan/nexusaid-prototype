// FileSystem on top of POSIX stdio. Works on the PC and on the ESP32 VFS
// (LittleFS at /flash, FAT on the SD card at /sdcard).
#pragma once
#include <functional>
#include <string>

#include "storage.h"

class PosixFs : public FileSystem {
 public:
  explicit PosixFs(std::string root) : root_(std::move(root)) {}
  // Called by available(); lets the SD driver mount on demand.
  void set_available_hook(std::function<bool()> f) { hook_ = std::move(f); }
  void set_mounted(bool m) { mounted_ = m; }
  const std::string& root() const { return root_; }

  bool available() override;
  bool append(const std::string& path, const std::string& data, bool sync) override;
  bool read(const std::string& path, std::string& out, long offset, long max) override;
  long size(const std::string& path) override;
  bool write_atomic(const std::string& path, const std::string& data) override;
  bool remove(const std::string& path) override;
  bool rename(const std::string& from, const std::string& to) override;

 private:
  std::string full(const std::string& p) const { return root_ + "/" + p; }
  std::string root_;
  bool mounted_ = true;
  std::function<bool()> hook_;
};
