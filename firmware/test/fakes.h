// In-memory file system and key-value store for unit tests.
#pragma once
#include <algorithm>
#include <map>
#include <string>

#include "storage.h"

class MemFs : public FileSystem {
 public:
  bool present = true;
  bool fail_writes = false;
  std::map<std::string, std::string> files;
  // Power cut: the next append writes only this many bytes, then "dies".
  long cut_next_append_at = -1;
  size_t biggest_read = 0;  // largest single read, to catch code that loads a whole log

  bool available() override { return present; }
  bool append(const std::string& p, const std::string& d, bool) override {
    if (!present || fail_writes) return false;
    if (cut_next_append_at >= 0) {
      files[p] += d.substr(0, static_cast<size_t>(cut_next_append_at));
      cut_next_append_at = -1;
      return false;
    }
    files[p] += d;
    return true;
  }
  bool read(const std::string& p, std::string& out, long off, long max) override {
    out.clear();
    if (!present) return false;
    auto it = files.find(p);
    if (it == files.end()) return false;
    if (off > static_cast<long>(it->second.size())) return true;
    out = max < 0 ? it->second.substr(off) : it->second.substr(off, max);
    biggest_read = std::max(biggest_read, out.size());
    return true;
  }
  long size(const std::string& p) override {
    if (!present) return -1;
    auto it = files.find(p);
    return it == files.end() ? -1 : static_cast<long>(it->second.size());
  }
  bool write_atomic(const std::string& p, const std::string& d) override {
    if (!present || fail_writes) return false;
    files[p] = d;
    return true;
  }
  bool remove(const std::string& p) override { return present && files.erase(p) > 0; }
  bool rename(const std::string& a, const std::string& b) override {
    if (!present || !files.count(a)) return false;
    files[b] = files[a];
    files.erase(a);
    return true;
  }
};

class MemKv : public KeyValueStore {
 public:
  std::map<std::string, int32_t> v;
  bool get_int(const char* k, int32_t& o) override {
    auto it = v.find(k);
    if (it == v.end()) return false;
    o = it->second;
    return true;
  }
  bool set_int(const char* k, int32_t x) override {
    v[k] = x;
    return true;
  }
  bool erase(const char* k) override { return v.erase(k) > 0; }
};
