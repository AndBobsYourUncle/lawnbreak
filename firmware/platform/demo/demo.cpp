// The app's built-in demo controllers (include/lawnbreak_demo.h): a home garden and, for a demo fleet, two more
// properties. Each is the whole module, as on the Pi, against test/sim_link.hpp's simulated ESP-Me3, listening on
// 127.0.0.1 only, with made-up weather (pretend_weather.hpp). The first start names the garden and its zones (with flow
// rates) and writes its two programs; later ones put back what was left. Every start fills a month of history, so every
// screen has something real to show.
#include "include/lawnbreak_demo.h"

#include <cstdio>
#include <ctime>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <sstream>
#include <thread>
#include <vector>

#include "../../core/api.hpp"
#include "../../core/jsonv.hpp"
#include "../../net/http_server.hpp"
#include "../../test/sim_link.hpp"
#include "pretend_weather.hpp"

namespace {
constexpr int kPort = 47380;   // the first one's; the others follow
const char* kPage = "<!doctype html><title>Lawnbreak demo</title><p>The Lawnbreak app's demo controller.";

struct Zone { const char *name, *kind, *lpm; int secs; };   // rotors on the lawns, drip on the beds: water use in History
struct Plan { const char *letter, *name, *days, *start; std::vector<int> zones; const char* tag; };
// `smart`: the PUT /api/smart that groups its lawns, and `groups` the ones its program A then waters by the weather.
// `places`: PUT or POST bodies for its map, the controller's first (made-up spots on open grass, matching the app's sample survey).
struct Property { const char *id, *name; std::vector<Zone> zones; std::vector<Plan> plans; const char *smart, *groups; std::vector<const char*> places; };
const char* kMWF = "[false,true,false,true,false,true,false]";
const char* kTTS = "[false,false,true,false,true,false,true]";

const std::vector<Property>& properties() {
  static const std::vector<Property> all = {
      {"demo", "Demo garden",
       {{"Front lawn", "lawn", "38", 900}, {"Back lawn", "lawn", "30", 600}, {"Side strip", "lawn", "15", 600}, {"Parkway", "lawn", "19", 600},
        {"Flower beds", "beds", "8", 1200}, {"Veggie patch", "beds", "6", 600}},
       {{"A", "Lawns", kMWF, "06:00", {1, 2, 3, 4}, ""}, {"B", "Beds and veggies", kMWF, "06:45", {5, 6}, ""}},
       "", "",
       {R"({"lat":35.352800,"lon":-119.108300,"source":"phone","accuracy_m":4,"note":"Garage, left of the door"})",
        R"({"zones":[1,4],"lat":35.352920,"lon":-119.108180,"source":"phone","accuracy_m":4,"note":"2 ft left of the front walk"})",
        R"({"zones":[2,3],"lat":35.352660,"lon":-119.108420,"source":"map","note":"Behind the hose bib"})"}},
      {"demo-2", "Oak Street office",
       {{"Entrance lawn", "lawn", "42", 720}, {"Street lawn", "lawn", "40", 720}, {"Parking islands", "beds", "12", 900}, {"Hedges", "beds", "10", 900},
        {"Courtyard trees", "trees", "9", 1500}},
       {{"A", "Lawns", kTTS, "04:30", {1, 2}, ""}, {"B", "Beds and trees", kMWF, "04:50", {3, 4, 5}, "Beds and trees"}},
       "", "",
       {R"({"lat":35.353200,"lon":-119.101200,"source":"map","note":"Mechanical room, ground floor"})"}},
      {"demo-3", "Hillcrest entrance",
       {{"Main gate lawn", "lawn", "45", 900}, {"North slope", "lawn", "40", 600}, {"South slope", "lawn", "40", 600}, {"Median", "lawn", "28", 600},
        {"Playground", "lawn", "36", 720}, {"Gate flowers", "beds", "8", 900}, {"Path shrubs", "beds", "11", 1200}, {"Street trees", "trees", "9", 1500}},
       {{"A", "Lawns", kMWF, "03:30", {1, 2, 3, 4, 5}, ""}, {"B", "Beds and trees", kMWF, "04:45", {6, 7, 8}, "Beds and trees"}},
       R"({"zones":[
         {"zone":1,"group":"Gate lawn","plant":"tall_fescue","soil":"loam","sun":"full","heads":"spray","rate_in_hr":1.5,"deficit_in":0.7},
         {"zone":4,"group":"Gate lawn","plant":"tall_fescue","soil":"loam","sun":"full","heads":"spray","rate_in_hr":1.5,"deficit_in":0.7},
         {"zone":5,"group":"Gate lawn","plant":"tall_fescue","soil":"loam","sun":"part","heads":"spray","rate_in_hr":1.5,"deficit_in":0.7},
         {"zone":2,"group":"The slopes","plant":"tall_fescue","soil":"loam","sun":"part","heads":"rotary","rate_in_hr":0.6,"slope":12,"deficit_in":0.65},
         {"zone":3,"group":"The slopes","plant":"tall_fescue","soil":"loam","sun":"full","heads":"rotary","rate_in_hr":0.6,"slope":18,"deficit_in":0.65}]})",
       "\"Gate lawn\",\"The slopes\"",
       {R"({"lat":35.349200,"lon":-119.099400,"source":"map","note":"Gray box behind the gate"})"}},
  };
  return all;
}

