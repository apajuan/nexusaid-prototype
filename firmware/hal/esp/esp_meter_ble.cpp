#include "esp_meter_ble.h"

#include <cstdio>
#include <cstring>
#include <vector>

#include "esp_log.h"
#include "esp_timer.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"

#include "config_defaults.h"
#include "glucose.h"

extern "C" void ble_store_config_init(void);

namespace {
const char* TAG = "meter";
BleMeter* g_self = nullptr;

constexpr uint16_t kSvcGlucose = 0x1808;
constexpr uint16_t kChrMeas = 0x2A18, kChrCtx = 0x2A34, kChrFeat = 0x2A51, kChrRacp = 0x2A52;
constexpr uint16_t kDscCccd = 0x2902;
constexpr int kPairScanMs = 30000;
constexpr int kOpTimeoutMs = 45000;   // longest silence from the meter during a sync
constexpr int kConnTimeoutMs = 8000;
constexpr int kPollBudgetMs = 15;     // work done per poll() before the screen gets its turn
constexpr int kScanRetryMs = 2000;
constexpr int kReconnectOkMs = 10000;   // the meter keeps advertising for a while after a sync
constexpr int kReconnectFailMs = 3000;

int64_t now_us() { return esp_timer_get_time(); }

std::string addr_text(const uint8_t v[6]) {
  char b[18];
  snprintf(b, sizeof b, "%02X:%02X:%02X:%02X:%02X:%02X", v[5], v[4], v[3], v[2], v[1], v[0]);
  return b;
}

int gap_cb(ble_gap_event* e, void*) { return g_self ? g_self->on_gap_event(e) : 0; }

void host_task(void*) {
  nimble_port_run();  // returns only after nimble_port_stop()
  nimble_port_freertos_deinit();
}

}  // namespace

// ------------------------------------------------------------------ setup

bool BleMeter::begin(const Events& ev) {
  ev_ = ev;
  g_self = this;
  if (nimble_port_init() != ESP_OK) {
    ESP_LOGE(TAG, "nimble_port_init failed");
    return false;
  }
  ble_hs_cfg.sync_cb = [] { g_self->post([] { g_self->on_sync(); }); };
  ble_hs_cfg.reset_cb = [](int r) { g_self->post([r] { g_self->on_reset(r); }); };
  ble_hs_cfg.store_status_cb = ble_store_util_status_rr;
  // The meter shows a PIN; the hub has a number pad: keyboard only, MITM,
  // bonding, LE Secure Connections if the meter offers it.
  ble_hs_cfg.sm_io_cap = BLE_SM_IO_CAP_KEYBOARD_ONLY;
  ble_hs_cfg.sm_bonding = 1;
  ble_hs_cfg.sm_mitm = 1;
  ble_hs_cfg.sm_sc = 1;
  ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
  ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
  ble_store_config_init();  // bonds live in NVS (CONFIG_BT_NIMBLE_NVS_PERSIST)
  nimble_port_freertos_init(host_task);
  mode_ = Mode::Idle;
  return true;
}

bool BleMeter::bonded() const {
  int n = 0;
  ble_addr_t peers[4];
  return ble_store_util_bonded_peers(peers, &n, 4) == 0 && n > 0;
}

// The host task checks adverts against this copy, so it never reads NVS.
void BleMeter::refresh_known() {
  int n = 0;
  ble_addr_t peers[4];
  if (ble_store_util_bonded_peers(peers, &n, 4) != 0) n = 0;
  std::lock_guard<std::mutex> l(mu_);
  known_.clear();
  for (int i = 0; i < n; ++i) {
    std::array<uint8_t, 6> a;
    memcpy(a.data(), peers[i].val, 6);
    known_.push_back(a);
  }
}

bool BleMeter::is_known(const uint8_t addr[6]) {
  std::lock_guard<std::mutex> l(mu_);
  for (const auto& k : known_)
    if (memcmp(k.data(), addr, 6) == 0) return true;
  return false;
}

