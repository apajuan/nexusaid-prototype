#include "storage.h"

#include <algorithm>
#include <cstdio>
#include <sstream>

#include "config_defaults.h"
#include "eventlog.h"

namespace {
const char* kSync = "sync.txt";
const char* kSdLog = "events.csv";
const char* kSdId = "nexusaid_id.txt";
constexpr long kReadPiece = 16 * 1024;
std::string header_line() { return std::string(eventlog::kHeader) + "\n"; }
}  // namespace

std::string LogStore::archive_name(int k) {
  if (k == 0) return "events.csv";
  return "events." + std::to_string(k) + ".csv";
}

bool LogStore::ensure_newline(FileSystem& fs, const std::string& path) {
  long n = fs.size(path);
  if (n <= 0) return true;
  std::string last;
  if (!fs.read(path, last, n - 1, 1)) return false;
  if (!last.empty() && last[0] != '\n') {
    notes_.push_back("repaired_cut_line file=" + path);
    return fs.append(path, "\n", true);
  }
  return true;
}

bool LogStore::begin(uint32_t random_id) {
  char b[16];
  snprintf(b, sizeof b, "%08x", static_cast<unsigned>(random_id));
  internal_ok_ = in_.available();
  if (!internal_ok_) return false;
  if (!ensure_newline(in_, archive_name(0))) internal_ok_ = false;
  if (in_.size(archive_name(0)) <= 0) internal_ok_ = in_.append(archive_name(0), header_line(), true);
  load_sync();
  if (kit_id_.empty()) kit_id_ = b;
  return internal_ok_;
}

void LogStore::load_sync() {
  std::string s;
  sync_card_ = "-";
  sync_k_ = 0;
  sync_off_ = 0;
  kit_id_.clear();
  if (in_.read(kSync, s)) {
    std::istringstream is(s);
    std::string kit;
    is >> kit >> sync_card_ >> sync_k_ >> sync_off_;
    if (!is.fail()) kit_id_ = kit;
    if (is.fail()) {
      sync_card_ = "-";
      sync_k_ = 0;
      sync_off_ = 0;
    }
  }
  // The old (first) copy point must still exist.
  if (sync_k_ > cfg::kLogKeepArchives) sync_k_ = cfg::kLogKeepArchives;
}

void LogStore::save_sync() {
  std::string s = kit_id_ + " " + sync_card_ + " " + std::to_string(sync_k_) + " " + std::to_string(sync_off_) + "\n";
  in_.write_atomic(kSync, s);
}

bool LogStore::append(const std::string& line) {
  if (!in_.available()) {
    internal_ok_ = false;
    return false;
  }
  internal_ok_ = in_.append(archive_name(0), line, true);
  if (!internal_ok_) return false;
  if (in_.size(archive_name(0)) >= cfg::kLogRotateBytes) rotate();
  sync_to_sd();
  return true;
}

void LogStore::rotate() {
  const int keep = cfg::kLogKeepArchives;
  // The oldest archive is dropped. If the card never got it, say so.
  if (in_.size(archive_name(keep)) >= 0) {
    if (sync_card_ != "-" && sync_k_ >= keep) {
      notes_.push_back("card_gap lost_file=" + archive_name(keep));
      sync_k_ = keep;  // will point at the new oldest after the shift
      sync_off_ = 0;
    }
    in_.remove(archive_name(keep));
  }
  for (int k = keep - 1; k >= 0; --k)
    if (in_.size(archive_name(k)) >= 0) in_.rename(archive_name(k), archive_name(k + 1));
  if (sync_k_ < keep) ++sync_k_;
  if (sync_k_ > keep) sync_k_ = keep;
  in_.append(archive_name(0), header_line(), true);
  ++rotations_;
  save_sync();
}

bool LogStore::sd_present() { return sd_ && sd_->available(); }

bool LogStore::start_new_card() {
  // Card the kit has not used before (or another kit's card). Keep anything
  // that is on it, then copy the whole history from flash.
  if (sd_->size(kSdLog) >= 0) {
    for (int n = 1; n < 1000; ++n) {
      std::string old = "events_old_" + std::to_string(n) + ".csv";
      if (sd_->size(old) < 0) {
        if (!sd_->rename(kSdLog, old)) return false;
        break;
      }
    }
  }
  std::string card = kit_id_ + "-" + std::to_string(in_.size(archive_name(0)) & 0xFFFF);
  if (!sd_->write_atomic(kSdId, card + "\n")) return false;
  if (!sd_->append(kSdLog, header_line(), true)) return false;
  sync_card_ = card;
  sync_k_ = cfg::kLogKeepArchives;
  while (sync_k_ > 0 && in_.size(archive_name(sync_k_)) < 0) --sync_k_;
  sync_off_ = 0;
  save_sync();
  notes_.push_back("new_card id=" + card);
  return true;
}