// A running one. Made once and never freed: its threads last as long as the app.
struct Garden {
  const Property& p;
  const int port;
  const std::string path;
  std::mutex mu;
  std::string state, hist;
  bool fresh = false;
  rb::SimLink sim;
  rb::Controller ctl{sim};
  rb::Api api;
  rb::HttpServer server;

  static std::string slurp(const std::string& f) { std::stringstream ss; ss << std::ifstream(f, std::ios::binary).rdbuf(); return ss.str(); }

  Garden(const Property& prop, int prt, const std::string& file)
      : p(prop), port(prt), path(file), state(slurp(file)),
        api(ctl, [this] { std::lock_guard<std::mutex> g(mu); return first(); },
            [this](const std::string& s) { std::lock_guard<std::mutex> g(mu); state = s; std::ofstream(path) << s; }, kPage, prop.id),
        server(prt, handlers(), true) {}

  std::string first() {   // called with mu held: its settings, or just its name on the first start
    if (state.empty()) fresh = true, state = std::string("name\t") + p.name + "\n";
    return state;
  }

  rb::HttpServer::Handlers handlers() {
    rb::HttpServer::Handlers h;
    h.request = [this](const std::string& m, const std::string& q, const std::string& b, const std::map<std::string, std::string>& hd) {
      return api.handle(m, q, b, hd);
    };
    h.authorize_events = [this](const std::string& q, const std::map<std::string, std::string>& hd) { return api.authorize_events(q, hd); };
    h.snapshot = [this] { return api.status_json(); };
    h.wait_change = [this](uint64_t seen, int ms) { return ctl.wait_change(seen, ms); };
    return h;
  }

  // A month of its own programs, and a few runs from the app.
  std::string month_of_history() const {
    std::string h;
    time_t now = time(nullptr);
    for (int d = 30; d >= 1; d--) {
      time_t day = now - d * 86400;
      struct tm lt;
      localtime_r(&day, &lt);
      for (const Plan& pl : p.plans) {
        bool on = std::string(pl.days) == kMWF ? lt.tm_wday == 1 || lt.tm_wday == 3 || lt.tm_wday == 5 : lt.tm_wday == 2 || lt.tm_wday == 4 || lt.tm_wday == 6;
        if (!on) continue;
        struct tm at = lt;
        at.tm_hour = atoi(pl.start); at.tm_min = atoi(pl.start + 3); at.tm_sec = 0;
        time_t t = mktime(&at);
        for (int z : pl.zones) {
          int s = p.zones[size_t(z - 1)].secs;
          h += std::to_string(t) + "\t" + std::to_string(s) + "\t" + std::to_string(z) + "\t" + pl.letter + "\tschedule\t\n";
          t += s;
        }
      }
      if (d % 6 == 2) {
        struct tm at = lt;
        at.tm_hour = 17; at.tm_min = 0; at.tm_sec = 0;
        h += std::to_string(mktime(&at)) + "\t300\t2\tmanual\tapp\t\n";
      }
    }
    return h;
  }

