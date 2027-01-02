#include "wifi.hpp"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>

#include "esp_event.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "json.hpp"
#include "nvs.h"
#include "sdkconfig.h"

namespace lbwifi {
namespace {
EventGroupHandle_t events;
constexpr int kGotIp = 1, kFailed = 2;
esp_netif_t* sta = nullptr;
esp_netif_t* ap = nullptr;
std::string own;
bool joined = false, ap_on = false, have_saved = false;
int64_t lost_at = 0;
int64_t keep_own_until = 0;   // someone is setting it up: the setup network stays until they're done (setup_done), or this
bool waiting = false;        // to be set up: no network saved, or not reachable for a while
std::function<void(bool)> waiting_hook;
bool waiting_told = false;
std::atomic<bool> own_wanted{false};   // the button
int64_t own_until = 0;
std::atomic<bool> own_done{false}, joining{false};
std::mutex mu;   // join() and the monitor
std::function<void(std::function<void()>)> flash = [](std::function<void()> f) { f(); };   // where join() may use NVS

int64_t now_ms() { return esp_timer_get_time() / 1000; }

void on_event(void*, esp_event_base_t base, int32_t id, void* data) {
  if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
    if (have_saved) esp_wifi_connect();
  } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
    if (joined || !lost_at) lost_at = now_ms();
    joined = false;
    xEventGroupClearBits(events, kGotIp);
    auto* d = static_cast<wifi_event_sta_disconnected_t*>(data);
    if (d && (d->reason == WIFI_REASON_AUTH_FAIL || d->reason == WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT)) xEventGroupSetBits(events, kFailed);
    if (have_saved) esp_wifi_connect();   // keep trying
  } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
    joined = true;
    lost_at = 0;
    xEventGroupSetBits(events, kGotIp);
  }
}

bool load(std::string& ssid, std::string& pass) {
  nvs_handle_t h;
  if (nvs_open("wifi", NVS_READONLY, &h) == ESP_OK) {
    char s[33] = {0}, p[65] = {0};
    size_t ls = sizeof s, lp = sizeof p;
    bool ok = nvs_get_str(h, "ssid", s, &ls) == ESP_OK;
    if (ok) nvs_get_str(h, "pass", p, &lp);
    nvs_close(h);
    if (ok && s[0]) { ssid = s; pass = p; return true; }
  }
  ssid = CONFIG_LB_DEV_WIFI_SSID;
  pass = CONFIG_LB_DEV_WIFI_PASSWORD;
  return !ssid.empty();
}

bool store(const std::string& ssid, const std::string& pass) {
  nvs_handle_t h;
  if (nvs_open("wifi", NVS_READWRITE, &h) != ESP_OK) return false;
  bool ok = nvs_set_str(h, "ssid", ssid.c_str()) == ESP_OK && nvs_set_str(h, "pass", pass.c_str()) == ESP_OK && nvs_commit(h) == ESP_OK;
  nvs_close(h);
  return ok;
}

void set_sta(const std::string& ssid, const std::string& pass) {
  wifi_config_t c{};
  strncpy(reinterpret_cast<char*>(c.sta.ssid), ssid.c_str(), sizeof c.sta.ssid - 1);
  strncpy(reinterpret_cast<char*>(c.sta.password), pass.c_str(), sizeof c.sta.password - 1);
  esp_wifi_set_config(WIFI_IF_STA, &c);
}

void own_up() {
  if (ap_on) return;
  if (!ap) {
    ap = esp_netif_create_default_wifi_ap();
    // tell phones where the setup page is as they get their address (DHCP option 114), besides the DNS and the redirect
    static char page[] = "http://192.168.4.1/";
    esp_netif_dhcps_stop(ap);
    esp_netif_dhcps_option(ap, ESP_NETIF_OP_SET, ESP_NETIF_CAPTIVEPORTAL_URI, page, strlen(page));
    esp_netif_dhcps_start(ap);
  }
  esp_wifi_set_mode(WIFI_MODE_APSTA);   // the station side stays on: it keeps trying, and it scans
  wifi_config_t c{};
  strncpy(reinterpret_cast<char*>(c.ap.ssid), own.c_str(), sizeof c.ap.ssid - 1);
  c.ap.ssid_len = uint8_t(own.size());
  c.ap.channel = 1;
  c.ap.max_connection = 4;
  c.ap.authmode = WIFI_AUTH_OPEN;   // open, for setup: secrets cross it sealed to the module's key (core/seal.hpp)
  esp_wifi_set_config(WIFI_IF_AP, &c);
  ap_on = true;
  printf("wifi: own network %s is up\n", own.c_str());
}

void own_down() {
  if (!ap_on) return;
  esp_wifi_set_mode(WIFI_MODE_STA);
  ap_on = false;
  printf("wifi: own network is down\n");
}

// The unplanned loss: after two minutes without the saved network it waits to be set up; a minute back on it ends that,
// and takes the setup network down too, if the button had put it up. After a setup it waits for the phone to say it's done, for up to five minutes: taking the network
// away closes the phone's setup window, with whatever it was saying.
void monitor() {
  int64_t back_since = 0;
  for (;;) {
    std::this_thread::sleep_for(std::chrono::seconds(1));
    std::function<void(bool)> tell;
    {
      std::lock_guard<std::mutex> g(mu);
      if (waiting_hook && waiting_told != waiting) { waiting_told = waiting; tell = waiting_hook; }
    }
    if (tell) tell(waiting_told);   // this thread's stack is in internal RAM, as starting Bluetooth needs
    std::lock_guard<std::mutex> g(mu);
    bool done = own_done.exchange(false);
    if (own_wanted.exchange(false) && !joined) {
      own_up();
      own_until = now_ms() + 15 * 60000;
    }
    if (ap_on && !joined && now_ms() > own_until) {   // an open network isn't left on: 15 minutes, or while a phone is on it
      wifi_sta_list_t l{};
      if (esp_wifi_ap_get_sta_list(&l) == ESP_OK && l.num) own_until = now_ms() + 60000;
      else own_down();
    }
    if (!have_saved) continue;
    if (!joined && lost_at && now_ms() - lost_at > 120000) waiting = true;
    if (joined) {
      if (!back_since) back_since = now_ms();
      if ((waiting || ap_on) && (done || (now_ms() - back_since > 60000 && now_ms() > keep_own_until))) {
        own_down();
        waiting = false;
      }
    } else back_since = 0;
  }
}
}  // namespace

