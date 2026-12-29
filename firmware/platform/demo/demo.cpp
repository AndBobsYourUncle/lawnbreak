// The app's built-in demo controller (include/lawnbreak_demo.h): the whole module, as on the Pi, against
// test/sim_link.hpp's simulated ESP-Me3, listening on 127.0.0.1 only. The first start names the garden and its
// zones (with flow rates); every start writes the two programs (the simulated controller forgets them when the
// app stops) and fills a month of history, so every screen has something real to show.
#include "include/lawnbreak_demo.h"

#include <cstdio>
#include <ctime>
#include <fstream>
#include <mutex>
#include <sstream>
#include <thread>

#include "../../core/api.hpp"
#include "../../net/http_server.hpp"
#include "../../test/sim_link.hpp"

namespace {
constexpr int kPort = 47380;
const char* kPage = "<!doctype html><title>Lawnbreak demo</title><p>The Lawnbreak app's demo controller.";

std::string g_path;
std::mutex g_mu;
std::string g_state, g_hist;

void save_state(const std::string& s) {
  std::lock_guard<std::mutex> g(g_mu);
  g_state = s;
  std::ofstream(g_path) << s;
}

std::string month_of_history() {
  std::string h;
  time_t now = time(nullptr);
  const int z[4] = {1, 2, 3, 4}, m[4] = {15, 10, 10, 10};
  for (int d = 30; d >= 1; d--) {
    time_t day = now - d * 86400;
    struct tm lt;
    localtime_r(&day, &lt);
    lt.tm_hour = 6; lt.tm_min = 0; lt.tm_sec = 0;
    time_t t = mktime(&lt);
    if (lt.tm_wday == 1 || lt.tm_wday == 3 || lt.tm_wday == 5) {
      for (int i = 0; i < 4; i++) { h += std::to_string(t) + "\t" + std::to_string(m[i] * 60) + "\t" + std::to_string(z[i]) + "\tA\tschedule\t\n"; t += m[i] * 60; }
      h += std::to_string(t) + "\t1200\t5\tB\tschedule\t\n";
    }
    if (d % 6 == 2) h += std::to_string(t + 11 * 3600) + "\t300\t2\tmanual\tapp\t\n";
  }
  return h;
}
}  // namespace

extern "C" int lawnbreak_demo_start(const char* state_path) {
  static int port = -1;
  static std::once_flag once;
  std::call_once(once, [&] {
    g_path = state_path ? state_path : "";
    { std::stringstream ss; ss << std::ifstream(g_path).rdbuf(); g_state = ss.str(); }
    bool fresh = g_state.empty();
    if (fresh) g_state = "name\tDemo garden\n";

    static rb::SimLink sim;
    sim.realtime = true;
    {   // the controller's clock at local time now (the module keeps it in step after that)
      time_t t = time(nullptr);
      struct tm lt;
      localtime_r(&t, &lt);
      sim.clock_base = lt.tm_hour * 3600 + lt.tm_min * 60 + lt.tm_sec - int64_t(sim.now_ms() / 1000);   // its clock starts past 0 (was 17 min fast)
      sim.clock_day = lt.tm_mday; sim.clock_month = lt.tm_mon + 1; sim.clock_year = lt.tm_year + 1900;
    }
    static rb::Controller ctl(sim);
    std::thread([] { ctl.run(); }).detach();
    static rb::Api api(ctl, [] { std::lock_guard<std::mutex> g(g_mu); return g_state; }, save_state, kPage, "demo");
    {   // valve box photos: files beside the settings, which outlive a run too
      auto file = [](int n) { return g_path + ".valve" + std::to_string(n); };
      rb::Api::PhotoStore ps;
      ps.load = [file](int n) { std::stringstream ss; ss << std::ifstream(file(n), std::ios::binary).rdbuf(); return ss.str(); };
      ps.save = [file](int n, const std::string& image) { std::ofstream f(file(n), std::ios::trunc | std::ios::binary); f << image; f.close(); return bool(f); };
      ps.remove = [file](int n) { std::remove(file(n).c_str()); };
      api.set_photo_store(ps);
    }
    g_hist = month_of_history();
    api.set_history_store([] { return g_hist; }, [](const std::string& line) { g_hist += line; });
    api.start_history();
    api.start_order_keeper();

    rb::HttpServer::Handlers h;
    h.request = [](const std::string& m, const std::string& p, const std::string& b, const std::map<std::string, std::string>& hd) {
      return api.handle(m, p, b, hd);
    };
    h.authorize_events = [](const std::string& p, const std::map<std::string, std::string>& hd) { return api.authorize_events(p, hd); };
    h.snapshot = [] { return api.status_json(); };
    h.wait_change = [](uint64_t seen, int ms) { return ctl.wait_change(seen, ms); };
    static rb::HttpServer server(kPort, h, true);
    std::thread([] { server.serve(); }).detach();
    port = kPort;

    // once the module has the controller: on the first start, name things as an owner would in the app (the module
    // saves that); on every start, write the two programs, since the simulated controller forgets them when it stops
    std::thread([fresh] {
      for (int i = 0; i < 300 && !ctl.status().connected; i++) std::this_thread::sleep_for(std::chrono::milliseconds(100));
      std::map<std::string, std::string> none;
      if (fresh) {
        const char* zones[][2] = {{"1", "Front lawn"}, {"2", "Back lawn"}, {"3", "Side strip"}, {"4", "Parkway"},
                                  {"5", "Flower beds"}, {"6", "Veggie patch"}};
        const char* kinds[] = {"lawn", "lawn", "lawn", "lawn", "beds", "beds"};
        for (int i = 0; i < 6; i++)
          api.handle("PUT", std::string("/api/zones/") + zones[i][0], std::string("{\"name\":\"") + zones[i][1] + "\",\"kind\":\"" + kinds[i] + "\"}", none);
        for (int z = 7; z <= 13; z++) api.handle("PUT", "/api/zones/" + std::to_string(z), "{\"hidden\":true}", none);
        const char* lpm[] = {"38", "30", "15", "19", "8", "6"};   // rotors on the lawns, drip on the beds: water use in History
        for (int i = 0; i < 6; i++) api.handle("PUT", std::string("/api/zones/") + zones[i][0] + "/flow", std::string("{\"lpm\":") + lpm[i] + "}", none);
      }
      // a program write needs the programs read first; try until it takes
      auto program = [&](const char* letter, const char* days, const char* start, std::map<int, int> secs, const char* name) {
        std::string rt;
        for (int z = 1; z <= 13; z++) rt += std::string(z > 1 ? "," : "") + "{\"zone\":" + std::to_string(z) + ",\"seconds\":" + std::to_string(secs[z]) + "}";
        std::string body = std::string("{\"seasonal_pct\":100,\"mode\":\"custom\",\"days\":") + days + ",\"starts\":[\"" + start + "\"],\"run_times\":[" + rt + "]}";
        for (int i = 0; i < 30 && api.handle("PUT", std::string("/api/programs/") + letter, body, none).status != 200; i++)
          std::this_thread::sleep_for(std::chrono::seconds(1));
        api.handle("PUT", std::string("/api/programs/") + letter + "/meta", std::string("{\"name\":\"") + name + "\"}", none);
      };
      const char* mwf = "[false,true,false,true,false,true,false]";
      program("A", mwf, "06:00", {{1, 900}, {2, 600}, {3, 600}, {4, 600}}, "Lawns");
      program("B", mwf, "06:45", {{5, 1200}, {6, 600}}, "Beds and veggies");
    }).detach();
  });
  return port;
}