  void set_clock() {   // the controller's clock at local time now (the module keeps it in step after that)
    time_t t = time(nullptr);
    struct tm lt;
    localtime_r(&t, &lt);
    sim.clock_base = lt.tm_hour * 3600 + lt.tm_min * 60 + lt.tm_sec - int64_t(sim.now_ms() / 1000);   // its clock starts past 0 (was 17 min fast)
    sim.clock_day = lt.tm_mday; sim.clock_month = lt.tm_mon + 1; sim.clock_year = lt.tm_year + 1900;
  }

  void start() {
    set_clock();
    std::thread([this] { ctl.run(); }).detach();
    {   // valve box photos: files beside the settings, which outlive a run too
      auto file = [this](int n) { return path + ".valve" + std::to_string(n); };
      rb::Api::PhotoStore ps;
      ps.load = [file](int n) { return slurp(file(n)); };
      ps.save = [file](int n, const std::string& image) { std::ofstream f(file(n), std::ios::trunc | std::ios::binary); f << image; f.close(); return bool(f); };
      ps.remove = [file](int n) { std::remove(file(n).c_str()); };
      api.set_photo_store(ps);
    }
    hist = month_of_history();
    api.set_history_store([this] { return hist; }, [this](const std::string& line) { hist += line; });
    api.set_weather_fetch(pretend::fetch);
    api.start_history();
    api.start_order_keeper();
    // it answers once it's furnished, so nobody sees the simulated controller's own programs first
    std::thread([this] {
      furnish();   // the simulated wire runs fast for this, then at its real pace
      set_clock();
      sim.realtime = true;
      server.serve();
    }).detach();
  }

  int put(const std::string& q, const std::string& body, const char* method = "PUT") { return api.handle(method, q, body, {}).status; }

  // The programs as the controller has them, one line each: a real controller keeps them through a power cut, the
  // simulated one doesn't. Put back as they were, not through the API, which won't write a smart program.
  std::string programs_file() const { return path + ".programs"; }
  std::string programs_text() {
    std::ostringstream o;
    for (const rb::Program& q : ctl.status().programs) {
      o << q.seasonal_pct << ' ' << q.mode << ' ' << q.cycle_days;
      for (bool d : q.days) o << ' ' << int(d);
      for (int s : q.starts) o << ' ' << s;
      for (uint32_t s : q.run_s) o << ' ' << s;
      o << '\n';
    }
    return o.str();
  }
  bool restore_programs() {
    std::istringstream in(slurp(programs_file()));
    std::vector<rb::Program> want = ctl.status().programs;
    if (want.empty()) return false;
    for (rb::Program& q : want) {
      in >> q.seasonal_pct >> q.mode >> q.cycle_days;
      for (bool& d : q.days) in >> d;
      for (int& s : q.starts) in >> s;
      for (uint32_t& s : q.run_s) in >> s;
    }
    if (!in) return false;
    for (const rb::Program& q : want) {
      auto cmd = std::make_shared<rb::Command>();
      cmd->type = rb::CmdType::WriteProgram;
      cmd->prog = q;
      ctl.submit(cmd, 8000);
    }
    return true;
  }
  void keep_programs() {
    std::string had;
    for (;;) {
      std::string now = programs_text();
      if (!now.empty() && now != had) { std::ofstream(programs_file()) << now; had = now; }
      std::this_thread::sleep_for(std::chrono::seconds(2));
    }
  }

