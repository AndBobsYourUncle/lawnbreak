// The Lawnbreak module on an ESP32-S3 (a Seeed XIAO ESP32S3 on the module kit, hardware/module-kit).
// The same module as the Pi's (platform/linux/main.cpp): the controller session, the API and web page, the relay,
// Home Assistant, weather, alerts, history. Only this layer differs: Wi-Fi, flash storage, mDNS, NTP, and the
// controller line on core 1.
#include <atomic>
#include <dirent.h>
#include <strings.h>

#include <cstdio>
#include <mutex>
#include <functional>
#include <deque>
#include <condition_variable>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "api.hpp"
#include "controller.hpp"
#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_mac.h"
#include "esp_event.h"
#include "esp_netif_sntp.h"
#include "esp_sntp.h"
#include "esp_pthread.h"
#include "esp_vfs_fat.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "http_server.hpp"
#include "https_get.hpp"
#include "link_esp32.hpp"
#include "mdns.h"
#include "mqtt_client.hpp"
#include "esphome_server.hpp"
#include <cstring>
#include "nvs_flash.h"
#include "esp_system.h"
#include "esp_attr.h"
#include "relay_client.hpp"
#include "board.hpp"
#include "button.hpp"
#include "ble.hpp"
#include "captive_dns.hpp"
#include "ota.hpp"
#include "wifi.hpp"

extern const char* kWebPage;

namespace {
constexpr int kPort = 80;
const char* kState = "/data/state.txt";
const char* kActivity = "/data/activity.log";
const char* kHistory = "/data/history.log";

std::string read_file(const std::string& p) {
  std::ifstream f(p);
  std::stringstream s;
  s << f.rdbuf();
  return s.str();
}
void write_file(const std::string& p, const std::string& data) {
  std::string tmp = p + ".tmp";
  {
    std::ofstream f(tmp, std::ios::trunc);
    f << data;
  }
  remove(p.c_str());   // FAT's rename won't replace an existing file
  rename(tmp.c_str(), p.c_str());
}
// a valve box's photo, by the box's id
std::string photo_file(int id) { return "/data/valve" + std::to_string(id) + ".jpg"; }
bool write_photo(int id, const std::string& image) {
  std::string p = photo_file(id), tmp = p + ".tmp";
  bool ok;
  {
    std::ofstream f(tmp, std::ios::trunc | std::ios::binary);
    f.write(image.data(), std::streamsize(image.size()));
    f.close();
    ok = bool(f);
  }
  if (!ok) { remove(tmp.c_str()); return false; }   // full: the photo it had stays
  remove(p.c_str());
  return rename(tmp.c_str(), p.c_str()) == 0;
}
void remove_photos() {
  std::vector<std::string> all;
  if (DIR* d = opendir("/data")) {
    while (dirent* e = readdir(d))
      if (strncasecmp(e->d_name, "valve", 5) == 0) all.push_back(std::string("/data/") + e->d_name);
    closedir(d);
  }
  for (auto& p : all) remove(p.c_str());
}
void append_file(const std::string& p, const std::string& line) {
  std::ofstream f(p, std::ios::app);
  f << line;
}

// Every flash write (settings, logs, a firmware update) runs on this one task. Erasing a sector (FAT's wear levelling,
// or the OTA slot) needs more stack than a web request's 10 KB, and giving every request 16 KB ran internal RAM out
// (and into pieces) with a couple of phones connected. One 16 KB stack, set aside at start, does them all in turn.
struct FlashJob {
  std::function<void()> f;
  bool done = false;
};
std::mutex flash_mu;
std::condition_variable flash_cv;
std::deque<FlashJob*> flash_q;
void on_flash_task(std::function<void()> f) {
  FlashJob j{std::move(f)};
  std::unique_lock<std::mutex> l(flash_mu);
  flash_q.push_back(&j);
  flash_cv.notify_all();
  flash_cv.wait(l, [&] { return j.done; });
}
void flash_worker() {
  std::unique_lock<std::mutex> l(flash_mu);
  for (;;) {
    flash_cv.wait(l, [] { return !flash_q.empty(); });
    FlashJob* j = flash_q.front();
    flash_q.pop_front();
    l.unlock();
    j->f();
    l.lock();
    j->done = true;
    flash_cv.notify_all();
  }
}

// threads started after this get these settings (std::thread is a pthread on ESP-IDF)
void thread_cfg(const char* name, int core, int prio, size_t stack, bool psram = false, bool inherit = false) {
  esp_pthread_cfg_t c = esp_pthread_get_default_config();
  c.thread_name = name;
  c.pin_to_core = core;
  c.prio = prio;
  c.stack_size = stack;
  if (psram) c.stack_alloc_caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
  c.inherit_cfg = inherit;
  esp_pthread_set_cfg(&c);
}
}  // namespace

