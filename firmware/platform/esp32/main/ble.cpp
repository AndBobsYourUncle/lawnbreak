#include "ble.hpp"

#include <algorithm>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>

#include "esp_heap_caps.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

namespace lbble {
namespace {
std::string name;
rb::BleHandler handler;
bool running = false;
uint8_t addr_type = 0;
uint16_t reply_handle = 0;

std::mutex mu;   // the four below: the Bluetooth task fills them, the answering thread empties them
std::condition_variable cv;
rb::BleMessage incoming;
std::deque<std::pair<uint16_t, std::string>> asked;   // which connection, what
uint16_t phone = BLE_HS_CONN_HANDLE_NONE;

// 8f1e0a10-6a3c-4d0b-9b1e-4c4252454b0x, last byte first
#define LB_UUID(x) BLE_UUID128_INIT(x, 0x4b, 0x45, 0x52, 0x42, 0x4c, 0x1e, 0x9b, 0x0b, 0x4d, 0x3c, 0x6a, 0x10, 0x0a, 0x1e, 0x8f)
const ble_uuid128_t kService = LB_UUID(0x01), kAsk = LB_UUID(0x02), kReply = LB_UUID(0x03);

int on_access(uint16_t conn, uint16_t, ble_gatt_access_ctxt* c, void*) {
  if (c->op != BLE_GATT_ACCESS_OP_WRITE_CHR) return 0;   // replies come as notifications; reading one gives nothing
  char piece[BLE_ATT_ATTR_MAX_LEN];
  uint16_t n = 0;
  if (ble_hs_mbuf_to_flat(c->om, piece, sizeof piece, &n) != 0) return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
  std::lock_guard<std::mutex> g(mu);
  if (incoming.add(piece, n) && asked.size() < 4) {
    asked.emplace_back(conn, incoming.take());
    cv.notify_one();
  }
  return 0;
}

const ble_gatt_chr_def kChars[] = {
    {.uuid = &kAsk.u, .access_cb = on_access, .flags = BLE_GATT_CHR_F_WRITE},
    {.uuid = &kReply.u, .access_cb = on_access, .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY, .val_handle = &reply_handle},
    {}};
const ble_gatt_svc_def kServices[] = {{.type = BLE_GATT_SVC_TYPE_PRIMARY, .uuid = &kService.u, .characteristics = kChars}, {}};

void advertise();

int on_gap(ble_gap_event* e, void*) {
  if (e->type == BLE_GAP_EVENT_CONNECT) {
    if (e->connect.status != 0) { advertise(); return 0; }
    std::lock_guard<std::mutex> g(mu);
    phone = e->connect.conn_handle;
    incoming = {};
  } else if (e->type == BLE_GAP_EVENT_DISCONNECT) {
    {
      std::lock_guard<std::mutex> g(mu);
      phone = BLE_HS_CONN_HANDLE_NONE;
      asked.clear();
    }
    advertise();   // one phone at a time: findable again once it's gone
  } else if (e->type == BLE_GAP_EVENT_ADV_COMPLETE) {
    advertise();
  }
  return 0;
}

void advertise() {
  ble_hs_adv_fields f{}, more{};   // 31 bytes each: the service in the first, the name in the second
  f.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
  f.uuids128 = &kService;
  f.num_uuids128 = 1;
  f.uuids128_is_complete = 1;
  more.name = reinterpret_cast<const uint8_t*>(name.data());
  more.name_len = uint8_t(name.size());
  more.name_is_complete = 1;
  ble_gap_adv_params p{};
  p.conn_mode = BLE_GAP_CONN_MODE_UND;
  p.disc_mode = BLE_GAP_DISC_MODE_GEN;
  int rc = ble_gap_adv_set_fields(&f);
  if (!rc) rc = ble_gap_adv_rsp_set_fields(&more);
  if (!rc) rc = ble_gap_adv_start(addr_type, nullptr, BLE_HS_FOREVER, &p, on_gap, nullptr);
  if (rc && rc != BLE_HS_EALREADY && rc != BLE_HS_EDISABLED) printf("ble: can't advertise (%d)\n", rc);
}

void on_sync() {
  ble_hs_util_ensure_addr(0);
  ble_hs_id_infer_auto(0, &addr_type);
  advertise();
}

void host_task(void*) {
  nimble_port_run();   // until nimble_port_stop()
  nimble_port_freertos_deinit();
}

void send(uint16_t conn, const std::string& reply) {
  size_t max = std::min<size_t>(ble_att_mtu(conn), 512) - 3;
  for (const std::string& piece : rb::ble_pieces(reply, max)) {
    int rc = BLE_HS_ENOMEM;
    for (int tries = 0; tries < 100 && rc == BLE_HS_ENOMEM; tries++) {   // its buffers are few: wait for the radio to catch up
      if (tries) std::this_thread::sleep_for(std::chrono::milliseconds(20));
      os_mbuf* om = ble_hs_mbuf_from_flat(piece.data(), uint16_t(piece.size()));
      if (om) rc = ble_gatts_notify_custom(conn, reply_handle, om);   // takes om, whatever it returns
    }
    if (rc) { printf("ble: a reply didn't go (%d)\n", rc); return; }
  }
}

void answer() {
  for (;;) {
    std::pair<uint16_t, std::string> q;
    {
      std::unique_lock<std::mutex> l(mu);
      cv.wait(l, [] { return !asked.empty(); });
      q = std::move(asked.front());
      asked.pop_front();
    }
    std::string reply = rb::ble_answer(q.second, handler);   // a scan takes seconds: not on the Bluetooth task
    bool here;
    {
      std::lock_guard<std::mutex> l(mu);
      here = phone == q.first;
    }
    if (here) send(q.first, reply);
  }
}
}  // namespace

void begin(const std::string& n, rb::BleHandler h) {
  name = n;
  handler = std::move(h);
  std::thread(answer).detach();
}

void set(bool on) {
  if (on == running) return;
  size_t before = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  if (on) {
    if (esp_err_t e = nimble_port_init()) { printf("ble: didn't start (%s)\n", esp_err_to_name(e)); return; }
    ble_hs_cfg.sync_cb = on_sync;
    ble_svc_gap_init();
    ble_svc_gatt_init();
    ble_svc_gap_device_name_set(name.c_str());
    int rc = ble_gatts_count_cfg(kServices);
    if (!rc) rc = ble_gatts_add_svcs(kServices);
    if (rc) { printf("ble: no service (%d)\n", rc); nimble_port_deinit(); return; }
    ble_att_set_preferred_mtu(512);
    nimble_port_freertos_init(host_task);
  } else {
    {
      std::lock_guard<std::mutex> g(mu);
      phone = BLE_HS_CONN_HANDLE_NONE;
      asked.clear();
    }
    if (nimble_port_stop() != 0) { printf("ble: didn't stop\n"); return; }
    nimble_port_deinit();
  }
  running = on;
  printf("ble: %s, internal RAM %u -> %u\n", on ? "on" : "off", unsigned(before), unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)));
}

}  // namespace lbble