void BleMeter::post(std::function<void()> f) {
  std::lock_guard<std::mutex> l(mu_);
  q_.push_back(std::move(f));
}

void BleMeter::set_state(MeterState s, const std::string& d) {
  if (ev_.state) ev_.state(s, d);
}

void BleMeter::on_sync() {
  synced_ = true;
  ble_hs_util_ensure_addr(0);
  ble_hs_id_infer_auto(0, &own_addr_type_);
  refresh_known();
  bool b = bonded();
  if (ev_.bonded) ev_.bonded(b);
  if (b) {
    set_state(MeterState::Waiting);
    start_background_scan();
  } else {
    set_state(MeterState::NotPaired);
  }
}

void BleMeter::on_reset(int reason) {
  ESP_LOGW(TAG, "host reset, reason %d", reason);
  synced_ = false;
  conn_ = 0xFFFF;
  mode_ = Mode::Idle;
  phase_ = Phase::None;
  pairing_ = false;
  set_state(MeterState::Error, "Bluetooth restarted");
}

// ------------------------------------------------------------------ scanning

void BleMeter::start_scan(int ms, bool active) {
  if (!synced_) return;
  ble_gap_disc_cancel();
  ble_gap_disc_params p = {};
  p.passive = active ? 0 : 1;
  p.filter_duplicates = 0;  // see every advert: the name and 0x1808 may come in different ones
  // Background scan uses a 25 % duty cycle to save power; the meter
  // advertises for tens of seconds after a test, so it is still caught.
  p.itvl = active ? 0x0060 : 0x0640;  // 60 ms / 1 s  (units of 0.625 ms)
  p.window = active ? 0x0050 : 0x0190; // 50 ms / 250 ms
  active_scan_ = active;
  int rc = ble_gap_disc(own_addr_type_, ms > 0 ? ms : BLE_HS_FOREVER, &p, gap_cb, nullptr);
  if (rc != 0) ESP_LOGW(TAG, "scan start rc=%d", rc);
}

void BleMeter::stop_scan() { ble_gap_disc_cancel(); }

void BleMeter::start_background_scan() {
  if (!synced_ || !bonded()) return;
  mode_ = Mode::BackgroundScan;
  next_scan_try_us_ = now_us() + static_cast<int64_t>(kScanRetryMs) * 1000;
  start_scan(0, false);
}

void BleMeter::pair_scan() {
  if (!synced_) {
    set_state(MeterState::Error, "Bluetooth not ready");
    return;
  }
  if (busy()) {
    set_state(MeterState::Error, "Busy with the meter, try again in a few seconds");
    return;
  }
  seen_.clear();
  pairing_ = true;
  mode_ = Mode::PairScan;
  scan_until_us_ = now_us() + static_cast<int64_t>(kPairScanMs) * 1000;
  set_state(MeterState::Scanning);
  start_scan(kPairScanMs, true);
}

void BleMeter::selftest_scan(int seconds) {
  if (!synced_ || busy()) return;
  seen_.clear();
  mode_ = Mode::SelfTestScan;
  scan_until_us_ = now_us() + static_cast<int64_t>(seconds) * 1000000;
  start_scan(seconds * 1000, true);
}

void BleMeter::pair_cancel() {
  pairing_ = false;
  phase_ = Phase::None;
  stop_scan();
  if (mode_ == Mode::Connecting) ble_gap_conn_cancel();
  if (conn_ != 0xFFFF) ble_gap_terminate(conn_, BLE_ERR_REM_USER_CONN_TERM);
  mode_ = Mode::Idle;
  set_state(bonded() ? MeterState::Waiting : MeterState::NotPaired);
  start_background_scan();
}

void BleMeter::pair_connect(const std::string& addr) {
  auto it = seen_.find(addr);
  if (it == seen_.end()) {
    set_state(MeterState::Error, "That meter is no longer in range");
    return;
  }
  stop_scan();
  pairing_ = true;
  set_state(MeterState::Connecting);
  connect_to(it->second.type, it->second.val);
}

