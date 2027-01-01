// Fake glucose meter for bench tests (D4, R8).
//
// A spare ESP32 acts like a Bluetooth glucose meter: it offers the standard
// Glucose Service (0x1808) with Measurement, Context, Feature and the Record
// Access Control Point, needs passkey pairing (fixed PIN, printed on the
// serial port) and keeps its records with rising sequence numbers in NVS.
//
// Serial commands (115200 baud):
//   add <mg/dL>        new blood reading, then advertise for 60 s
//   addctrl <mg/dL>    new control-solution reading
//   addold <mg/dL> <minutes>   reading dated that many minutes ago
//   list               show stored records
//   clear              delete all records (numbering continues, like a real meter)
//   reset              delete records AND restart numbering at 1 (a meter reset)
//   adv on|off         advertise always / only after a test
//   time YYYY-MM-DD HH:MM:SS   set the meter clock (lost at power off)
//   forget             delete pairing keys
//   pin                print the PIN
//
// The real Accu-Chek Instant may behave a little differently (timing, what it
// does with control readings, how pairing starts). Test with it on bench day.
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "driver/uart.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

#include "glucose.h"
#include "timeutil.h"

extern "C" void ble_store_config_init(void);
int gap_event(ble_gap_event* e, void* arg);

namespace {
const char* TAG = "fakemeter";
constexpr uint32_t kPin = 123456;
constexpr int kAdvAfterTestSec = 60;

struct Rec {
  uint16_t seq;
  int64_t t;  // meter local time, seconds since 1970 (civil, no zone)
  int16_t mgdl;
  uint8_t control;
  uint8_t pad;
};

std::vector<Rec> g_recs;
uint16_t g_next_seq = 1;
int64_t g_clock_base = 0;     // meter time at g_clock_base_us
int64_t g_clock_base_us = 0;
bool g_adv_always = false;
int64_t g_adv_until_us = 0;
bool g_advertising = false;
uint8_t g_own_addr_type = 0;
uint16_t g_conn = BLE_HS_CONN_HANDLE_NONE;
bool g_meas_notify = false, g_racp_indicate = false;
uint16_t h_meas = 0, h_ctx = 0, h_feat = 0, h_racp = 0;
QueueHandle_t g_racp_q;
struct RacpReq {
  uint8_t len;
  uint8_t b[20];
};

int64_t meter_now() { return g_clock_base + (esp_timer_get_time() - g_clock_base_us) / 1000000; }

// ---------------------------------------------------------------- storage
void save() {
  nvs_handle_t h;
  if (nvs_open("fakemeter", NVS_READWRITE, &h) != ESP_OK) return;
  nvs_set_blob(h, "recs", g_recs.data(), g_recs.size() * sizeof(Rec));
  nvs_set_u16(h, "next", g_next_seq);
  nvs_commit(h);
  nvs_close(h);
}

void load() {
  nvs_handle_t h;
  if (nvs_open("fakemeter", NVS_READWRITE, &h) != ESP_OK) return;
  size_t n = 0;
  if (nvs_get_blob(h, "recs", nullptr, &n) == ESP_OK && n % sizeof(Rec) == 0) {
    g_recs.resize(n / sizeof(Rec));
    nvs_get_blob(h, "recs", g_recs.data(), &n);
  }
  nvs_get_u16(h, "next", &g_next_seq);
  if (g_next_seq == 0) g_next_seq = 1;
  nvs_close(h);
}

// ---------------------------------------------------------------- advertising
void adv_start() {
  if (g_conn != BLE_HS_CONN_HANDLE_NONE || g_advertising) return;
  ble_hs_adv_fields f = {};
  f.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
  static ble_uuid16_t svc = BLE_UUID16_INIT(0x1808);
  f.uuids16 = &svc;
  f.num_uuids16 = 1;
  f.uuids16_is_complete = 1;
  const char* name = ble_svc_gap_device_name();
  f.name = reinterpret_cast<const uint8_t*>(name);
  f.name_len = static_cast<uint8_t>(strlen(name));
  f.name_is_complete = 1;
  ble_gap_adv_set_fields(&f);
  ble_gap_adv_params p = {};
  p.conn_mode = BLE_GAP_CONN_MODE_UND;
  p.disc_mode = BLE_GAP_DISC_MODE_GEN;
  if (ble_gap_adv_start(g_own_addr_type, nullptr, BLE_HS_FOREVER, &p, gap_event, nullptr) == 0) {
    g_advertising = true;
    printf("[meter] advertising\n");
  }
}

void adv_stop() {
  if (!g_advertising) return;
  ble_gap_adv_stop();
  g_advertising = false;
  printf("[meter] advertising stopped\n");
}

// ---------------------------------------------------------------- GATT
void send_record(const Rec& r) {
  Civil c = timeutil::to_civil(r.t);
  std::vector<uint8_t> p = build_glucose_measurement(r.seq, c, r.mgdl, r.control != 0);
  os_mbuf* om = ble_hs_mbuf_from_flat(p.data(), static_cast<uint16_t>(p.size()));
  ble_gatts_notify_custom(g_conn, h_meas, om);
  vTaskDelay(pdMS_TO_TICKS(30));  // pace notifications so the host buffers keep up
}

void racp_reply(uint8_t req_op, uint8_t code) {
  uint8_t b[4] = {racp::kResponse, 0x00, req_op, code};
  os_mbuf* om = ble_hs_mbuf_from_flat(b, 4);
  ble_gatts_indicate_custom(g_conn, h_racp, om);
}

void racp_task(void*) {
  RacpReq q;
  for (;;) {
    if (xQueueReceive(g_racp_q, &q, portMAX_DELAY) != pdTRUE) continue;
    if (g_conn == BLE_HS_CONN_HANDLE_NONE || q.len < 2) continue;
    uint8_t op = q.b[0], oper = q.b[1];
    printf("[meter] RACP op=0x%02X operator=0x%02X\n", op, oper);
    if (op == racp::kReportStored || op == racp::kReportNumber) {
      std::vector<Rec> sel;
      if (oper == racp::kOpAll) {
        sel = g_recs;
      } else if (oper == racp::kOpGreaterEq && q.len >= 5 && q.b[2] == racp::kFilterSeq) {
        uint16_t from = static_cast<uint16_t>(q.b[3] | (q.b[4] << 8));
        for (auto& r : g_recs)
          if (r.seq >= from) sel.push_back(r);
      } else if (oper == racp::kOpLessEq && q.len >= 5 && q.b[2] == racp::kFilterSeq) {
        uint16_t to = static_cast<uint16_t>(q.b[3] | (q.b[4] << 8));
        for (auto& r : g_recs)
          if (r.seq <= to) sel.push_back(r);
      } else if (oper == racp::kOpLast) {
        if (!g_recs.empty()) sel.push_back(g_recs.back());
      } else if (oper == racp::kOpFirst) {
        if (!g_recs.empty()) sel.push_back(g_recs.front());
      } else {
        racp_reply(op, racp::kOperatorNotSupported);
        continue;
      }
      if (op == racp::kReportNumber) {
        uint8_t b[4] = {racp::kNumberResponse, 0x00, static_cast<uint8_t>(sel.size() & 0xFF),
                        static_cast<uint8_t>(sel.size() >> 8)};
        os_mbuf* om = ble_hs_mbuf_from_flat(b, 4);
        ble_gatts_indicate_custom(g_conn, h_racp, om);
        continue;
      }
      if (!g_meas_notify) {
        racp_reply(op, racp::kProcedureNotCompleted);
        continue;
      }
      for (auto& r : sel) send_record(r);
      racp_reply(op, sel.empty() ? racp::kNoRecords : racp::kSuccess);
      printf("[meter] sent %u record(s)\n", static_cast<unsigned>(sel.size()));
    } else if (op == racp::kAbort) {
      racp_reply(op, racp::kSuccess);
    } else {
      racp_reply(op, racp::kOpNotSupported);
    }
  }
}

int chr_access(uint16_t conn, uint16_t attr, ble_gatt_access_ctxt* ctxt, void*) {
  if (attr == h_feat && ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR) {
    // Features: low battery, sensor malfunction... none; multiple bond = no.
    uint16_t feat = 0x0000;
    return os_mbuf_append(ctxt->om, &feat, 2) == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
  }
  if (attr == h_racp && ctxt->op == BLE_GATT_ACCESS_OP_WRITE_CHR) {
    if (!g_racp_indicate) return 0xFD;  // CCCD improperly configured (Glucose Service spec)
    RacpReq q = {};
    uint16_t n = OS_MBUF_PKTLEN(ctxt->om);
    if (n > sizeof q.b) n = sizeof q.b;
    ble_hs_mbuf_to_flat(ctxt->om, q.b, n, &n);
    q.len = static_cast<uint8_t>(n);
    xQueueSend(g_racp_q, &q, 0);
    return 0;
  }
  return BLE_ATT_ERR_UNLIKELY;
}

ble_uuid16_t u_svc = BLE_UUID16_INIT(0x1808), u_meas = BLE_UUID16_INIT(0x2A18), u_ctx = BLE_UUID16_INIT(0x2A34),
             u_feat = BLE_UUID16_INIT(0x2A51), u_racp = BLE_UUID16_INIT(0x2A52);
ble_gatt_chr_def g_chrs[5];
ble_gatt_svc_def g_svcs[2];

void gatt_init() {
  memset(g_chrs, 0, sizeof g_chrs);
  memset(g_svcs, 0, sizeof g_svcs);
  g_chrs[0].uuid = &u_meas.u;
  g_chrs[0].access_cb = chr_access;
  g_chrs[0].flags = BLE_GATT_CHR_F_NOTIFY;
  g_chrs[0].val_handle = &h_meas;
  g_chrs[1].uuid = &u_ctx.u;
  g_chrs[1].access_cb = chr_access;
  g_chrs[1].flags = BLE_GATT_CHR_F_NOTIFY;
  g_chrs[1].val_handle = &h_ctx;
  g_chrs[2].uuid = &u_feat.u;
  g_chrs[2].access_cb = chr_access;
  g_chrs[2].flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_READ_ENC;
  g_chrs[2].val_handle = &h_feat;
  // RACP needs an encrypted, authenticated (PIN) link, like the real meter.
  g_chrs[3].uuid = &u_racp.u;
  g_chrs[3].access_cb = chr_access;
  g_chrs[3].flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_INDICATE | BLE_GATT_CHR_F_WRITE_ENC | BLE_GATT_CHR_F_WRITE_AUTHEN;
  g_chrs[3].val_handle = &h_racp;
  g_svcs[0].type = BLE_GATT_SVC_TYPE_PRIMARY;
  g_svcs[0].uuid = &u_svc.u;
  g_svcs[0].characteristics = g_chrs;
  ble_svc_gap_init();
  ble_svc_gatt_init();
  ble_gatts_count_cfg(g_svcs);
  ble_gatts_add_svcs(g_svcs);
}

void on_sync() {
  ble_hs_util_ensure_addr(0);
  ble_hs_id_infer_auto(0, &g_own_addr_type);
  uint8_t a[6] = {};
  ble_hs_id_copy_addr(g_own_addr_type, a, nullptr);
  printf("[meter] ready, address %02X:%02X:%02X:%02X:%02X:%02X, PIN %06u\n", a[5], a[4], a[3], a[2], a[1], a[0],
         static_cast<unsigned>(kPin));
  if (g_adv_always) adv_start();
}

void host_task(void*) {
  nimble_port_run();
  nimble_port_freertos_deinit();
}

// ---------------------------------------------------------------- console
void add(int mgdl, bool ctrl, int minutes_ago) {
  Rec r = {};
  r.seq = g_next_seq++;
  r.t = meter_now() - minutes_ago * 60;
  r.mgdl = static_cast<int16_t>(mgdl);
  r.control = ctrl ? 1 : 0;
  g_recs.push_back(r);
  if (g_recs.size() > 800) g_recs.erase(g_recs.begin());  // like the meter's 800-record memory
  save();
  printf("[meter] record %u: %d mg/dL%s at %s\n", r.seq, mgdl, ctrl ? " (control)" : "", timeutil::iso(r.t).c_str());
  g_adv_until_us = esp_timer_get_time() + static_cast<int64_t>(kAdvAfterTestSec) * 1000000;
  adv_start();
}

void command(const std::string& line) {
  char cmd[16] = {}, a[32] = {}, b[32] = {};
  int n = sscanf(line.c_str(), "%15s %31s %31s", cmd, a, b);
  if (n < 1) return;
  std::string c = cmd;
  if (c == "add" && n >= 2) add(atoi(a), false, 0);
  else if (c == "addctrl" && n >= 2) add(atoi(a), true, 0);
  else if (c == "addold" && n >= 3) add(atoi(a), false, atoi(b));
  else if (c == "list") {
    printf("[meter] %u record(s), next number %u\n", static_cast<unsigned>(g_recs.size()), g_next_seq);
    for (auto& r : g_recs)
      printf("  #%u  %s  %d mg/dL%s\n", r.seq, timeutil::iso(r.t).c_str(), r.mgdl, r.control ? "  control" : "");
  } else if (c == "clear") {
    g_recs.clear();
    save();
    printf("[meter] records deleted (numbering continues at %u)\n", g_next_seq);
  } else if (c == "reset") {
    g_recs.clear();
    g_next_seq = 1;
    save();
    printf("[meter] memory reset: numbering starts again at 1\n");
  } else if (c == "adv" && n >= 2) {
    g_adv_always = std::string(a) == "on";
    if (g_adv_always) adv_start();
    else adv_stop();
  } else if (c == "time" && n >= 3) {
    WallTime t;
    if (timeutil::parse_iso(std::string(a) + " " + b, t)) {
      g_clock_base = t;
      g_clock_base_us = esp_timer_get_time();
      printf("[meter] clock set to %s\n", timeutil::iso(meter_now()).c_str());
    } else {
      printf("[meter] use: time YYYY-MM-DD HH:MM:SS\n");
    }
  } else if (c == "forget") {
    ble_store_clear();
    printf("[meter] pairing keys deleted\n");
  } else if (c == "pin") {
    printf("[meter] PIN %06u\n", static_cast<unsigned>(kPin));
  } else {
    printf("commands: add N | addctrl N | addold N MIN | list | clear | reset | adv on|off | time Y-M-D H:M:S | forget | pin\n");
  }
}

}  // namespace