void LogStore::sync_to_sd() {
  if (!sd_present()) {
    sd_ok_ = false;
    sd_checked_ = false;
    return;
  }
  if (!sd_checked_) {
    std::string id;
    bool same = sd_->read(kSdId, id) && !id.empty() && id.substr(0, id.find('\n')) == sync_card_;
    if (!same) {
      if (!start_new_card()) {
        sd_ok_ = false;
        sd_error_ = true;
        return;
      }
    } else if (!ensure_newline(*sd_, kSdLog)) {
      sd_ok_ = false;
      sd_error_ = true;
      return;
    }
    sd_checked_ = true;
  }
  // Copy from the sync point forward, one file at a time, oldest first.
  for (int guard = 0; guard < 16; ++guard) {
    const std::string name = archive_name(sync_k_);
    long size = in_.size(name);
    if (size < 0) {
      if (sync_k_ == 0) break;
      --sync_k_;
      sync_off_ = 0;
      continue;
    }
    if (sync_off_ > size) sync_off_ = size;  // file changed under us; never copy twice
    if (sync_off_ < size) {
      std::string chunk;
      long want = size - sync_off_;
      if (want > 16 * 1024) want = 16 * 1024;
      if (!in_.read(name, chunk, sync_off_, want)) break;
      // Only whole lines, and never the header of each flash file.
      size_t end = chunk.rfind('\n');
      if (end == std::string::npos) break;
      chunk.resize(end + 1);
      std::string out = chunk;
      if (sync_off_ == 0 && out.compare(0, header_line().size(), header_line()) == 0)
        out = out.substr(header_line().size());
      if (!out.empty() && !sd_->append(kSdLog, out, true)) {
        sd_ok_ = false;
        sd_error_ = true;
        sd_checked_ = false;
        return;
      }
      sync_off_ += static_cast<long>(chunk.size());
      save_sync();
      busy();
      continue;
    }
    if (sync_k_ == 0) break;
    --sync_k_;
    sync_off_ = 0;
    save_sync();
  }
  sd_ok_ = true;
  sd_error_ = false;
}

long LogStore::pending_bytes() {
  if (sync_card_ == "-") {
    long t = 0;
    for (int k = 0; k <= cfg::kLogKeepArchives; ++k) {
      long s = in_.size(archive_name(k));
      if (s > 0) t += s;
    }
    return t;
  }
  long t = 0;
  for (int k = sync_k_; k >= 0; --k) {
    long s = in_.size(archive_name(k));
    if (s < 0) continue;
    t += (k == sync_k_) ? (s - sync_off_) : s;
  }
  return t < 0 ? 0 : t;
}

void LogStore::for_each_line(const std::function<void(const std::string&)>& fn) {
  for (int k = cfg::kLogKeepArchives; k >= 0; --k) {
    const std::string name = archive_name(k);
    const long size = in_.size(name);
    std::string line;  // carries a line across two pieces
    for (long off = 0; off < size;) {
      std::string piece;
      if (!in_.read(name, piece, off, kReadPiece) || piece.empty()) break;
      off += static_cast<long>(piece.size());
      size_t start = 0;
      for (size_t nl; (nl = piece.find('\n', start)) != std::string::npos; start = nl + 1) {
        line.append(piece, start, nl - start);
        fn(line);
        line.clear();
      }
      line.append(piece, start, std::string::npos);
      busy();
    }
    // What is left in `line` has no newline: a power cut may have shortened
    // it, so it is dropped (R5.4).
  }
}

std::vector<std::string> LogStore::tail(int n) {
  std::vector<std::string> out;
  for (int k = 0; k <= cfg::kLogKeepArchives && static_cast<int>(out.size()) < n; ++k) {
    const size_t need = static_cast<size_t>(n) - out.size();
    const std::string name = archive_name(k);
    long pos = in_.size(name);
    std::string buf;
    // One newline more than needed, so the first line kept is a whole one.
    while (pos > 0 && static_cast<size_t>(std::count(buf.begin(), buf.end(), '\n')) <= need) {
      const long step = std::min(pos, 8 * 1024L);
      std::string piece;
      if (!in_.read(name, piece, pos - step, step)) break;
      pos -= step;
      buf.insert(0, piece);
    }
    std::vector<std::string> lines = eventlog::complete_lines(buf);
    const size_t skip = lines.size() > need ? lines.size() - need : 0;
    out.insert(out.begin(), lines.begin() + static_cast<long>(skip), lines.end());
  }
  return out;
}

bool LogStore::export_to_sd(const std::string& name, std::string& msg) {
  if (!sd_present()) {
    msg = "No SD card. Put a card in and try again.";
    return false;
  }
  sd_->remove(name);
  // Copy in pieces, so a big log never has to fit in memory.
  std::string out = header_line();
  bool ok = true;
  for_each_line([&](const std::string& l) {
    if (!ok || l == eventlog::kHeader) return;
    out += l;
    out += '\n';
    if (out.size() >= static_cast<size_t>(kReadPiece)) {
      ok = sd_->append(name, out, false);
      out.clear();
    }
  });
  if (ok) ok = sd_->append(name, out, true);  // the last piece, also when empty, flushes the file
  if (!ok) {
    msg = "Could not write to the SD card.";
    return false;
  }
  msg = "Saved " + name + " to the SD card.";
  return true;
}

bool LogStore::write_report(const std::string& name, const std::string& text, bool& on_card) {
  on_card = sd_present();
  FileSystem& fs = on_card ? *sd_ : in_;
  fs.remove(name);
  return fs.append(name, text, true);
}

std::vector<std::string> LogStore::take_notes() {
  std::vector<std::string> n;
  n.swap(notes_);
  return n;
}