void BleMeter::connect_to(const uint8_t type, const uint8_t val[6]) {
  ble_addr_t a;
  a.type = type;
  memcpy(a.val, val, 6);
  mode_ = Mode::Connecting;
  // NimBLE reports its own time-out first; this one only catches a lost event.
  op_deadline_us_ = now_us() + static_cast<int64_t>(kConnTimeoutMs + 2000) * 1000;
  int rc = ble_gap_connect(own_addr_type_, &a, kConnTimeoutMs, nullptr, gap_cb, nullptr);
  if (rc != 0) {
    ESP_LOGW(TAG, "connect rc=%d", rc);
    finish(false, "could not connect");
  }
}

void BleMeter::passkey(uint32_t pin) {
  if (conn_ == 0xFFFF) return;
  ble_sm_io io = {};
  io.action = BLE_SM_IOACT_INPUT;
  io.passkey = pin;
  int rc = ble_sm_inject_io(conn_, &io);
  set_state(MeterState::Connecting);
  if (rc != 0) ESP_LOGW(TAG, "passkey inject rc=%d", rc);
}

void BleMeter::forget() {
  stop_scan();
  if (mode_ == Mode::Connecting) ble_gap_conn_cancel();
  if (conn_ != 0xFFFF) ble_gap_terminate(conn_, BLE_ERR_REM_USER_CONN_TERM);
  ble_store_clear();
  refresh_known();
  mode_ = Mode::Idle;
  phase_ = Phase::None;
  pairing_ = false;
  if (ev_.bonded) ev_.bonded(false);
  set_state(MeterState::NotPaired);
}

// ------------------------------------------------------------------ GAP

