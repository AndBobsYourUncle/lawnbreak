// App/firmware compatibility (docs/versions.md), included by test_core.cpp.
//
// Released apps stay on phones for years, so firmware only ever adds. Two sets of saved files check that:
//   test/fixtures/app-<version>.tsv     every request that app version sends (recorded by the app's own code:
//                                       LB_RECORD_APP=<version> swift test --filter AppRequestsTests, in ios/LawnbreakKit).
//                                       Replayed here against today's firmware: each must still be understood.
//   test/fixtures/firmware-<version>/   this firmware's replies, saved at each release with
//                                       LB_SAVE_FIXTURES=test/fixtures/firmware-<version> build/test_core
//                                       (tools/release-firmware.py does it). The app's tests decode every set.
#include <dirent.h>
#include <map>
#include <sstream>
#include "../core/jsonv.hpp"
#include <fstream>
#include <sys/stat.h>

static void test_compatibility() {
  // kept until the program ends: a replayed claim or unclaim leaves the module watching the dial on its own thread
  SimLink& sim = *new SimLink;
  Controller& ctl = *new Controller(sim);
  static std::string store;
  static int64_t now = 1795650000;
  Api& a = *new Api(ctl, [] { return std::string("name\tCabin\n11\tBack lawn\n"); }, [](const std::string& s) { store = s; }, "<html>", "lb-fixture");
  a.set_clock([] { return now; });
  a.set_version("0.0.0+fixture");
  a.set_local_name("lawnbreak-fixture.local");
  a.set_updater([](const std::string&, std::string&, std::string& err) { err = "not in tests"; return false; });
  a.set_release_source("rel.example", "/release.json");
  a.set_weather_fetch([](const std::string& host, const std::string&, std::string& body, std::string& err) {
    if (host != "rel.example") { err = "offline"; return false; }
    body = "{\"version\":\"9.9.9+abc1234\",\"url\":\"https://media.example/lawnbreak.bin\",\"size\":1900000,\"sha256\":\"" +
           std::string(64, '0') + "\",\"notes\":\"A release for the tests\",\"page\":\"https://github.com/example/releases\"}";
    return true;
  });
  Api::WifiHooks wifi;
  wifi.status = [] { return std::string("{\"joined\":true,\"ssid\":\"Home\",\"ip\":\"192.168.1.20\",\"own\":\"\",\"rssi\":-55}"); };
  wifi.scan = [] { return std::string("[{\"ssid\":\"Home\",\"rssi\":-55,\"secure\":true},{\"ssid\":\"Cafe\",\"rssi\":-80,\"secure\":false}]"); };
  wifi.join = [](const std::string&, const std::string&, std::string& err) { err = "not in tests"; return false; };
  a.set_wifi(wifi);
  std::thread th([&] { ctl.run(); });

  // claimed by an owner, with programs read and a little going on, so the replies have something in them
  Phone owner;
  auto as_owner = [&](const std::string& m, const std::string& path, const std::string& body) {
    now++;   // a fresh timestamp: the same signature twice is refused as a replay
    return a.handle(m, path, body, owner.sign(m, path, body, now));
  };
  CHECK(wait_for([&] { return ctl.status().connected; }), "compat: connects");
  a.handle("POST", "/api/claim", "{\"key\":\"" + owner.key() + "\",\"name\":\"Owner\"}");
  sim.dial_off = true;
  wait_for([&] { return a.handle("GET", "/api/claim", "").body.find("turn_back") != std::string::npos; }, 5000);
  sim.dial_off = false;
  CHECK(wait_for([&] { return a.handle("GET", "/api/claim", "").body.find("\"claimed\":true") != std::string::npos; }, 5000), "compat: claimed");
  CHECK(wait_for([&] { return ctl.status().programs.size() == 4; }), "compat: programs read");
  as_owner("POST", "/api/update/check", "");
  as_owner("POST", "/api/invites", "{\"role\":\"operator\",\"zones\":\"1,2\",\"access_days\":30,\"label\":\"Gardener\"}");
  as_owner("POST", "/api/dry", "{\"label\":\"Party\",\"start\":" + std::to_string(now + 86400) + ",\"end\":" + std::to_string(now + 90000) +
                                   ",\"before_s\":43200,\"after_s\":3600,\"zones\":\"\"}");
  as_owner("POST", "/api/zones/11/run", "{\"minutes\":1}");

  as_owner("PUT", "/api/smart", "{\"zones\":[{\"zone\":1,\"group\":\"Back lawn\",\"heads\":\"rotor\",\"rate_in_hr\":0.5,\"plant\":\"tall_fescue\","
                                "\"soil\":\"sand\",\"sun\":\"full\"}]}");
  as_owner("PUT", "/api/feeding", "{\"group\":\"Back lawn\",\"area_sqft\":2000,\"bag\":{\"n\":16,\"p\":0,\"k\":8,\"slow\":50}}");
  as_owner("POST", "/api/feeding/fed", "{\"group\":\"Back lawn\",\"lb\":9.5}");
  as_owner("POST", "/api/mowing/mowed", "{\"group\":\"Back lawn\",\"cut\":\"third\"}");
  as_owner("POST", "/api/valves", "{\"zones\":[1],\"lat\":37.4,\"lon\":-122.1,\"accuracy_m\":4,\"source\":\"survey\",\"point\":\"V1\",\"note\":\"By the gate\"}");

  // this firmware's replies
  const std::vector<std::pair<std::string, std::string>> gets = {
      {"info", "/api/info"}, {"status", "/api/status"}, {"programs", "/api/programs"}, {"wifi", "/api/wifi"},
      {"wifi-scan", "/api/wifi/scan"}, {"relay", "/api/relay"}, {"alerts", "/api/alerts"}, {"mqtt", "/api/mqtt"},
      {"calendar", "/api/calendar"}, {"rules", "/api/rules"}, {"weather", "/api/weather"}, {"history", "/api/history/7"},
      {"claim", "/api/claim"}, {"whoami", "/api/whoami"}, {"grants", "/api/grants"}, {"clock", "/api/clock"},
      {"dry", "/api/dry"}, {"web", "/api/web"}, {"activity", "/api/activity"}, {"update", "/api/update"},
      {"smart", "/api/smart"}, {"feeding", "/api/feeding"}, {"mowing", "/api/mowing"}, {"valves", "/api/valves"}};
  std::map<std::string, std::string> replies;
  for (auto& [name, path] : gets) {
    Response r = as_owner("GET", path, "");
    CHECK(r.status == 200, ("compat: " + path + " (" + std::to_string(r.status) + ")").c_str());
    replies[name] = r.body;
  }
  if (const char* dir = getenv("LB_SAVE_FIXTURES")) {   // at a release
    mkdir(dir, 0755);
    for (auto& [name, body] : replies) std::ofstream(std::string(dir) + "/" + name + ".json") << body << "\n";
    std::printf("saved replies to %s\n", dir);
  }

  // every field a released firmware sent is still sent, as the same kind of value: apps already out read them
  // (a new field is fine; a missing one, or a number turned into text, can stop an app reading the whole reply)
  std::function<void(const json::Value&, const json::Value&, const std::string&, std::vector<std::string>&)> same;
  same = [&](const json::Value& was, const json::Value& now_v, const std::string& at, std::vector<std::string>& out) {
    if (was.type == json::Value::Null || now_v.type == json::Value::Null) return;   // optional either way
    if (was.type != now_v.type) { out.push_back(at + " changed kind"); return; }
    if (was.type == json::Value::Object) {
      for (auto& [k, v] : was.obj) {
        const json::Value* n = now_v.get(k);
        if (!n) out.push_back(at + "." + k + " missing");
        else same(v, *n, at + "." + k, out);
      }
    } else if (was.type == json::Value::Array && !was.arr.empty() && !now_v.arr.empty()) {
      same(was.arr[0], now_v.arr[0], at + "[0]", out);
    }
  };
  if (DIR* d = opendir("test/fixtures")) {
    std::vector<std::string> sets;
    while (dirent* e = readdir(d)) {
      std::string n = e->d_name;
      if (n.rfind("firmware-", 0) == 0) sets.push_back(n);
    }
    closedir(d);
    for (auto& set : sets) {
      for (auto& [name, body] : replies) {
        std::ifstream in("test/fixtures/" + set + "/" + name + ".json");
        if (!in) continue;   // an endpoint newer than that release
        std::ostringstream o;
        o << in.rdbuf();
        json::Value was, cur;
        bool parsed = json::Parser(o.str()).parse(was) && json::Parser(body).parse(cur);
        std::vector<std::string> diffs;
        if (parsed) same(was, cur, name, diffs);
        std::string all;
        for (auto& x : diffs) all += " " + x;
        CHECK(parsed && diffs.empty(), (set + ": " + name + " still has every field" + all).c_str());
      }
    }
  }

  // replay every released app's requests: each must still be understood. A request this firmware no longer
  // knows (405, or the router's own "not found") or a body it now refuses (400) would break that app.
  if (DIR* d = opendir("test/fixtures")) {
    std::vector<std::string> files;
    while (dirent* e = readdir(d)) {
      std::string n = e->d_name;
      if (n.rfind("app-", 0) == 0 && n.size() > 4 && n.substr(n.size() - 4) == ".tsv") files.push_back(n);
    }
    closedir(d);
    std::sort(files.begin(), files.end());
    for (auto& f : files) {
      std::ifstream in("test/fixtures/" + f);
      std::string line;
      int n = 0;
      while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        // method \t path \t flags \t body
        std::vector<std::string> col;
        size_t s = 0;
        for (int i = 0; i < 3; i++) {
          size_t t = line.find('\t', s);
          col.push_back(line.substr(s, t - s));
          s = t == std::string::npos ? line.size() : t + 1;
        }
        col.push_back(line.substr(s));
        // a photo isn't text, so the file only says there was one
        Response r = as_owner(col[0], col[1], col[2] == "photo" ? std::string("\xFF\xD8\xFF\xE0") : col[3]);
        bool unknown = r.status == 405 || (r.status == 404 && r.body.find("\"error\":\"not found\"") != std::string::npos);
        bool refused = r.status == 400 && col[2].find("may-refuse") == std::string::npos;
        CHECK(!unknown && !refused, (f + ": " + col[0] + " " + col[1] + " still understood (" + std::to_string(r.status) + " " + r.body.substr(0, 120) + ")").c_str());
        n++;
      }
      CHECK(n > 0, (f + ": has requests").c_str());
    }
  }
  std::this_thread::sleep_for(std::chrono::milliseconds(500));   // work replies started on their own threads (Wi-Fi, install)
  ctl.stop();
  th.join();
}
