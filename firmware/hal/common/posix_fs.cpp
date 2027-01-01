#include "posix_fs.h"

#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>

bool PosixFs::available() {
  if (hook_) mounted_ = hook_();
  return mounted_;
}

bool PosixFs::append(const std::string& path, const std::string& data, bool sync) {
  if (!mounted_) return false;
  FILE* f = fopen(full(path).c_str(), "ab");
  if (!f) return false;
  bool ok = fwrite(data.data(), 1, data.size(), f) == data.size();
  ok = fflush(f) == 0 && ok;
  if (sync) ok = fsync(fileno(f)) == 0 && ok;
  ok = fclose(f) == 0 && ok;
  return ok;
}

bool PosixFs::read(const std::string& path, std::string& out, long offset, long max) {
  out.clear();
  if (!mounted_) return false;
  FILE* f = fopen(full(path).c_str(), "rb");
  if (!f) return false;
  if (offset > 0 && fseek(f, offset, SEEK_SET) != 0) {
    fclose(f);
    return false;
  }
  char buf[1024];
  long left = max;
  while (max < 0 || left > 0) {
    size_t want = sizeof buf;
    if (max >= 0 && static_cast<long>(want) > left) want = static_cast<size_t>(left);
    size_t n = fread(buf, 1, want, f);
    if (n == 0) break;
    out.append(buf, n);
    if (max >= 0) left -= static_cast<long>(n);
  }
  fclose(f);
  return true;
}

long PosixFs::size(const std::string& path) {
  if (!mounted_) return -1;
  struct stat st;
  if (stat(full(path).c_str(), &st) != 0) return -1;
  return static_cast<long>(st.st_size);
}

bool PosixFs::write_atomic(const std::string& path, const std::string& data) {
  if (!mounted_) return false;
  const std::string tmp = full(path) + ".tmp";
  FILE* f = fopen(tmp.c_str(), "wb");
  if (!f) return false;
  bool ok = fwrite(data.data(), 1, data.size(), f) == data.size();
  ok = fflush(f) == 0 && ok;
  ok = fsync(fileno(f)) == 0 && ok;
  ok = fclose(f) == 0 && ok;
  if (!ok) return false;
  if (::rename(tmp.c_str(), full(path).c_str()) == 0) return true;
  // FAT cannot rename over an existing file.
  ::remove(full(path).c_str());
  return ::rename(tmp.c_str(), full(path).c_str()) == 0;
}

bool PosixFs::remove(const std::string& path) {
  if (!mounted_) return false;
  return ::remove(full(path).c_str()) == 0;
}

bool PosixFs::rename(const std::string& from, const std::string& to) {
  if (!mounted_) return false;
  return ::rename(full(from).c_str(), full(to).c_str()) == 0;
}