int BleMeter::on_gap_event(void* evp) {
  ble_gap_event* e = static_cast<ble_gap_event*>(evp);
  switch (e->type) {
    case BLE_GAP_EVENT_DISC: {
      const bool active = active_scan_;
      const bool known = is_known(e->disc.addr.val);
      if (!active && !known) return 0;  // quiet scan: only our own meter matters
      ble_hs_adv_fields f = {};
      const bool parsed = ble_hs_adv_parse_fields(&f, e->disc.data, e->disc.length_data) == 0;
      if (active && !parsed) return 0;
      bool glucose = false;
      std::string name;
      if (parsed) {
        for (int i = 0; i < f.num_uuids16; ++i)
          if (ble_uuid_u16(&f.uuids16[i].u) == kSvcGlucose) glucose = true;
        if (f.name && f.name_len) name.assign(reinterpret_cast<const char*>(f.name), f.name_len);
      }
      // Roche Accu-Chek meters (the Instant, Guide) advertise as "meter+<serial>"
      // and may leave 0x1808 out of the advert, so they are let in by name.
      // Sources: Tidepool uploader bluetoothLEDriver.js, xDrip+/Juggluco notes.
      const bool meter = known || glucose || name.rfind("meter+", 0) == 0 || name.rfind("Contour", 0) == 0;
      // A scan response may only add the name to a meter seen a moment ago.
      const bool extra = e->disc.event_type == BLE_HCI_ADV_RPT_EVTYPE_SCAN_RSP && !name.empty();
      if (!meter && !extra) return 0;
      Addr a;
      a.type = e->disc.addr.type;
      memcpy(a.val, e->disc.addr.val, 6);
      a.name = name;
      int rssi = e->disc.rssi;
      post([this, a, meter, known, rssi] {
        if (mode_ == Mode::PairScan || mode_ == Mode::SelfTestScan) {
          std::string t = addr_text(a.val);
          auto it = seen_.find(t);
          if (it == seen_.end()) {
            if (!meter) return;
            it = seen_.emplace(t, a).first;
          } else if (!a.name.empty()) {
            it->second.name = a.name;  // an advert without a name must not wipe it
          }
          const std::string& name = it->second.name;
          std::string shown = name.empty() ? std::string("Glucose meter") : name;
          if (name.rfind("meter+", 0) == 0) shown = "Accu-Chek, serial " + name.substr(6);
          if (ev_.found) ev_.found({shown, t, rssi});
        } else if (mode_ == Mode::BackgroundScan && known && now_us() >= next_connect_us_) {
          // Only a bonded meter is connected to. NimBLE checks this again:
          // encryption fails for a stranger, so a look-alike cannot inject readings.
          stop_scan();
          set_state(MeterState::Connecting);
          connect_to(a.type, a.val);
        }
      });
      return 0;
    }
    case BLE_GAP_EVENT_DISC_COMPLETE:
      post([this] {
        if (mode_ == Mode::PairScan) {
          mode_ = Mode::Idle;
          pairing_ = false;
          set_state(bonded() ? MeterState::Waiting : MeterState::NotPaired);
          start_background_scan();
        } else if (mode_ == Mode::SelfTestScan) {
          mode_ = Mode::Idle;
          start_background_scan();
        } else if (mode_ == Mode::BackgroundScan) {
          start_background_scan();  // keep listening
        }
      });
      return 0;
    case BLE_GAP_EVENT_CONNECT: {
      int st = e->connect.status;
      uint16_t h = e->connect.conn_handle;
      post([this, st, h] {
        if (mode_ != Mode::Connecting) {  // cancelled in the meantime
          if (st == 0) ble_gap_terminate(h, BLE_ERR_REM_USER_CONN_TERM);
          return;
        }
        if (st != 0) {
          finish(false, "connection failed");
          return;
        }
        conn_ = h;
        mode_ = Mode::Securing;
        op_deadline_us_ = now_us() + static_cast<int64_t>(kOpTimeoutMs) * 1000;
        // Encrypt first. With a stored bond this is quick; a new meter starts
        // pairing and asks for the PIN (BLE_GAP_EVENT_PASSKEY_ACTION).
        int rc = ble_gap_security_initiate(h);
        if (rc != 0) finish(false, "security start failed");
      });
      return 0;
    }
    case BLE_GAP_EVENT_PASSKEY_ACTION:
      if (e->passkey.params.action == BLE_SM_IOACT_INPUT) {
        post([this] {
          op_deadline_us_ = now_us() + 120LL * 1000000;  // time to read and type the PIN
          set_state(MeterState::NeedPasskey);
        });
      }
      return 0;
    case BLE_GAP_EVENT_ENC_CHANGE: {
      int st = e->enc_change.status;
      post([this, st] {
        if (st != 0) {
          finish(false, pairing_ ? "wrong PIN or pairing refused, try again" : "meter did not accept the stored pairing");
          return;
        }
        if (pairing_) {
          pairing_ = false;
          refresh_known();
          if (ev_.bonded) ev_.bonded(true);
        }
        after_encrypted();
      });
      return 0;
    }
    case BLE_GAP_EVENT_REPEAT_PAIRING: {
      // The meter forgot us (it was reset) and wants to pair again. Drop the
      // old keys and let the new pairing go ahead.
      ble_gap_conn_desc d;
      if (ble_gap_conn_find(e->repeat_pairing.conn_handle, &d) == 0) ble_store_util_delete_peer(&d.peer_id_addr);
      return BLE_GAP_REPEAT_PAIRING_RETRY;
    }
    case BLE_GAP_EVENT_NOTIFY_RX: {
      uint16_t h = e->notify_rx.attr_handle;
      // Kept small and in one piece: a first sync can queue hundreds of these.
      // The longest record is 17 bytes, the longest RACP answer fewer.
      struct Packet {
        uint8_t n;
        uint8_t d[23];
      } k = {};
      const int len = OS_MBUF_PKTLEN(e->notify_rx.om);
      if (len > static_cast<int>(sizeof k.d)) return 0;
      k.n = static_cast<uint8_t>(len);
      os_mbuf_copydata(e->notify_rx.om, 0, len, k.d);
      post([this, h, k] {
        op_deadline_us_ = now_us() + static_cast<int64_t>(kOpTimeoutMs) * 1000;  // the meter is alive
        if (h == h_meas_) on_measurement(k.d, k.n);
        else if (h == h_racp_) on_racp(k.d, k.n);
        // 0x2A34 context records are not used: carbs and meal tags are not
        // part of this project.
      });
      return 0;
    }
    case BLE_GAP_EVENT_DISCONNECT: {
      int reason = e->disconnect.reason;
      uint16_t gone = e->disconnect.conn.conn_handle;
      post([this, reason, gone] {
        if (gone != conn_) return;
        bool was_syncing = mode_ == Mode::Syncing || mode_ == Mode::Discovering || mode_ == Mode::Securing;
        conn_ = 0xFFFF;
        if (was_syncing) {
          char b[48];
          snprintf(b, sizeof b, "meter disconnected (0x%X)", reason);
          finish(false, b);
        } else if (mode_ == Mode::Idle || mode_ == Mode::BackgroundScan) {
          start_background_scan();  // a pairing scan that is running is left alone
        }
      });
      return 0;
    }
    default:
      return 0;
  }
}