bool start(const std::string& own_name, int wait_ms) {
  own = own_name;
  events = xEventGroupCreate();
  esp_netif_init();
  esp_event_loop_create_default();
  sta = esp_netif_create_default_wifi_sta();
  wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
  esp_wifi_init(&cfg);
  esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, nullptr);
  esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, nullptr);
  std::string ssid, pass;
  have_saved = load(ssid, pass);
  esp_wifi_set_mode(WIFI_MODE_STA);
  if (have_saved) set_sta(ssid, pass);
  else waiting = true;
  esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
  esp_wifi_start();
  std::thread(monitor).detach();
  if (!have_saved) return false;
  lost_at = now_ms();
  bool ok = xEventGroupWaitBits(events, kGotIp, pdFALSE, pdTRUE, pdMS_TO_TICKS(wait_ms)) & kGotIp;
  if (!ok) { std::lock_guard<std::mutex> g(mu); waiting = true; }   // can't join it yet: ready for another, meanwhile
  return ok;
}

std::string address() {
  esp_netif_ip_info_t ip{};
  esp_netif_t* n = joined ? sta : ap;
  if (!n || esp_netif_get_ip_info(n, &ip) != ESP_OK) return "";
  char b[16];
  snprintf(b, sizeof b, IPSTR, IP2STR(&ip.ip));
  return b;
}

bool own_on() { return ap_on; }
bool on() { return joined; }
void own_please() { own_wanted = true; }
void use_flash_task(std::function<void(std::function<void()>)> f) { flash = std::move(f); }
void on_waiting(std::function<void(bool)> f) { std::lock_guard<std::mutex> g(mu); waiting_hook = std::move(f); }
bool trying() { return !joined && (joining || (have_saved && !waiting && !ap_on)); }

void setup_done() { own_done = true; }   // within a second: the reply gets out first

std::string status_json() {
  std::string ssid;
  int rssi = 0;
  wifi_ap_record_t r{};
  if (joined && esp_wifi_sta_get_ap_info(&r) == ESP_OK) { ssid = reinterpret_cast<char*>(r.ssid); rssi = r.rssi; }
  return "{\"joined\":" + std::string(joined ? "true" : "false") + ",\"ssid\":" + rb::json::str(ssid) + ",\"rssi\":" + std::to_string(rssi) +
         ",\"ip\":" + rb::json::str(address()) + ",\"own\":" + rb::json::str(own) + ",\"own_on\":" + (ap_on ? "true" : "false") + "}";
}

std::string scan_json() {
  wifi_scan_config_t sc{};
  sc.show_hidden = false;
  if (esp_wifi_scan_start(&sc, true) != ESP_OK) return "[]";
  uint16_t n = 30;
  std::vector<wifi_ap_record_t> recs(n);
  esp_wifi_scan_get_ap_records(&n, recs.data());
  recs.resize(n);
  std::sort(recs.begin(), recs.end(), [](const wifi_ap_record_t& a, const wifi_ap_record_t& b) { return a.rssi > b.rssi; });
  std::vector<std::string> seen;
  std::string out = "[";
  for (auto& r : recs) {
    std::string s = reinterpret_cast<char*>(r.ssid);
    if (s.empty() || s == own || std::find(seen.begin(), seen.end(), s) != seen.end()) continue;   // one row per network
    seen.push_back(s);
    out += (out.size() > 1 ? "," : "") + std::string("{\"ssid\":") + rb::json::str(s) + ",\"rssi\":" + std::to_string(r.rssi) +
           ",\"secure\":" + (r.authmode == WIFI_AUTH_OPEN ? "false" : "true") + "}";
  }
  return out + "]";
}

bool join(const std::string& ssid, const std::string& password, std::string& err) {
  std::lock_guard<std::mutex> g(mu);
  std::string old_ssid, old_pass;
  bool had = false;
  flash([&] { had = load(old_ssid, old_pass); });   // the thread asking may have its stack in PSRAM, which is off meanwhile
  bool was_on = waiting || ap_on;
  joining = true;
  have_saved = true;
  xEventGroupClearBits(events, kGotIp | kFailed);
  esp_wifi_disconnect();
  set_sta(ssid, password);
  esp_wifi_connect();
  EventBits_t b = xEventGroupWaitBits(events, kGotIp | kFailed, pdFALSE, pdFALSE, pdMS_TO_TICKS(25000));
  joining = false;
  if (b & kGotIp) {
    bool saved = false;
    flash([&] { saved = store(ssid, password); });
    if (!saved) printf("wifi: couldn't save the network\n");
    printf("wifi: joined %s\n", ssid.c_str());
    keep_own_until = was_on ? now_ms() + 300000 : 0;   // monitor() takes the setup network down
    return true;
  }
  err = (b & kFailed) ? "the password looks wrong" : "no answer (out of range, or a mistyped name)";
  have_saved = had;
  esp_wifi_disconnect();
  if (had) { set_sta(old_ssid, old_pass); esp_wifi_connect(); }
  return false;
}

}  // namespace lbwifi
