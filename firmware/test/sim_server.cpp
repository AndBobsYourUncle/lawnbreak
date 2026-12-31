// The full module (API, HTTP server, web page) against the simulated controller, for testing the
// server and the clients without a Pi:   make sim && ./build/rbmod-sim [port] [id] [name]
// tools/sim-fleet.sh starts several, each advertised over Bonjour, as a test fleet.
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <thread>
#include <fcntl.h>
#include <unistd.h>

#include "../core/api.hpp"
#include "../net/relay_client.hpp"
#include "../net/http_server.hpp"
#include "../net/mqtt_client.hpp"
#include "../net/esphome_server.hpp"
#include "../core/auth.hpp"
#include "sim_link.hpp"

extern const char* kWebPage;

int main(int argc, char** argv) {
  static rb::SimLink sim;
  sim.realtime = true;   // the app and people use this one: real minutes, not test minutes
  // LB_SIM_TM2=1: a TM2-like controller (the handshake works, then it stays on the slow link), to try the probe
  if (getenv("LB_SIM_TM2")) sim.tm2 = true;
  static rb::Controller ctl(sim);
  std::thread([] { ctl.run(); }).detach();
  int port = argc > 1 ? atoi(argv[1]) : 8099;
  static std::string state = argc > 3 ? std::string("name\t") + argv[3] + "\n" : "";
  // LB_SIM_RELAY=ws://127.0.0.1:8799: start already dialling that relay (testing the relay link without claiming)
  if (const char* r = getenv("LB_SIM_RELAY")) state += std::string("relay\t") + r + "\tsimtoken" + "\n";
  std::string id = argc > 2 ? argv[2] : "sim-" + std::to_string(port);
  // LB_SIM_STATE=file: keep the settings there, and take on backups as the ESP32 does (by starting over)
  static const char* state_file = getenv("LB_SIM_STATE");
  auto slurp = [](const std::string& f) { std::ifstream in(f); std::stringstream s; s << in.rdbuf(); return s.str(); };
  if (state_file) { std::string had = slurp(state_file); if (!had.empty()) state = had; }
  id = rb::Api::saved_id(state, id);
  static rb::Api api(ctl, [] { return state; }, [](const std::string& s) { state = s; if (state_file) std::ofstream(state_file) << s; }, kWebPage, id);
  if (state_file) {
    static char** args = argv;
    api.set_restorer([](const std::string& s, const std::string& history, const std::string& activity, std::string&) {
      std::ofstream(state_file) << s;
      std::ofstream(std::string(state_file) + ".history") << history;
      std::ofstream(std::string(state_file) + ".activity") << activity;
      std::thread([] {
        std::this_thread::sleep_for(std::chrono::milliseconds(1500));
        for (int fd = 3; fd < 256; fd++) fcntl(fd, F_SETFD, FD_CLOEXEC);
        execv(args[0], args);
      }).detach();
      return true;
    });
  }
  {   // valve box photos, in memory
    static std::map<int, std::string> photos;
    static std::mutex photos_mu;
    rb::Api::PhotoStore ps;
    ps.load = [](int n) { std::lock_guard<std::mutex> g(photos_mu); return photos.count(n) ? photos[n] : std::string(); };
    ps.save = [](int n, const std::string& image) { std::lock_guard<std::mutex> g(photos_mu); photos[n] = image; return true; };
    ps.remove = [](int n) { std::lock_guard<std::mutex> g(photos_mu); photos.erase(n); };
    api.set_photo_store(ps);
  }
  // remote access: dial out to the owner's relay, if one is set (docs/relay.md)
  static rb::RelayClient relay(api, id, [] { return ctl.status().version; });
  api.on_relay_change([] { relay.restart(); });
  api.start_order_keeper();
  // LB_SIM_WIFI=1: pretend to be an ESP32 module that isn't on a network yet (its own "Lawnbreak-51AB" is up), to try
  // the page's Wi-Fi setup in a browser. Any network with password "right-password" joins; anything else fails.
  if (const char* late = getenv("LB_SIM_CLOCK_LATE")) {   // doesn't know the time for this many seconds, like a new ESP32 module
    int64_t knows = int64_t(time(nullptr)) + atoi(late);
    api.set_clock([knows] { int64_t t = time(nullptr); return t < knows ? int64_t(100) : t; });
  }
  if (getenv("LB_SIM_WIFI")) {
    static std::string sim_ssid;
    static bool sim_joined = false, sim_own = true;
    rb::Api::WifiHooks wh;
    wh.status = [] { return "{\"joined\":" + std::string(sim_joined ? "true" : "false") + ",\"ssid\":\"" + sim_ssid +
                               "\",\"rssi\":-58,\"ip\":\"" + std::string(sim_joined ? "192.168.1.77" : "192.168.4.1") +
                               "\",\"own\":\"Lawnbreak-51AB\",\"own_on\":" + (sim_own ? "true" : "false") + "}"; };
    wh.done = [] { sim_own = !sim_joined; };
    api.set_captive([] { return sim_own; });
    wh.scan = [] { return std::string("[{\"ssid\":\"Home Network\",\"rssi\":-52,\"secure\":true},{\"ssid\":\"Neighbours\",\"rssi\":-80,\"secure\":true},{\"ssid\":\"Cafe\",\"rssi\":-70,\"secure\":false}]"); };
    wh.join = [](const std::string& ss, const std::string& pw, std::string& err) {
      std::this_thread::sleep_for(std::chrono::seconds(3));
      if (pw != "right-password") { err = "the password looks wrong"; return false; }
      sim_ssid = ss; sim_joined = true; return true;
    };
    api.set_wifi(wh);
  }
  // LB_SIM_UPDATE=1: pretend to take updates over Wi-Fi as the ESP32 does, checking the image the same way
  // (the app description after the image and segment headers: the magic word and the project name), then just
  // reporting its version instead of restarting.
  if (getenv("LB_SIM_UPDATE")) {
    api.set_version("0.0.9+sim");
    api.set_updater([](const std::string& img, std::string& v, std::string& err) {
      const size_t off = 24 + 8;
      if (img.size() < off + 80 || static_cast<unsigned char>(img[off]) != 0x32 || static_cast<unsigned char>(img[off + 3]) != 0xab ||
          img.compare(off + 48, 9, "lawnbreak") != 0) { err = "that's not Lawnbreak module firmware"; return false; }
      v = img.substr(off + 16, img.find('\0', off + 16) - off - 16);
      api.set_version(v);
      return true;
    });
  }
  // LB_SIM_HISTORY=1: a month of believable history (A on Mon/Wed/Fri/Sat at 7:00, some app and panel runs),
  // so the History screen has something to show. Demo data, simulators only.
  static std::string hist = state_file ? slurp(std::string(state_file) + ".history") : "";
  if (getenv("LB_SIM_HISTORY")) {
    time_t now = time(nullptr);
    for (int d = 30; d >= 1; d--) {
      time_t day = now - d * 86400;
      struct tm lt;
      localtime_r(&day, &lt);
      lt.tm_hour = 7; lt.tm_min = 0; lt.tm_sec = 0;
      time_t t = mktime(&lt);
      int wd = lt.tm_wday;
      if (wd == 1 || wd == 3 || wd == 5 || wd == 6) {
        int z[4] = {10, 11, 12, 13}, m[4] = {15, 10, 10, 10};
        for (int i = 0; i < 4; i++) { hist += std::to_string(t) + "\t" + std::to_string(m[i] * 60) + "\t" + std::to_string(z[i]) + "\tA\tschedule\t\n"; t += m[i] * 60; }
      }
      if (d % 6 == 2) hist += std::to_string(t + 11 * 3600) + "\t300\t3\tmanual\tapp\tNick\n";
      if (d % 9 == 4) hist += std::to_string(t + 9 * 3600) + "\t600\t8\tmanual\tcontroller\t\n";
    }
  }
  api.set_history_store([] { return hist; }, [](const std::string& line) { hist += line; });
  api.start_history();
  // The Mac sim has no OpenSSL build: fetch the weather with curl instead.
  api.set_weather_fetch([](const std::string& host, const std::string& path, std::string& body, std::string& err) {
    std::string cmd = "curl -sf --max-time 15 -A 'lawnbreak-module/0.1 (+https://lawnbreak.com)' '" +
                      std::string(host.rfind("127.0.0.1", 0) == 0 ? "http://" : "https://") + host + path + "'";
    FILE* f = popen(cmd.c_str(), "r");
    if (!f) { err = "can't run curl"; return false; }
    char buf[4096];
    size_t n;
    body.clear();
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) body.append(buf, n);
    if (pclose(f) != 0 || body.empty()) { err = "curl couldn't reach " + host; return false; }
    return true;
  });
  api.start_weather();
  if (getenv("LB_SIM_UPDATE")) {   // and fetch published releases with curl too (core/api_release.cpp)
    api.set_download([](const std::string& host, const std::string& path, std::string& body, std::string& err) {
      // a local release server (127.0.0.1:port) for testing is plain http
      std::string cmd = "curl -sf --max-time 120 '" + std::string(host.rfind("127.0.0.1", 0) == 0 ? "http://" : "https://") + host + path + "'";
      FILE* f = popen(cmd.c_str(), "r");
      if (!f) { err = "can't run curl"; return false; }
      char buf[65536];
      size_t n;
      body.clear();
      while ((n = fread(buf, 1, sizeof buf, f)) > 0) body.append(buf, n);
      if (pclose(f) != 0 || body.empty()) { err = "curl couldn't download from " + host; return false; }
      return true;
    });
    // LB_SIM_RELEASE=host/path/to/release.json: another release file
    if (const char* rel = getenv("LB_SIM_RELEASE")) {
      std::string r = rel;
      api.set_release_source(r.substr(0, r.find('/')), r.substr(r.find('/')));
    }
  }
  api.start_alerts();   // no sender on the Mac sim: alerts queue and show in the app, nothing leaves
  static rb::MqttClient mqtt(api, id, [] { return ctl.status().version; });   // Home Assistant (plain MQTT here)
  api.on_mqtt_change([] { mqtt.restart(); });
  mqtt.start();
  relay.start();
  // LB_SIM_ESPHOME=6053: Home Assistant's ESPHome integration on that port (a made-up MAC from the id)
  if (const char* ep = getenv("LB_SIM_ESPHOME")) {
    std::string h = rb::sha256(id), mac;
    static const char* hx = "0123456789abcdef";
    for (int i = 0; i < 6; i++) { uint8_t b = uint8_t(h[size_t(i)]); if (!i) b = uint8_t((b & 0xfe) | 0x02); mac += hx[b >> 4]; mac += hx[b & 15]; }
    static rb::EsphomeServer esph(api, id, mac, [] { return ctl.status().version; }, port, atoi(ep));
    api.on_esphome_change([] { esph.restart(); });
    esph.start();
  }
  rb::HttpServer::Handlers h;
  h.request = [](const std::string& m, const std::string& p, const std::string& b, const std::map<std::string, std::string>& hd) {
    // simulator only: turn the dial, for testing a claim (POST /sim/dial {"off": true})
    if (m == "POST" && p == "/sim/dial") {
      sim.dial_off = b.find("true") != std::string::npos;
      return rb::Response{200, "application/json", "{\"ok\":true}"};
    }
    return api.handle(m, p, b, hd);
  };
  h.authorize_events = [](const std::string& p, const std::map<std::string, std::string>& hd) { return api.authorize_events(p, hd); };
  h.snapshot = [] { return api.status_json(); };
  h.wait_change = [](uint64_t seen, int ms) { return ctl.wait_change(seen, ms); };
  {   // like the Pi: this Mac's Bonjour name and the sim's port
    char hn[256] = {0};
    if (gethostname(hn, sizeof hn - 1) == 0 && hn[0]) {
      std::string n = hn;
      if (n.size() < 6 || n.compare(n.size() - 6, 6, ".local") != 0) n += ".local";
      api.set_local_name(n + ":" + std::to_string(port));
    }
  }
  rb::HttpServer server(port, h);
  return server.serve() ? 0 : 1;
}