// ------------------------------------------------------------------ GATT

void BleMeter::after_encrypted() {
  mode_ = Mode::Discovering;
  set_state(MeterState::Syncing);
  svc_start_ = svc_end_ = 0;
  h_meas_ = h_ctx_ = h_feat_ = h_racp_ = 0;
  cccd_meas_ = cccd_ctx_ = cccd_racp_ = 0;
  static const ble_uuid16_t uuid = BLE_UUID16_INIT(kSvcGlucose);
  ble_gattc_disc_svc_by_uuid(
      conn_, &uuid.u,
      [](uint16_t, const ble_gatt_error* err, const ble_gatt_svc* s, void*) -> int {
        if (err->status == 0 && s) {
          uint16_t a = s->start_handle, b = s->end_handle;
          g_self->post([a, b] {
            g_self->svc_start_ = a;
            g_self->svc_end_ = b;
          });
        } else {
          bool done = err->status == BLE_HS_EDONE;
          g_self->post([done] {
            if (!done || !g_self->svc_start_) {
              g_self->finish(false, "meter has no glucose service");
              return;
            }
            g_self->discover_chars(g_self->svc_start_, g_self->svc_end_);
          });
        }
        return 0;
      },
      nullptr);
}

void BleMeter::discover_chars(uint16_t start, uint16_t end) {
  ble_gattc_disc_all_chrs(
      conn_, start, end,
      [](uint16_t, const ble_gatt_error* err, const ble_gatt_chr* c, void*) -> int {
        if (err->status == 0 && c) {
          uint16_t u = ble_uuid_u16(&c->uuid.u), vh = c->val_handle;
          g_self->post([u, vh] {
            if (u == kChrMeas) g_self->h_meas_ = vh;
            if (u == kChrCtx) g_self->h_ctx_ = vh;
            if (u == kChrFeat) g_self->h_feat_ = vh;
            if (u == kChrRacp) g_self->h_racp_ = vh;
          });
        } else {
          g_self->post([] {
            if (!g_self->h_meas_ || !g_self->h_racp_) {
              g_self->finish(false, "glucose service incomplete");
              return;
            }
            g_self->discover_dscs();
          });
        }
        return 0;
      },
      nullptr);
}

