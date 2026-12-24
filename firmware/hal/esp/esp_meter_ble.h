// Bluetooth LE Glucose Profile collector (R4.4). Written for the standard
// profile on the NimBLE host, and checked on paper against the Accu-Chek
// Instant the group bought (21 Dec 2026), which advertises as
// "meter+<serial>" and has its PIN printed on the back.
//
// Flow, per the Bluetooth SIG Glucose Profile 1.0:
//   1. Pairing (once): scan for 0x1808 or "meter+", connect, the user types
//      the meter's 6-digit PIN on the hub (passkey entry, MITM, bonding). The
//      bond is kept in NVS by NimBLE, so this is a one-time step (R4.4.3).
//   2. After each test the meter advertises. The hub, scanning quietly,
//      knows the meter by its bonded address (its name may only be in the
//      scan response, which a quiet scan never sees), connects, encrypts with the stored keys, finds the Glucose Service,
//      turns on notifications for 0x2A18 / 0x2A34 and indications for the
//      RACP 0x2A52, then:
//        a. asks for the LAST record only, to spot a meter whose memory was
//           reset (its newest record number is lower than ours). A meter
//           that refuses this question goes straight to step b;
//        b. asks for every record with sequence number >= our last + 1.
//           A meter that refuses that filter is asked for all records,
//           and the old ones are dropped here.
//      Each record is passed to the hub, which keeps it once (R4.4.4).
//   3. Disconnects. The meter turns its radio off by itself.
//
// All NimBLE callbacks run on the NimBLE host task. They only queue work; the
// hub sees every event from poll() on the main task. poll() stops after a few
// milliseconds and carries on in the next round, so a first sync with hundreds
// of records neither freezes the screen nor trips the watchdog.
#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "hal.h"

class BleMeter : public hal::MeterLink {
 public:
  bool begin(const Events& ev) override;
  void set_last_seq(uint32_t seq) override { last_seq_ = seq; }
  void pair_scan() override;
  void pair_connect(const std::string& addr) override;
  void pair_cancel() override;
  void passkey(uint32_t pin) override;
  void forget() override;
  void selftest_scan(int seconds) override;
  void poll() override;

  // Called from the NimBLE C callbacks (public only for them).
  void on_sync();
  void on_reset(int reason);
  int on_gap_event(void* ev);
  void post(std::function<void()> f);

 private:
  enum class Mode { Off, Idle, BackgroundScan, PairScan, SelfTestScan, Connecting, Securing, Discovering, Syncing };
  enum class Phase { None, ProbeLast, Fetch, FetchAll };

  void start_background_scan();
  void start_scan(int ms, bool active);
  void stop_scan();
  void connect_to(const uint8_t addr_type, const uint8_t addr[6]);
  void after_encrypted();
  void discover_chars(uint16_t start, uint16_t end);
  void discover_dscs();
  void enable_next_cccd();
  void racp_write(const std::vector<uint8_t>& req);
  void on_measurement(const uint8_t* p, size_t n);
  void on_racp(const uint8_t* p, size_t n);
  void finish(bool ok, const std::string& detail);
  void set_state(MeterState s, const std::string& d = "");
  bool bonded() const;
  void refresh_known();
  bool is_known(const uint8_t addr[6]);
  bool busy() const {
    return mode_ == Mode::Connecting || mode_ == Mode::Securing || mode_ == Mode::Discovering || mode_ == Mode::Syncing;
  }

  Events ev_;
  std::mutex mu_;  // guards q_ and known_
  std::deque<std::function<void()>> q_;
  std::vector<std::array<uint8_t, 6>> known_;  // addresses of bonded meters
  std::atomic<bool> active_scan_{false};       // read by the host task

  Mode mode_ = Mode::Off;
  Phase phase_ = Phase::None;
  bool synced_ = false;
  uint8_t own_addr_type_ = 0;
  uint16_t conn_ = 0xFFFF;
  bool pairing_ = false;
  uint32_t last_seq_ = 0;
  // Discovery results.
  uint16_t svc_start_ = 0, svc_end_ = 0;
  uint16_t h_meas_ = 0, h_ctx_ = 0, h_feat_ = 0, h_racp_ = 0;
  uint16_t cccd_meas_ = 0, cccd_ctx_ = 0, cccd_racp_ = 0;
  int cccd_step_ = 0;
  // Sync bookkeeping.
  bool newest_seen_ = false;
  uint32_t newest_ = 0;
  int got_ = 0;
  int64_t op_deadline_us_ = 0;
  int64_t scan_until_us_ = 0;
  int64_t next_scan_try_us_ = 0;
  int64_t next_connect_us_ = 0;  // a meter that stays on is not called again at once
  // Addresses seen in a pairing scan, by text.
  struct Addr {
    uint8_t type;
    uint8_t val[6];
    std::string name;
  };
  std::map<std::string, Addr> seen_;
};