int gap_event(ble_gap_event* e, void*) {
  switch (e->type) {
    case BLE_GAP_EVENT_CONNECT:
      g_advertising = false;
      if (e->connect.status == 0) {
        g_conn = e->connect.conn_handle;
        printf("[meter] hub connected\n");
      } else if (g_adv_always) {
        adv_start();
      }
      return 0;
    case BLE_GAP_EVENT_DISCONNECT:
      g_conn = BLE_HS_CONN_HANDLE_NONE;
      g_meas_notify = g_racp_indicate = false;
      printf("[meter] disconnected (0x%X)\n", e->disconnect.reason);
      if (g_adv_always || esp_timer_get_time() < g_adv_until_us) adv_start();
      return 0;
    case BLE_GAP_EVENT_ADV_COMPLETE:
      g_advertising = false;
      return 0;
    case BLE_GAP_EVENT_SUBSCRIBE:
      if (e->subscribe.attr_handle == h_meas) g_meas_notify = e->subscribe.cur_notify;
      if (e->subscribe.attr_handle == h_racp) g_racp_indicate = e->subscribe.cur_indicate;
      return 0;
    case BLE_GAP_EVENT_PASSKEY_ACTION:
      if (e->passkey.params.action == BLE_SM_IOACT_DISP) {
        ble_sm_io io = {};
        io.action = BLE_SM_IOACT_DISP;
        io.passkey = kPin;
        printf("[meter] PAIRING: type PIN %06u on the hub\n", static_cast<unsigned>(kPin));
        ble_sm_inject_io(e->passkey.conn_handle, &io);
      }
      return 0;
    case BLE_GAP_EVENT_ENC_CHANGE:
      printf("[meter] encryption %s\n", e->enc_change.status == 0 ? "on" : "FAILED");
      return 0;
    case BLE_GAP_EVENT_REPEAT_PAIRING: {
      ble_gap_conn_desc d;
      if (ble_gap_conn_find(e->repeat_pairing.conn_handle, &d) == 0) ble_store_util_delete_peer(&d.peer_id_addr);
      return BLE_GAP_REPEAT_PAIRING_RETRY;
    }
    default:
      return 0;
  }
}