// The last smart step reached, kept across a restart (not across power loss): what a crash was doing.
RTC_NOINIT_ATTR static char g_crumb[200];
RTC_NOINIT_ATTR static uint32_t g_crumb_magic;

static const char* reset_name(esp_reset_reason_t r) {
  switch (r) {
    case ESP_RST_POWERON: return "power on";
    case ESP_RST_SW: return "restarted on purpose";
    case ESP_RST_PANIC: return "crash";
    case ESP_RST_INT_WDT: return "interrupt watchdog";
    case ESP_RST_TASK_WDT: return "task watchdog";
    case ESP_RST_WDT: return "watchdog";
    case ESP_RST_BROWNOUT: return "brownout (power dipped)";
    case ESP_RST_DEEPSLEEP: return "deep sleep";
    default: return "other";
  }
}

extern "C" void app_main() {
  if (nvs_flash_init() != ESP_OK) { nvs_flash_erase(); nvs_flash_init(); }
  esp_vfs_fat_mount_config_t fat{};
  fat.format_if_mount_failed = true;
  fat.max_files = 6;
  wl_handle_t wl;
  if (esp_vfs_fat_spiflash_mount_rw_wl("/data", "storage", &fat, &wl) != ESP_OK) printf("lawnbreak: storage didn't mount\n");

  // identity from the chip's factory MAC: stable, unique, nothing to configure
  uint8_t mac[6];
  esp_efuse_mac_get_default(mac);
  char idb[16], own[24], host[24];
  snprintf(idb, sizeof idb, "lb-%02x%02x%02x%02x%02x%02x", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  snprintf(own, sizeof own, "Lawnbreak-%02X%02X", mac[4], mac[5]);
  // unless it took on another module's backup: then it's that one to everybody (core/api_backup.cpp), its name on the
  // network and Home Assistant's id for it included. The setup network keeps this board's own name.
  static std::string id = rb::Api::saved_id(read_file(kState), idb);
  std::string machex = std::string(idb).substr(3);
  if (id.size() == 15 && id.rfind("lb-", 0) == 0 && id.find_first_not_of("0123456789abcdef", 3) == std::string::npos) machex = id.substr(3);
  snprintf(host, sizeof host, "lawnbreak-%s", machex.substr(8).c_str());

  // the last resort: BOOT held 10 s forgets everything the module knows (its Wi-Fi, who has access, its settings and
  // logs, its key) and it starts over as new. Before anything else, so it works even if the rest won't start.
  static std::atomic<rb::Controller*> controller{nullptr};   // for the LED, which starts first
  lbbutton::start([] {
    remove(kState); remove(kActivity); remove(kHistory);
    remove_photos();
    nvs_flash_erase();   // the saved Wi-Fi network
  }, [] {
    if (!lbwifi::on()) return lbwifi::trying() ? rb::Led::Joining : lbwifi::own_on() ? rb::Led::SetupWifi : rb::Led::Setup;
    rb::Controller* c = controller;
    if (!c) return rb::Led::Joining;
    rb::Status st = c->status();
    return !st.connected ? rb::Led::NoController : st.active.empty() ? rb::Led::Ok : rb::Led::Watering;
  }, lbwifi::own_please);

  static rb::Esp32Link link;
  link.begin();
  link.log(std::string("lawnbreak ") + esp_app_get_description()->version + ": " + id + " on " + lbboard::pins().name);

  bool joined = lbwifi::start(own, 30000);
  link.log(joined ? "wifi: joined, " + lbwifi::address() : std::string("wifi: waiting to be set up as ") + own);

  esp_sntp_config_t sntp = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
  sntp.sync_cb = [](timeval*) { printf("clock: set from the internet\n"); };
  esp_netif_sntp_init(&sntp);
  // Ask again as soon as it's on a network: with none it asks less and less often, and until it knows the time it
  // turns down every signed request, the new owner's first ones included.
  esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, [](void*, esp_event_base_t, int32_t, void*) { esp_sntp_restart(); }, nullptr);

  mdns_init();
  mdns_hostname_set(host);
  mdns_instance_name_set("Lawnbreak");
  mdns_txt_item_t txt[] = {{"id", id.c_str()}};
  mdns_service_add(nullptr, "_lawnbreak", "_tcp", kPort, txt, 1);

  static rb::Controller ctl(link);
  controller = &ctl;
  thread_cfg("flash", 0, 6, 16384);   // the flash writer (on_flash_task): first, so its 16 KB is one unbroken block
  std::thread(flash_worker).detach();
  thread_cfg("controller", 1, 20, 12288);   // core 1, above the network tasks: the Manchester timing
  std::thread([] { ctl.run(); }).detach();
  // everything else on core 0, with Wi-Fi: stacks in PSRAM (each used under 3 KB of 10 KB in internal RAM, measured
  // 2026-12-04), and passed on to the threads these start (the relay's remote requests run the same handlers as
  // web requests). None of them writes flash itself: that goes through on_flash_task.
  thread_cfg("lb", 0, 5, 16384, true, true);

  static rb::Api api(ctl, [] { return read_file(kState); }, [](const std::string& s) { on_flash_task([&] { write_file(kState, s); }); }, kWebPage, id);
  api.set_activity_store([] { return read_file(kActivity); }, [](const std::string& line) { on_flash_task([&] { append_file(kActivity, line); }); });
  {   // reading goes through the flash task too: a web request's stack is in PSRAM, which is off while flash is read
    rb::Api::PhotoStore ps;
    ps.load = [](int n) { std::string s; on_flash_task([&] { s = read_file(photo_file(n)); }); return s; };
    ps.save = [](int n, const std::string& image) { bool ok = false; on_flash_task([&] { ok = write_photo(n, image); }); return ok; };
    ps.remove = [](int n) { on_flash_task([&] { remove(photo_file(n).c_str()); }); };
    api.set_photo_store(ps);
  }
  static rb::RelayClient relay(api, id, [] { return ctl.status().version; });
  api.on_relay_change([] { relay.restart(); });
  api.start_order_keeper();
  api.set_history_store([] { return read_file(kHistory); }, [](const std::string& line) { on_flash_task([&] { append_file(kHistory, line); }); });
  api.start_history();
  api.set_weather_fetch(rb::https_get);
  {
    const uint32_t kMagic = 0x4C42434Eu;   // "LBCN": the crumb survived a restart (RTC memory is random after power on)
    esp_reset_reason_t why = esp_reset_reason();
    std::string last = g_crumb_magic == kMagic ? std::string(g_crumb, strnlen(g_crumb, sizeof g_crumb)) : "";
    api.set_trace(std::string("restarted: ") + reset_name(why) + (last.empty() ? "" : "; the last smart step: " + last));
    g_crumb_magic = kMagic;
    g_crumb[0] = 0;
    api.set_crumb([](const std::string& t) {
      size_t n = std::min(t.size(), sizeof g_crumb - 1);
      memcpy(g_crumb, t.data(), n);
      g_crumb[n] = 0;
    });
  }
  api.start_weather();
  api.set_alert_post(rb::https_post);
  api.start_alerts();
  static rb::MqttClient mqtt(api, id, [] { return ctl.status().version; });
  api.on_mqtt_change([] { mqtt.restart(); });
  mqtt.start();
  relay.start();
  api.set_local_name(std::string(host) + ".local");
  api.set_version(lbota::version());
  // Home Assistant's ESPHome integration (docs/home-assistant.md): found by itself over mDNS, added with the key
  {
    static rb::EsphomeServer esph(api, host, machex, [] { return ctl.status().version; }, kPort);
    api.on_esphome_change([] { esph.restart(); });
    esph.start();
    auto txt = rb::esphome_txt(api, machex);
    std::vector<mdns_txt_item_t> items;
    for (auto& t : txt) items.push_back({t.first.c_str(), t.second.c_str()});
    mdns_service_add(host, "_esphomelib", "_tcp", esph.port(), items.data(), items.size());
  }
  // Wi-Fi from the page and the app (passwords sealed to the module's key), and the setup portal
  rb::Api::WifiHooks wh;
  wh.status = lbwifi::status_json;
  wh.scan = lbwifi::scan_json;
  wh.join = lbwifi::join;
  lbwifi::use_flash_task(on_flash_task);
  wh.done = lbwifi::setup_done;
  api.set_wifi(wh);
  api.set_captive(lbwifi::own_on);
  lbble::begin(own, [](const std::string& m, const std::string& p, const std::string& b, const rb::Api::Headers& hd) { return api.handle(m, p, b, hd); });
  lbwifi::on_waiting(lbble::set);
  api.set_updater([](const std::string& image, std::string& version, std::string& err) {
    bool ok = false;
    on_flash_task([&] { ok = lbota::apply(image, version, err); });
    return ok;
  });
  api.set_restorer([](const std::string& state, const std::string& history, const std::string& activity, std::string& err) {
    bool ok = false;
    on_flash_task([&] {
      write_file(kHistory, history);
      write_file(kActivity, activity);
      write_file(kState, state);   // last: until it's there, this is still the module it was
      ok = read_file(kState) == state;
      if (ok) { remove_photos(); lbota::confirm(); }   // a restart within a minute of an update mustn't roll it back
    });
    if (!ok) { err = "couldn't write the backup"; return false; }
    std::thread([] {   // let the reply go out first
      std::this_thread::sleep_for(std::chrono::milliseconds(1500));
      esp_restart();
    }).detach();
    return true;
  });
  // updates from published releases, checked a minute after starting and every 6 hours (core/api_release.cpp)
  api.set_download([](const std::string& host, const std::string& path, std::string& body, std::string& err) {
    return rb::https_download(host, path, body, err, 3 * 1024 * 1024);
  });
  api.start_release_checks();
  std::thread([] {   // a clean minute on new firmware keeps it; otherwise the next restart rolls back
    std::this_thread::sleep_for(std::chrono::seconds(60));
    on_flash_task(lbota::confirm);   // writes the OTA records: not from a PSRAM stack
  }).detach();
  lbdns::start(lbwifi::own_on);

  rb::HttpServer::Handlers h;
  h.request = [](const std::string& m, const std::string& p, const std::string& b, const std::map<std::string, std::string>& hd) {
    return api.handle(m, p, b, hd);
  };
  h.authorize_events = [](const std::string& p, const std::map<std::string, std::string>& hd) { return api.authorize_events(p, hd); };
  h.snapshot = [] { return api.status_json(); };
  h.wait_change = [](uint64_t seen, int ms) { return ctl.wait_change(seen, ms); };
  // web requests (started from this task, which runs the server): stacks in PSRAM, 32 KB each. A rename used 11 KB;
  // a smart watering check (the plan, then the forecast's download and TLS handshake on top) overflowed 16 KB and
  // restarted the module (2026-12-20). Two phones keep ~5 connections open, more than internal RAM holds. Safe
  // because requests never touch flash themselves: every flash write goes through on_flash_task, and a task with a
  // PSRAM stack mustn't do one.
  thread_cfg("http", 0, 5, 32768, true);
  static rb::HttpServer server(kPort, h);
  link.log("lawnbreak: serving on port " + std::to_string(kPort));
  if (!server.serve()) link.log("lawnbreak: can't listen on port " + std::to_string(kPort));
}