  // Once the module has the controller: on the first start, name things and write the programs as an owner would in the
  // app; after that, put the programs back as they were left.
  void furnish() {
    for (int i = 0; i < 300 && !ctl.status().connected; i++) std::this_thread::sleep_for(std::chrono::milliseconds(100));
    if (fresh) {
      for (size_t i = 0; i < p.zones.size(); i++) {
        const Zone& z = p.zones[i];
        std::string at = "/api/zones/" + std::to_string(i + 1);
        put(at, std::string("{\"name\":\"") + z.name + "\",\"kind\":\"" + z.kind + "\"}");
        put(at + "/flow", std::string("{\"lpm\":") + z.lpm + "}");
      }
      for (size_t z = p.zones.size() + 1; z <= 13; z++) put("/api/zones/" + std::to_string(z), "{\"hidden\":true}");
    }
    rb::json::Value w;   // a place for its pretend weather: somewhere this device's mornings are mornings
    if (rb::json::parse(api.handle("GET", "/api/weather", "", {}).body, w) && w.get("lat") && w.get("lat")->num == 0) {
      time_t t = time(nullptr);
      struct tm lt;
      localtime_r(&t, &lt);
      put("/api/weather", "{\"lat\":35.37,\"lon\":" + std::to_string((lt.tm_gmtoff - (lt.tm_isdst > 0 ? 3600 : 0)) / 240) + "}");
    }
    for (int i = 0; i < 300 && ctl.status().programs.empty(); i++) std::this_thread::sleep_for(std::chrono::milliseconds(100));   // read before written
    if (fresh || !restore_programs())
      for (const Plan& pl : p.plans) {
        std::string rt, at = std::string("/api/programs/") + pl.letter;
        for (int z = 1; z <= 13; z++) {
          int s = 0;
          for (int q : pl.zones) if (q == z) s = p.zones[size_t(z - 1)].secs;
          rt += std::string(z > 1 ? "," : "") + "{\"zone\":" + std::to_string(z) + ",\"seconds\":" + std::to_string(s) + "}";
        }
        std::string body = std::string("{\"seasonal_pct\":100,\"mode\":\"custom\",\"days\":") + pl.days + ",\"starts\":[\"" + pl.start + "\"],\"run_times\":[" + rt + "]}";
        for (int i = 0; i < 30 && put(at, body) != 200; i++) std::this_thread::sleep_for(std::chrono::seconds(1));
        put(at + "/meta", std::string("{\"name\":\"") + pl.name + "\"" + (*pl.tag ? std::string(",\"tag\":\"") + pl.tag + "\"" : "") + "}");
      }
    if (fresh)
      for (size_t i = 0; i < p.places.size(); i++) put(i ? "/api/valves" : "/api/valves/controller", p.places[i], i ? "POST" : "PUT");
    if (fresh && *p.smart) {
      put("/api/smart", p.smart);
      put("/api/programs/A/meta", std::string("{\"smart\":{\"on\":true,\"win_from\":120,\"win_to\":480,\"groups\":[") + p.groups + "]}}");
    }
    put("/api/smart/run", "", "POST");   // tonight's plan, now (a module forgets it over a restart); refused when no program is smart
    std::thread([this] { keep_programs(); }).detach();
    api.handle("GET", "/api/feeding", "", {});   // asks for the yard's year: learn it now, not at the next half minute
    api.feeding_tick();
    api.start_weather();
  }
};
}  // namespace

extern "C" int lawnbreak_demo_start(int which, const char* state_path) {
  static std::mutex mu;
  static std::map<int, Garden*> running;
  if (which < 0 || size_t(which) >= properties().size() || !state_path) return 0;
  std::lock_guard<std::mutex> g(mu);
  Garden*& it = running[which];
  if (!it) {
    it = new Garden(properties()[size_t(which)], kPort + which, state_path);
    it->start();
  }
  return it->port;
}