void BleMeter::discover_dscs() {
  // One Find Information sweep over the service; each 0x2902 belongs to the
  // characteristic value just before it.
  ble_gattc_disc_all_dscs(
      conn_, svc_start_, svc_end_,
      [](uint16_t, const ble_gatt_error* err, uint16_t, const ble_gatt_dsc* d, void*) -> int {
        if (err->status == 0 && d) {
          uint16_t u = ble_uuid_u16(&d->uuid.u), h = d->handle;
          if (u == kDscCccd)
            g_self->post([h] {
              BleMeter& m = *g_self;
              uint16_t best = 0;
              for (uint16_t v : {m.h_meas_, m.h_ctx_, m.h_racp_})
                if (v && v < h && v > best) best = v;
              if (!best) return;
              if (best == m.h_meas_) m.cccd_meas_ = h;
              else if (best == m.h_ctx_) m.cccd_ctx_ = h;
              else if (best == m.h_racp_) m.cccd_racp_ = h;
            });
        } else {
          g_self->post([] {
            BleMeter& m = *g_self;
            // Some stacks hide descriptors behind encryption; the usual layout
            // puts the CCCD right after the value.
            if (!m.cccd_meas_) m.cccd_meas_ = m.h_meas_ + 1;
            if (!m.cccd_racp_) m.cccd_racp_ = m.h_racp_ + 1;
            m.cccd_step_ = 0;
            m.enable_next_cccd();
          });
        }
        return 0;
      },
      nullptr);
}

void BleMeter::enable_next_cccd() {
  // Order matters: measurement notify, context notify, RACP indicate. The
  // Glucose Profile requires all of them before the RACP is written.
  uint16_t h = 0;
  uint8_t val[2] = {0x01, 0x00};
  while (!h && cccd_step_ < 3) {
    switch (cccd_step_++) {
      case 0: h = cccd_meas_; break;
      case 1: h = cccd_ctx_; break;
      case 2: h = cccd_racp_; val[0] = 0x02; break;
    }
  }
  if (!h) {
    // All on. Step a: newest record only, to catch a meter memory reset.
    mode_ = Mode::Syncing;
    phase_ = Phase::ProbeLast;
    newest_seen_ = false;
    got_ = 0;
    racp_write({racp::kReportStored, racp::kOpLast});
    return;
  }
  ble_gattc_write_flat(
      conn_, h, val, 2,
      [](uint16_t, const ble_gatt_error* err, ble_gatt_attr*, void*) -> int {
        int st = err->status;
        g_self->post([st] {
          if (st != 0) {
            g_self->finish(false, "meter refused notifications");
            return;
          }
          g_self->enable_next_cccd();
        });
        return 0;
      },
      nullptr);
}

void BleMeter::racp_write(const std::vector<uint8_t>& req) {
  int rc = ble_gattc_write_flat(
      conn_, h_racp_, req.data(), static_cast<uint16_t>(req.size()),
      [](uint16_t, const ble_gatt_error* err, ble_gatt_attr*, void*) -> int {
        int st = err->status;
        if (st != 0) g_self->post([] { g_self->finish(false, "meter refused the record request"); });
        return 0;
      },
      nullptr);
  if (rc != 0) finish(false, "record request not sent");
}

void BleMeter::on_measurement(const uint8_t* p, size_t n) {
  GlucoseMeasurement m;
  std::string err;
  if (!parse_glucose_measurement(p, n, m, &err)) {
    ESP_LOGW(TAG, "bad measurement packet: %s", err.c_str());
    return;
  }
  if (phase_ == Phase::ProbeLast) {
    newest_seen_ = true;
    newest_ = m.seq;
    return;  // the probe only looks; the record comes again in step b if new
  }
  if (phase_ == Phase::FetchAll && m.seq <= last_seq_) return;  // already kept
  ++got_;
  if (ev_.measurement) ev_.measurement(m);
}