extern "C" void app_main(void) {
  esp_err_t e = nvs_flash_init();
  if (e == ESP_ERR_NVS_NO_FREE_PAGES || e == ESP_ERR_NVS_NEW_VERSION_FOUND) {
    nvs_flash_erase();
    nvs_flash_init();
  }
  load();
  timeutil::parse_iso("2026-12-15 08:00:00", g_clock_base);
  g_clock_base_us = esp_timer_get_time();
  g_racp_q = xQueueCreate(4, sizeof(RacpReq));
  xTaskCreate(racp_task, "racp", 4096, nullptr, 4, nullptr);

  nimble_port_init();
  ble_hs_cfg.sync_cb = on_sync;
  ble_hs_cfg.store_status_cb = ble_store_util_status_rr;
  ble_hs_cfg.sm_io_cap = BLE_SM_IO_CAP_DISP_ONLY;
  ble_hs_cfg.sm_bonding = 1;
  ble_hs_cfg.sm_mitm = 1;
  ble_hs_cfg.sm_sc = 1;
  ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
  ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
  gatt_init();
  ble_svc_gap_device_name_set("NexusAid FakeMeter");
  ble_store_config_init();
  nimble_port_freertos_init(host_task);

  uart_driver_install(UART_NUM_0, 512, 0, 0, nullptr, 0);
  printf("NexusAid fake meter. %u stored record(s). Type help.\n", static_cast<unsigned>(g_recs.size()));
  std::string line;
  uint8_t ch;
  for (;;) {
    if (uart_read_bytes(UART_NUM_0, &ch, 1, pdMS_TO_TICKS(100)) == 1) {
      if (ch == '\r' || ch == '\n') {
        if (!line.empty()) command(line);
        line.clear();
      } else if (line.size() < 80) {
        line.push_back(static_cast<char>(ch));
      }
    }
    if (!g_adv_always && g_advertising && g_conn == BLE_HS_CONN_HANDLE_NONE && esp_timer_get_time() > g_adv_until_us)
      adv_stop();
  }
}