void BleMeter::on_racp(const uint8_t* p, size_t n) {
  racp::Response r;
  if (!racp::parse_response(p, n, r) || r.opcode != racp::kResponse) return;
  const bool fine = r.code == racp::kSuccess || r.code == racp::kNoRecords;
  if (phase_ == Phase::ProbeLast) {
    if (!fine) {
      // This meter cannot report "last record only". Skip the check for a
      // cleared memory and ask for the new records directly.
      ESP_LOGI(TAG, "meter refused the last-record request (code %d)", r.code);
      phase_ = Phase::Fetch;
      racp_write(racp::request_from(last_seq_ ? last_seq_ + 1 : 0));
      return;
    }
    if (!newest_seen_ && last_seq_ > 0) {
      // Empty memory but we had records: the meter was reset or replaced.
      if (ev_.meter_reset) ev_.meter_reset(0);
      last_seq_ = 0;
    } else if (newest_seen_ && newest_ < last_seq_) {
      if (ev_.meter_reset) ev_.meter_reset(newest_);
      last_seq_ = 0;  // ask for all of it; the hub drops what it already has
    }
    if (!newest_seen_ || newest_ <= last_seq_) {
      finish(true, "");  // nothing new
      return;
    }
    phase_ = Phase::Fetch;
    racp_write(racp::request_from(last_seq_ + 1));
    return;
  }
  if (phase_ == Phase::Fetch && !fine && got_ == 0 &&
      (r.code == racp::kOpNotSupported || r.code == racp::kInvalidOperator ||
       r.code == racp::kOperatorNotSupported || r.code == racp::kOperandNotSupported ||
       r.code == racp::kInvalidOperand)) {
    // Some meters only answer "all records". Ask for those and skip the old ones.
    ESP_LOGI(TAG, "meter refused the >= filter (code %d), asking for all records", r.code);
    phase_ = Phase::FetchAll;
    racp_write(racp::request_from(0));
    return;
  }
  if (phase_ == Phase::Fetch || phase_ == Phase::FetchAll)
    finish(fine, fine ? "" : "meter stopped sending records");
}

void BleMeter::finish(bool ok, const std::string& detail) {
  const bool was_sync = phase_ != Phase::None || mode_ == Mode::Syncing || mode_ == Mode::Discovering;
  phase_ = Phase::None;
  if (mode_ == Mode::Connecting) ble_gap_conn_cancel();  // no effect if it already ended
  if (conn_ != 0xFFFF) ble_gap_terminate(conn_, BLE_ERR_REM_USER_CONN_TERM);
  next_connect_us_ = now_us() + static_cast<int64_t>(ok ? kReconnectOkMs : kReconnectFailMs) * 1000;
  if (was_sync && ev_.sync_done) ev_.sync_done(got_, ok, detail);
  got_ = 0;
  mode_ = Mode::Idle;
  if (!ok) set_state(MeterState::Error, detail);
  else set_state(bonded() ? MeterState::Waiting : MeterState::NotPaired);
  pairing_ = false;
  start_background_scan();
}

// ------------------------------------------------------------------ main task

void BleMeter::poll() {
  const int64_t stop = now_us() + static_cast<int64_t>(kPollBudgetMs) * 1000;
  bool empty = false;
  do {
    std::function<void()> f;
    {
      std::lock_guard<std::mutex> l(mu_);
      if (q_.empty()) {
        empty = true;
        break;
      }
      f = std::move(q_.front());
      q_.pop_front();
    }
    f();
  } while (now_us() < stop);
  const int64_t t = now_us();
  // While work is still waiting here the meter is not the slow one.
  if (empty && busy() && op_deadline_us_ && t > op_deadline_us_) {
    op_deadline_us_ = 0;
    finish(false, "meter stopped answering");
  }
  if ((mode_ == Mode::PairScan || mode_ == Mode::SelfTestScan) && t > scan_until_us_ + 2000000) {
    // DISC_COMPLETE should have come; recover if it did not.
    mode_ = Mode::Idle;
    pairing_ = false;
    set_state(bonded() ? MeterState::Waiting : MeterState::NotPaired);
    start_background_scan();
  }
  // A quiet scan that did not start (radio busy) or stopped is started again.
  if (mode_ == Mode::BackgroundScan && synced_ && t > next_scan_try_us_ && !ble_gap_disc_active())
    start_background_scan();
}
