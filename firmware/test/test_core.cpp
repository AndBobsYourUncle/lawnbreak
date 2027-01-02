// Host tests for the portable core: framing, T(), Manchester encode/decode, and the controller + API
// against the simulated ME3.   make test
#include <functional>
#include <cmath>
#include <cstdio>
#include <thread>

#include "../core/captive.hpp"
#include "../core/led.hpp"
#include "../core/ble_setup.hpp"
#include "../core/api.hpp"
#include "../core/limits.hpp"
#include "../core/auth.hpp"
#include "../core/seal.hpp"
#include "../core/crypto.hpp"
#include "../core/tunnel.hpp"
#include "../core/json.hpp"
#include "../core/mqtt.hpp"
#include "../core/esphome.hpp"
extern "C" {
#include "../third_party/micro-ecc/uECC.h"
}
#include <random>
#include "../core/controller.hpp"
#include "../core/manchester.hpp"
#include "../core/proto.hpp"
#include "sim_link.hpp"

using namespace rb;

static int fails = 0, checks = 0;
#define CHECK(cond, what)                                              \
  do {                                                                 \
    checks++;                                                          \
    if (!(cond)) { fails++; printf("FAIL %s  (%s:%d)\n", what, __FILE__, __LINE__); } \
  } while (0)

static bool wait_for(const std::function<bool()>& f, int ms = 3000) {
  for (int i = 0; i < ms / 10; i++) {
    if (f()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  return f();
}


// A phone, for access tests: a P-256 key, and signed requests exactly as the iOS app makes them.
static int test_rng(uint8_t* dest, unsigned size) {
  static std::random_device rd;
  for (unsigned i = 0; i < size; i++) dest[i] = uint8_t(rd());
  return 1;
}
struct Phone {
  uint8_t priv[32], pub[64];
  Phone() { uECC_set_rng(test_rng); uECC_make_key(pub, priv, uECC_secp256r1()); }
  std::string key() const { return rb::to_hex(std::string(reinterpret_cast<const char*>(pub), 64)); }
  std::string id() const { return key().substr(0, 16); }
  std::map<std::string, std::string> sign(const std::string& m, const std::string& path, const std::string& body, int64_t t) const {
    std::string ts = std::to_string(t);
    std::string h = rb::sha256(m + "\n" + path + "\n" + ts + "\n" + rb::to_hex(rb::sha256(body)));
    uint8_t sig[64];
    uECC_sign(priv, reinterpret_cast<const uint8_t*>(h.data()), 32, sig, uECC_secp256r1());
    return {{"x-lb-key", id()}, {"x-lb-time", ts}, {"x-lb-sig", rb::to_hex(std::string(reinterpret_cast<const char*>(sig), 64))}};
  }
};

// Reference values from tools/tap/rbproto.py and the live session of 2026-11-25.
static void test_proto() {
  CHECK(hex(build_uart({0x02})) == "1C 01 00 02 65 1D", "uart frame 02");
  CHECK(hex(build_uart({0x4B, 0x00, 0x0B, 0x01})) == "1C 04 00 4B 00 0B 01 25 1D", "uart frame 4B");
  CHECK(hex(build_uart({0x1C, 0x1B, 0x1D})) == "1C 03 00 1B 01 1B 02 1B 03 6D 1D", "uart escaping");
  CHECK(hex(build_tm2({0x06, 0xDE, 0xAD, 0xBE, 0xEF})) == "F5 F5 1C 05 06 DE AD BE EF 43 1D", "tm2 frame");
  CHECK(T(0x0B4C6064u) == 0x8C0C9869u, "T(A) matches the controller's live answer");
  CHECK(T(0x72D1501Au) == 0x2A03444Au, "T(B) matches what the controller accepted");
  UartReader rd;
  Bytes p;
  bool ok = false, got = false;
  for (uint8_t b : build_uart({0x1C, 0x1B, 0x1D})) got = rd.feed(b, p, ok) || got;
  CHECK(got && ok && p == (Bytes{0x1C, 0x1B, 0x1D}), "uart reader round trip with escapes");
  Bytes bad = build_uart({0x10});
  bad[3] ^= 1;
  got = false;
  rd.reset();
  for (uint8_t b : bad) got = rd.feed(b, p, ok) || got;
  CHECK(got && !ok, "uart reader rejects a bad crc");
  Bytes o = object_request({0x05, 0x0B, 0x01, 0x14, 0x00, 0x00, 0x01, 0x03});
  CHECK(hex(o) == "0C 20 00 01 00 08 05 00 00 00 00 0C 00 00 00 00 00 05 00 00 00 08 00 05 0B 01 14 00 00 01 03",
        "rain-delay object write matches the LNK2's bytes");
}

// Turn half-bits into line edges like a reply arriving through the opto: highs stretched by `bias`,
// and (like the ME3) the first half-bit at the idle level, which merges into the silence before it.
static std::vector<Edge> to_edges(const std::vector<uint8_t>& hb, double bias, double& t_end) {
  std::vector<Edge> e{{0, 0}};
  double t = 4000;
  int prev = 0;
  for (size_t i = 0; i < hb.size();) {
    size_t j = i;
    while (j < hb.size() && hb[j] == hb[i]) j++;
    double d = double(j - i) * kHalfUs + (hb[i] ? bias : -bias);
    if (hb[i] != prev) { e.push_back({t, hb[i]}); prev = hb[i]; }
    t += d;
    i = j;
  }
  if (prev != 0) e.push_back({t, 0});
  t_end = t + 5000;
  return e;
}

static void test_manchester() {
  std::vector<Bytes> sent = {{0x86, 0x8C, 0x0C, 0x98, 0x69, 0x72, 0xD1, 0x50, 0x1A}};
  for (double bias : {0.0, 8.0, -8.0, 25.0}) {
    double t_end;
    auto r = manchester_decode(to_edges(manchester_halfbits(sent), bias, t_end), t_end);
    char what[64];
    snprintf(what, sizeof what, "manchester round trip, opto bias %+.0f us", bias);
    CHECK(r == sent, what);
  }
  std::vector<Bytes> two = {{0x04, 0x04}, {0x04, 0x04}};
  double t_end;
  auto r = manchester_decode(to_edges(manchester_halfbits(two), 7, t_end), t_end);
  CHECK(r == two, "two frames in one burst");
  // the encoder's first half-bits: F5 = 1111 0101 -> 10 10 10 10 01 10 01 10
  auto hb = manchester_halfbits({{0x0D}});
  std::string head;
  for (int i = 0; i < 16; i++) head += char('0' + hb[i]);
  CHECK(head == "1010101001100110", "encoder: F5 preamble, 1 = (1,0), MSB first");
}

static void test_controller_and_api() {
  SimLink sim;
  Controller ctl(sim);
  std::string saved;
  Api api(ctl, [] { return std::string("name\tCabin\n11\tBack lawn\n"); }, [&](const std::string& s) { saved = s; }, "<html>", "lb-test01");
  std::thread th([&] { ctl.run(); });

  CHECK(wait_for([&] { return ctl.status().connected; }), "connects through the Manchester handshake");
  Status s = ctl.status();
  CHECK(sim.handshakes == 1, "exactly one handshake");
  CHECK(s.model == 9 && s.protocol == "2.12" && s.firmware == "3.11.1", "identity read");
  CHECK(s.zones.size() == 13 && s.zones.front() == 1 && s.zones.back() == 13, "13 zones from 03 00");
  CHECK(wait_for([&] { return ctl.status().date == "2026-11-25"; }), "date decoded");

  Response r = api.handle("POST", "/api/zones/11/run", "{\"minutes\": 2}");
  CHECK(r.status == 200 && r.body.find("\"ok\":true") != std::string::npos, "run zone 11 accepted");
  CHECK(wait_for([&] {
          Status t = ctl.status();
          return !t.active.empty() && t.active[0] == 11 && !t.queue.empty() && t.queue[0].zone == 11 &&
                 t.queue[0].remaining_s > 100;
        }),
        "zone 11 active with its countdown (page 0 read before page 1)");
  std::string js = api.status_json();
  CHECK(js.find("\"current\":{\"zone\":11,\"name\":\"Back lawn\",\"program\":\"manual\"") != std::string::npos,
        "status JSON names the running zone");
  r = api.handle("POST", "/api/zones/11/run", "{\"minutes\": 2}");
  CHECK(r.status == 409 && r.body.find("Back lawn is already watering") != std::string::npos, "a second run of the same zone is refused");

  r = api.handle("POST", "/api/stop", "");
  CHECK(r.status == 200, "stop accepted");
  CHECK(wait_for([&] { return ctl.status().active.empty(); }), "nothing running after stop");

  r = api.handle("PUT", "/api/rain-delay", "{\"days\":3}");
  CHECK(r.status == 200 && sim.rain_delay == 3, "rain delay written");
  CHECK(wait_for([&] { return ctl.status().rain_delay_days == 3; }), "rain delay read back");

  r = api.handle("POST", "/api/zones/20/run", "{\"minutes\":2}");
  CHECK(r.status == 409, "unknown zone refused");
  r = api.handle("POST", "/api/zones/3/run", "{}");
  CHECK(r.status == 400, "missing minutes is a 400");
  r = api.handle("POST", "/api/programs/A/run", "");
  CHECK(r.status == 200, "run program A");
  r = api.handle("PUT", "/api/zones/4", "{\"name\":\"Front\\tbeds\"}");
  CHECK(r.status == 200 && saved.find("4\tFront beds\n") != std::string::npos, "zone name saved (tab cleaned)");
  CHECK(saved.find("name\tCabin\n") == 0, "module name kept when a zone is renamed");
  {   // the relay token survives a restart: on (old and new saved forms), and off with its token kept
    Api on_old(ctl, [] { return std::string("relay\twss://a.example\tT1\n"); }, [](const std::string&) {}, "<html>", "lb-test01");
    CHECK(on_old.relay_url() == "wss://a.example" && on_old.relay_token() == "T1", "an older saved relay line still loads");
    std::string kept;
    Api off(ctl, [] { return std::string("relay\t\tT2\twss://b.example\n"); }, [&](const std::string& s) { kept = s; }, "<html>", "lb-test01");
    CHECK(off.relay_url().empty() && off.relay_token() == "T2", "remote access off, its token kept");
    off.handle("PUT", "/api/zones/4", "{\"name\":\"Front\"}");   // anything that saves
    CHECK(kept.find("relay\t\tT2\twss://b.example\n") != std::string::npos, "and saved again as it was");
    Api offered(ctl, [] { return std::string("relay\t\tT3\twss://c.example\nrelayoff\twss://c.example\n"); }, [](const std::string&) {}, "<html>", "lb-test01");
    CHECK(offered.handle("GET", "/api/relay", "").body.find("\"last\":\"wss://c.example\"") != std::string::npos, "the relay to turn back on survives a restart");
    Api older(ctl, [] { return std::string("relay\t\tT4\twss://d.example\n"); }, [](const std::string&) {}, "<html>", "lb-test01");
    CHECK(older.handle("GET", "/api/relay", "").body.find("\"last\":\"wss://d.example\"") != std::string::npos, "turned off on 0.1.0+c915336: its relay is offered");
    Api reset(ctl, [] { return std::string("relay\t\tT5\twss://e.example\nrelayoff\t\n"); }, [](const std::string&) {}, "<html>", "lb-test01");
    CHECK(reset.handle("GET", "/api/relay", "").body.find("\"last\":\"\"") != std::string::npos, "after an ownership reset: nothing offered, though the token is kept");
  }
  r = api.handle("PUT", "/api/zones/4", "{\"kind\":\"beds\"}");
  CHECK(r.status == 200 && r.body.find("\"zone\":4,\"name\":\"Front beds\",\"active\":false,\"kind\":\"beds\"") != std::string::npos &&
        saved.find("zkind\t4\tbeds\n") != std::string::npos, "zone kind set, name kept, saved");
  r = api.handle("PUT", "/api/zones/5", "{\"kind\":\"Veggie\\tpatch\"}");
  CHECK(r.status == 200 && saved.find("zkind\t5\tVeggie patch\n") != std::string::npos, "a zone kind of the owner's own (tab cleaned)");
  CHECK(api.handle("PUT", "/api/zones/4", "{\"kind\":\"aaaaaaaaaaaaaaaaaaaaaaaaa\"}").status == 400, "zone kind too long refused");
  api.handle("PUT", "/api/zones/5", "{\"kind\":\"\"}");
  {
    Api again(ctl, [&] { return saved; }, [](const std::string&) {}, "<html>", "lb-test01");
    CHECK(again.status_json().find("\"kind\":\"beds\"") != std::string::npos, "zone kind survives a restart");
  }
  r = api.handle("PUT", "/api/zones/6", "{\"hidden\":true}");
  CHECK(r.status == 200 && r.body.find("\"zone\":6,\"name\":\"Zone 6\",\"active\":false,\"hidden\":true") != std::string::npos &&
        saved.find("zhide\t6\n") != std::string::npos, "zone hidden, saved");
  {
    Api again(ctl, [&] { return saved; }, [](const std::string&) {}, "<html>", "lb-test01");
    CHECK(again.status_json().find("\"zone\":6,\"name\":\"Zone 6\",\"active\":false,\"hidden\":true") != std::string::npos,
          "hidden zone survives a restart");
  }
  r = api.handle("PUT", "/api/zones/6", "{\"hidden\":false}");
  CHECK(r.status == 200 && saved.find("zhide") == std::string::npos && r.body.find("\"hidden\"") == std::string::npos, "zone shown again");
  r = api.handle("PUT", "/api/zones/4", "{\"kind\":\"\"}");
  CHECK(r.status == 200 && saved.find("zkind") == std::string::npos, "zone kind cleared");
  r = api.handle("PUT", "/api/zones/3/note", "{\"note\":\"leak at the head\"}");
  CHECK(r.status == 200 && r.body.find("\"zone\":3,\"name\":\"Zone 3\",\"active\":false,\"note\":\"leak at the head\",\"note_at\":") != std::string::npos,
        "zone note in status");
  CHECK(saved.find("znote\t3\t") != std::string::npos && saved.find("\tleak at the head\n") != std::string::npos, "zone note saved");
  {
    Api again(ctl, [&] { return saved; }, [](const std::string&) {}, "<html>", "lb-test01");
    CHECK(again.status_json().find("leak at the head") != std::string::npos, "zone note survives a restart");
  }
  r = api.handle("PUT", "/api/zones/3/note", "{\"note\":\"\"}");
  CHECK(r.status == 200 && r.body.find("leak at the head") == std::string::npos && saved.find("znote") == std::string::npos, "note cleared");
  r = api.handle("GET", "/api/info", "");
  CHECK(r.body.find("\"id\":\"lb-test01\"") != std::string::npos && r.body.find("\"name\":\"Cabin\"") != std::string::npos,
        "info carries the module id and name");
  r = api.handle("PUT", "/api/info", "{\"name\":\"Front yard\"}");
  CHECK(r.status == 200 && saved.find("name\tFront yard\n") == 0 && api.status_json().find("\"name\":\"Front yard\"") != std::string::npos,
        "module renamed, saved and in status");
  CHECK(api.handle("GET", "/api/nope", "").status == 404, "unknown route is a 404");

  // programs: read at connect, decoded like the real controller's, and written back like the app does
  CHECK(wait_for([&] { return ctl.status().programs.size() == 4; }), "programs read after connecting");
  {
    Status t = ctl.status();
    const Program& a = t.programs[0];
    CHECK(a.starts[0] == 420 && a.starts[1] == kNoStart, "Program A starts at 7:00, one start");
    CHECK(a.run_s[9] == 900 && a.run_s[10] == 600 && a.run_s[12] == 600 && a.run_s[0] == 0, "Program A run times");
    CHECK(!a.days[0] && a.days[1] && !a.days[2] && a.days[3] && a.days[6], "Program A water days");
    CHECK(t.programs[1].mode == 2 && t.programs[2].run_s[2] == 1200, "B mode odd, C zone 3 = 20 min");
  }
  std::string pj = api.handle("GET", "/api/programs", "").body;
  CHECK(pj.find("\"program\":\"A\",\"seasonal_pct\":100,\"mode\":\"custom\"") != std::string::npos, "programs JSON");
  CHECK(pj.find("\"starts\":[\"07:00\"]") != std::string::npos, "programs JSON start time");
  r = api.handle("PUT", "/api/programs/D",
                 "{\"seasonal_pct\": 90, \"days\": [true,false,false,false,false,false,true], "
                 "\"starts\": [\"18:30\", \"06:15\"], \"run_times\": [{\"zone\": 2, \"minutes\": 7}]}");
  CHECK(r.status == 200, "program D written");
  CHECK(sim.object_writes == 4, "three object writes for one program (plus the rain delay one)");
  CHECK(sim.obj[0x18].v[3] == 90 && sim.obj[0x1D].v[18] == 375 && sim.obj[0x1D].v[19] == 1110 &&
            sim.obj[0x1D].v[20] == 1440 && sim.obj[0x15].v[66 + 1] == 420 && sim.obj[0x10].v[21] == 1 && sim.obj[0x10].v[22] == 0,
        "controller got D: 90%, starts 6:15 and 18:30 sorted, zone 2 = 7 min, Sun only... + Sat");
  CHECK(sim.obj[0x1D].v[0] == 420 && sim.obj[0x15].v[9] == 900, "program A untouched by the D write");
  CHECK(ctl.status().programs[3].seasonal_pct == 90, "module re-read D after writing");
  CHECK(api.handle("PUT", "/api/programs/A", "{\"starts\": [\"25:00\"]}").status == 400, "bad start time refused");
  CHECK(api.handle("PUT", "/api/programs/A", "{\"run_times\": [{\"zone\": 20, \"minutes\": 5}]}").status == 400, "unknown zone refused");
  CHECK(api.handle("PUT", "/api/programs/A", "not json").status == 400, "bad JSON refused");
  {
    Response m = api.handle("PUT", "/api/programs/B/meta", "{\"tag\":\"Lawn\",\"applied\":\"custom|0101010|1|06:12\"}");
    CHECK(m.status == 200 && m.body.find("\"tag\":\"Lawn\",\"applied\":\"custom|0101010|1|06:12\"") != std::string::npos,
          "program tag and applied schedule stored and served");
    CHECK(saved.find("ptag\tB\tLawn\n") != std::string::npos && saved.find("papplied\tB\tcustom|0101010|1|06:12\n") != std::string::npos,
          "program meta persisted");
    m = api.handle("PUT", "/api/programs/B/meta", "{\"tag\":\"Beds\"}");
    CHECK(m.body.find("\"tag\":\"Beds\",\"applied\":\"custom|0101010|1|06:12\"") != std::string::npos, "tag changed alone, applied kept");
    CHECK(api.handle("PUT", "/api/programs/E/meta", "{\"tag\":\"x\"}").status == 400, "meta on a bad program refused");
    Api again(ctl, [&] { return saved; }, [](const std::string&) {}, "<html>", "lb-test01");
    CHECK(again.handle("GET", "/api/programs", "").body.find("\"tag\":\"Beds\"") != std::string::npos, "program meta survives a restart");
  }

  // pause and resume: the start times wait on the module while the controller has none
  {
    Response m = api.handle("POST", "/api/programs/A/pause", "{\"note\":\"leak on zone 3\"}");
    CHECK(m.status == 200 && sim.obj[0x1D].v[0] == 1440, "pause clears A's start time on the controller");
    CHECK(m.body.find("\"paused\":{\"since\":") != std::string::npos && m.body.find("\"note\":\"leak on zone 3\",\"starts\":[\"07:00\"]}") != std::string::npos,
          "...and keeps it on the module, with the note");
    CHECK(saved.find("ppause\tA\t") != std::string::npos && saved.find("\t420\tleak on zone 3\n") != std::string::npos, "pause persisted");
    int writes = sim.object_writes;
    m = api.handle("POST", "/api/programs/A/pause", "{\"note\":\"waiting on a plumber\"}");
    CHECK(m.status == 200 && sim.object_writes == writes && m.body.find("waiting on a plumber") != std::string::npos, "pausing again only changes the note");
    m = api.handle("PUT", "/api/programs/A", "{\"starts\":[\"06:30\"],\"seasonal_pct\":110}");
    CHECK(m.status == 200 && sim.obj[0x1D].v[0] == 1440 && m.body.find("\"starts\":[\"06:30\"]}") != std::string::npos,
          "editing a paused program's times changes what it resumes with, not the controller");
    CHECK(ctl.status().programs[0].seasonal_pct == 110, "...while the rest of the edit is written");
    Api again(ctl, [&] { return saved; }, [](const std::string&) {}, "<html>", "lb-test01");
    CHECK(again.handle("GET", "/api/programs", "").body.find("\"note\":\"waiting on a plumber\",\"starts\":[\"06:30\"]") != std::string::npos,
          "a pause survives a restart");
    m = api.handle("POST", "/api/programs/A/resume", "");
    CHECK(m.status == 200 && sim.obj[0x1D].v[0] == 390 && m.body.find("\"program\":\"A\"") != std::string::npos &&
          m.body.find("\"paused\":{") == std::string::npos, "resume writes the saved time back");
    CHECK(saved.find("ppause\tA") == std::string::npos, "and forgets the pause");
    CHECK(api.handle("POST", "/api/programs/A/resume", "").status == 409, "resuming a running program is refused");
    api.handle("PUT", "/api/programs/A", "{\"starts\":[\"07:00\"],\"seasonal_pct\":100}");   // put A back

    // a program whose times were already removed by hand (the owner's Program C, during a leak)
    sim.obj[0x1D].v[12] = 1440;
    api.handle("POST", "/api/programs/refresh", "");
    m = api.handle("POST", "/api/programs/C/pause", "{\"note\":\"leak\"}");
    CHECK(m.status == 200 && m.body.find("\"note\":\"leak\",\"starts\":[]") != std::string::npos, "a program with no times can still be marked paused");
    CHECK(api.handle("POST", "/api/programs/C/resume", "").status == 400, "...and resuming it asks when to start");
    m = api.handle("POST", "/api/programs/C/resume", "{\"starts\":[\"07:50\"]}");
    CHECK(m.status == 200 && sim.obj[0x1D].v[12] == 470, "resume with a time");

    // start times put back at the controller's own panel: no longer paused
    api.handle("POST", "/api/programs/C/pause", "");
    CHECK(sim.obj[0x1D].v[12] == 1440, "C paused again");
    sim.obj[0x1D].v[12] = 480;
    m = api.handle("POST", "/api/programs/refresh", "");
    size_t c = m.body.find("\"program\":\"C\"");
    CHECK(c != std::string::npos && m.body.find("\"paused\":null", c) < m.body.find("\"program\":\"D\""), "times set at the panel end the pause");
    CHECK(saved.find("ppause\tC") == std::string::npos, "...and it's forgotten");
  }

  // run order: A, then B. B's start times and days come from A and A's watering time
  {
    auto st = [&](int i) { return int(sim.obj[0x1D].v[size_t(i)]); };
    // the owner's real layout: A = zones 10-13 (45 min) at 7:00 Mon/Wed/Fri/Sat; B = zones 3 and 8, 20 min each
    api.handle("PUT", "/api/programs/A", "{\"starts\":[\"07:00\"],\"seasonal_pct\":100,\"mode\":\"custom\",\"days\":[false,true,false,true,false,true,true]}");
    api.handle("PUT", "/api/programs/B", "{\"starts\":[],\"mode\":\"custom\",\"days\":[true,true,true,true,true,true,true],\"seasonal_pct\":100,"
                                         "\"run_times\":[{\"zone\":3,\"minutes\":20},{\"zone\":8,\"minutes\":20}]}");
    int a_min = 0;
    for (int z = 0; z < kZoneSlots; z++) a_min += int(ctl.status().programs[0].run_s[z]);
    a_min = (a_min + 59) / 60;
    Response m = api.handle("PUT", "/api/order", "{\"order\":[\"A\",\"B\"]}");
    int b_start = 7 * 60 + a_min;
    CHECK(m.status == 200 && st(6) == b_start && st(7) == 1440, "B starts when A finishes");
    CHECK(m.body.find("\"order\":[\"A\",\"B\"],\"order_own_days\":[],\"order_problem\":\"\"") != std::string::npos && m.body.find("\"follows\":\"A\"") != std::string::npos,
          "order served, B follows A");
    Program b = ctl.status().programs[1];
    CHECK(!b.days[0] && b.days[1] && !b.days[2] && b.days[3] && b.days[6], "B waters on A's days");
    CHECK(saved.find("porder\tAB\n") != std::string::npos, "order persisted");

    m = api.handle("PUT", "/api/programs/A", "{\"seasonal_pct\":120}");
    CHECK(st(6) == 7 * 60 + (a_min * 120 + 99) / 100 || st(6) > b_start, "a longer A pushes B later");
    api.handle("PUT", "/api/programs/A", "{\"seasonal_pct\":100,\"starts\":[\"06:00\",\"19:00\"]}");
    CHECK(st(6) == 6 * 60 + a_min && st(7) == 19 * 60 + a_min, "two A starts: two B starts");

    // a front-panel edit to A is picked up when the module re-reads the programs
    sim.obj[0x1D].v[0] = 5 * 60;
    api.handle("POST", "/api/programs/refresh", "");
    api.reconcile_order();
    CHECK(st(6) == 5 * 60 + a_min, "A moved at the panel: B follows");
    api.handle("PUT", "/api/programs/A", "{\"starts\":[\"07:00\"]}");

    // pause A: B takes its place
    api.handle("POST", "/api/programs/A/pause", "{\"note\":\"leak\"}");
    CHECK(st(0) == 1440 && st(6) == 7 * 60, "A paused: B starts at A's time");
    api.handle("POST", "/api/programs/A/resume", "");
    CHECK(st(0) == 420 && st(6) == b_start, "A resumed: B back after it");
    // pause B: it keeps the time it will resume with
    m = api.handle("POST", "/api/programs/B/pause", "");
    CHECK(st(6) == 1440 && m.body.find("\"starts\":[\"" + std::string(b_start / 60 < 10 ? "0" : "") + std::to_string(b_start / 60) + ":") != std::string::npos,
          "B paused, its follow-on time kept");
    api.handle("POST", "/api/programs/B/resume", "");
    CHECK(st(6) == b_start, "B resumed after A");

    api.handle("PUT", "/api/programs/A", "{\"starts\":[\"23:30\"]}");
    m = api.handle("GET", "/api/programs", "");
    CHECK(m.body.find("past midnight") != std::string::npos, "a run order past midnight is reported, not written");
    api.handle("PUT", "/api/programs/A", "{\"starts\":[\"07:00\"]}");
    CHECK(api.handle("GET", "/api/programs", "").body.find("\"order_problem\":\"\"") != std::string::npos, "...and clears when it fits");

    CHECK(api.handle("PUT", "/api/order", "{\"order\":[\"A\",\"A\"]}").status == 400, "a program twice is refused");

    // B after A, but only on its own days (A daily-ish, B twice a week)
    api.handle("PUT", "/api/order", "{\"order\":[\"A\",\"B\"],\"own_days\":[\"B\"]}");
    m = api.handle("PUT", "/api/programs/B", "{\"mode\":\"custom\",\"days\":[false,true,false,false,true,false,false]}");
    Program b2 = ctl.status().programs[1];
    CHECK(m.status == 200 && st(6) == b_start && b2.days[1] && b2.days[4] && !b2.days[3] && !b2.days[6],
          "own days: B keeps Mon/Thu, still starts when A finishes");
    CHECK(m.body.find("\"order_own_days\":[\"B\"]") != std::string::npos && saved.find("porder\tAB\tB\n") != std::string::npos,
          "own days served and saved");
    api.handle("PUT", "/api/programs/A", "{\"starts\":[\"06:00\"]}");
    CHECK(st(6) == 6 * 60 + a_min && ctl.status().programs[1].days[4] && !ctl.status().programs[1].days[3], "A moves: B's time follows, its days stay");
    api.handle("PUT", "/api/programs/A", "{\"starts\":[\"07:00\"]}");
    m = api.handle("PUT", "/api/programs/B/meta", "{\"name\":\"Side beds\"}");
    CHECK(m.status == 200 && m.body.find("\"name\":\"Side beds\"") != std::string::npos && saved.find("pname\tB\tSide beds\n") != std::string::npos,
          "programs can be named");
    m = api.handle("PUT", "/api/order", "{\"order\":[]}");
    CHECK(m.body.find("\"order\":[]") != std::string::npos && saved.find("porder") == std::string::npos, "order cleared");
  }

  // watering history: each zone run, how long, and who or what started it
  {
    int64_t hnow = 1795650000;
    std::string hist;
    Api h(ctl, [] { return std::string(); }, [](const std::string&) {}, "<html>", "lb-test01");
    h.set_clock([&] { return hnow; });
    h.set_history_store([] { return std::string(); }, [&](const std::string& line) { hist += line; });
    CHECK(h.handle("PUT", "/api/zones/4/flow", "{\"lpm\":7.5}").status == 200, "flow rate set");
    CHECK(h.status_json().find("\"zone\":4,\"name\":\"Zone 4\",\"active\":false,\"flow_lpm\":7.50") != std::string::npos, "flow rate in status");
    h.handle("POST", "/api/stop", "");
    CHECK(wait_for([&] { return ctl.status().active.empty(); }), "idle before the history test");
    h.history_tick();
    CHECK(h.handle("POST", "/api/zones/4/run", "{\"minutes\":2}").status == 200, "zone 4 run from the app");
    CHECK(wait_for([&] { return !ctl.status().active.empty() && ctl.status().active[0] == 4; }), "zone 4 running");
    h.history_tick();
    std::string hj = h.handle("GET", "/api/history", "").body;
    CHECK(hj.find("\"zone\":4,\"program\":\"manual\",\"source\":\"app\"") != std::string::npos && hj.find("\"running\":true") != std::string::npos,
          "a run in progress shows up, started from the app");
    hnow += 120;
    h.handle("POST", "/api/stop", "");
    CHECK(wait_for([&] { return ctl.status().active.empty(); }), "zone 4 stopped");
    h.history_tick();
    hj = h.handle("GET", "/api/history", "").body;
    CHECK(hj.find("{\"t\":1795650000,\"s\":120,\"zone\":4,\"program\":\"manual\",\"source\":\"app\",\"who\":\"\",\"litres\":15.0}") != std::string::npos,
          "finished: 2 min, from the app, 15 litres at 7.5 L/min");
    CHECK(hist == "1795650000\t120\t4\tmanual\tapp\t\n", "history line saved");

    // the history watcher can see the zone start before the run command's reply is back: still the app's run
    {
      std::atomic<bool> going{true};
      std::thread watcher([&] { while (going) { h.history_tick(); std::this_thread::sleep_for(std::chrono::milliseconds(1)); } });
      CHECK(h.handle("POST", "/api/zones/6/run", "{\"minutes\":2}").status == 200, "zone 6 run from the app");
      CHECK(wait_for([&] { return !ctl.status().active.empty() && ctl.status().active[0] == 6; }), "zone 6 running");
      std::this_thread::sleep_for(std::chrono::milliseconds(20));
      going = false;
      watcher.join();
      hj = h.handle("GET", "/api/history", "").body;
      CHECK(hj.find("\"zone\":6,\"program\":\"manual\",\"source\":\"app\"") != std::string::npos,
            "a run the watcher saw start mid-command is still the app's");
      h.handle("POST", "/api/stop", "");
      CHECK(wait_for([&] { return ctl.status().active.empty(); }), "zone 6 stopped");
      h.history_tick();
    }

    // started at the controller itself (nothing through the API for a while)
    hnow += 3600;
    sim.zone_end_ms = int64_t(sim.now_ms()) + 600000;   // as if someone ran zone 5 from the controller's panel
    sim.zone_running = 5;
    CHECK(wait_for([&] { return !ctl.status().active.empty() && ctl.status().active[0] == 5; }), "zone 5 started at the controller");
    h.history_tick();
    hnow += 60;
    h.handle("POST", "/api/stop", "");
    CHECK(wait_for([&] { return ctl.status().active.empty(); }), "zone 5 stopped");
    h.history_tick();
    hj = h.handle("GET", "/api/history", "").body;
    CHECK(hj.find("\"s\":60,\"zone\":5,\"program\":\"manual\",\"source\":\"controller\"") != std::string::npos, "a run nobody started here: the controller");

    Api again(ctl, [] { return std::string(); }, [](const std::string&) {}, "<html>", "lb-test01");
    again.set_clock([&] { return hnow; });
    again.set_history_store([&] { return hist; }, [](const std::string&) {});
    CHECK(again.handle("GET", "/api/history", "").body.find("\"zone\":5") != std::string::npos, "history survives a restart");
    hnow += 40 * 86400;
    CHECK(again.handle("GET", "/api/history?days=7", "").body == "{\"runs\":[],\"days\":7}", "?days= keeps it to recent runs");
    CHECK(again.handle("GET", "/api/history?days=60", "").body.find("\"zone\":4") != std::string::npos, "...and further back when asked");
    CHECK(again.handle("GET", "/api/history/60", "").body.find("\"zone\":4") != std::string::npos, "days as a path segment too");
  }

  // local watering rules: stored and served; the app does the checking
  {
    std::string rs;
    Api ru(ctl, [] { return std::string(); }, [&](const std::string& x) { rs = x; }, "<html>", "lb-test01");
    CHECK(ru.handle("GET", "/api/rules", "").body == "{\"label\":\"\",\"days\":\"any\",\"weekdays\":0,\"no_from\":-1,\"no_to\":-1}", "no rules by default");
    Response r = ru.handle("PUT", "/api/rules", "{\"label\":\"Hillsboro summer\",\"days\":\"weekdays\",\"weekdays\":68,\"no_from\":600,\"no_to\":1080}");
    CHECK(r.status == 200 && r.body.find("\"weekdays\":68,\"no_from\":600,\"no_to\":1080") != std::string::npos, "rules set: Tue+Sat, not 10:00-18:00");
    CHECK(rs.find("rules\tweekdays\t68\t600\t1080\tHillsboro summer\n") != std::string::npos, "rules saved");
    Api again(ctl, [&] { return rs; }, [](const std::string&) {}, "<html>", "lb-test01");
    CHECK(again.handle("GET", "/api/rules", "").body.find("Hillsboro summer") != std::string::npos, "rules survive a restart");
    CHECK(ru.handle("PUT", "/api/rules", "{\"days\":\"weekdays\",\"weekdays\":0}").status == 400, "weekdays needs at least one day");
    CHECK(ru.handle("PUT", "/api/rules", "{\"no_from\":600,\"no_to\":-1}").status == 400, "a window needs both ends");
    CHECK(ru.handle("PUT", "/api/rules", "{\"days\":\"odd\"}").body.find("\"days\":\"odd\"") != std::string::npos, "odd days (by address)");
    r = ru.handle("PUT", "/api/rules", "{\"days\":\"any\",\"no_from\":-1,\"no_to\":-1}");
    CHECK(r.status == 200 && rs.find("rules\t") == std::string::npos, "rules cleared");
  }

  // weather skip: the rules, then the daily check against the controller
  {
    // hourly data from 24 h back to 48 h ahead, around `at`; tweak one hour to set a scene
    auto meteo = [](int64_t at, double rain_past, double rain_next, double low, double wind) {
      std::string t, r, tc, w;
      int64_t h0 = at - at % 3600 - 24 * 3600;
      for (int i = 0; i < 72; i++) {
        int64_t h = h0 + int64_t(i) * 3600;
        double rain = (h == at - at % 3600 - 3600) ? rain_past : (h == at - at % 3600 + 2 * 3600) ? rain_next : 0;
        double temp = (h == at - at % 3600 + 3600) ? low : 12;
        double wind_h = (h == at - at % 3600 + 3600) ? wind : 5;
        t += (i ? "," : "") + std::to_string(h);
        r += (i ? "," : "") + std::to_string(rain);
        tc += (i ? "," : "") + std::to_string(temp);
        w += (i ? "," : "") + std::to_string(wind_h);
      }
      return "{\"latitude\":45.5,\"hourly\":{\"time\":[" + t + "],\"precipitation\":[" + r + "],\"temperature_2m\":[" + tc +
             "],\"wind_speed_10m\":[" + w + "]}}";
    };
    int64_t at = 1795650000;
    WeatherConfig wc;
    wc.enabled = true; wc.lat = 45.52; wc.lon = -122.68;
    Forecast f;
    CHECK(parse_open_meteo(meteo(at, 0, 0, 12, 5), f) && f.t.size() == 72, "Open-Meteo reply parsed");
    WeatherDecision d = decide(wc, f, at);
    CHECK(d.ok && !d.skip, "dry and mild: water");
    parse_open_meteo(meteo(at, 9, 0, 12, 5), f);
    d = decide(wc, f, at);
    CHECK(d.skip && d.reason == "9 mm of rain in the last day", "rain in the last day: skip");
    parse_open_meteo(meteo(at, 0, 7, 12, 5), f);
    d = decide(wc, f, at);
    CHECK(d.skip && d.reason == "7 mm of rain on the way", "rain on the way: skip");
    parse_open_meteo(meteo(at, 0, 3, 12, 5), f);
    CHECK(!decide(wc, f, at).skip, "a little rain coming: water");
    parse_open_meteo(meteo(at, 0, 0, -1, 5), f);
    d = decide(wc, f, at);
    CHECK(d.skip && d.reason == "down to -1 °C", "freezing: skip");
    parse_open_meteo(meteo(at, 0, 0, 12, 35), f);
    CHECK(!decide(wc, f, at).skip, "windy, but wind isn't checked unless asked");
    wc.wind_kmh = 30;
    CHECK(decide(wc, f, at).skip, "windy and asked to check: skip");
    wc.wind_kmh = 0;
    CHECK(!decide(wc, f, at + 5 * 86400).ok, "a forecast that doesn't cover now: can't tell, water");
    CHECK(open_meteo_path(wc).find("latitude=45.52&longitude=-122.68") != std::string::npos, "only a rounded location is sent");

    // the daily check: a Monday, A waters at 7:00 on Mondays
    struct tm mon{};
    mon.tm_year = 2026 - 1900; mon.tm_mon = 10; mon.tm_mday = 30; mon.tm_hour = 6; mon.tm_min = 20; mon.tm_isdst = -1;
    int64_t wnow = int64_t(mktime(&mon));
    std::string wstore, fake, fake_met;
    int fetches = 0;
    Api w(ctl, [] { return std::string(); }, [&](const std::string& x) { wstore = x; }, "<html>", "lb-test01");
    w.set_clock([&] { return wnow; });
    w.set_history_store([] { return std::string(); }, [](const std::string&) {});
    w.set_weather_fetch([&](const std::string& host, const std::string& path, std::string& body, std::string& err) {
      if (host == "api.met.no") {
        if (fake_met.empty() || path.find("lat=45.52&lon=-122.68") == std::string::npos) { err = "offline"; return false; }
        body = fake_met;
        return true;
      }
      fetches++;
      if (host != "api.open-meteo.com" || path.find("latitude=45.52") == std::string::npos) { err = "wrong place"; return false; }
      if (fake.empty()) { err = "offline"; return false; }
      body = fake;
      return true;
    });
    CHECK(w.handle("PUT", "/api/weather", "{\"enabled\":true}").status == 400, "can't turn it on without a location");
    Response r = w.handle("PUT", "/api/weather", "{\"enabled\":true,\"lat\":45.5231,\"lon\":-122.6765}");
    CHECK(r.status == 200 && r.body.find("\"lat\":45.52,\"lon\":-122.68") != std::string::npos, "location stored rounded to ~1 km");
    CHECK(wstore.find("weather\t1\t45.52\t-122.68\t6.0\t2.0\t0.0\n") != std::string::npos, "weather settings saved");
    w.handle("PUT", "/api/rain-delay", "{\"days\":0}");
    CHECK(wait_for([&] { return ctl.status().rain_delay_days == 0; }), "no rain delay to start with");
    fake = meteo(wnow + 30 * 60, 9, 0, 12, 5);
    w.weather_tick();
    CHECK(fetches == 0 && sim.rain_delay == 0, "6:20: too early to check for a 7:00 start");
    wnow += 20 * 60;   // 6:40
    w.weather_tick();

    CHECK(fetches == 1 && wait_for([&] { return ctl.status().rain_delay_days == 1; }), "6:40, 9 mm overnight: a one-day rain delay");
    CHECK(w.handle("GET", "/api/activity", "").body.find("Skipped today's watering: 9 mm of rain in the last day") != std::string::npos,
          "the skip is in the activity log");
    CHECK(w.handle("GET", "/api/history", "").body.find("\"zone\":0,\"program\":\"skip\",\"source\":\"weather\",\"who\":\"9 mm of rain in the last day\"") != std::string::npos,
          "and in the history");
    w.weather_tick();
    CHECK(fetches == 1, "one check a day");
    r = w.handle("POST", "/api/weather/check", "");
    CHECK(r.status == 200 && fetches == 2 && r.body.find("\"skip\":true") != std::string::npos, "check now: a dry run on request");
    w.handle("PUT", "/api/rain-delay", "{\"days\":0}");
    wait_for([&] { return ctl.status().rain_delay_days == 0; });

    // the next Monday, offline: keep trying until just before 7:00, then water as planned and say so
    wnow += 7 * 86400;
    fake.clear();
    w.weather_tick();
    CHECK(w.handle("GET", "/api/activity", "").body.find("Couldn't check") == std::string::npos, "6:40 offline: nothing said yet, it'll retry");
    wnow += 2 * 60;
    w.weather_tick();
    int tries = fetches;
    wnow += 4 * 60;   // 6:46: five minutes after the first try
    w.weather_tick();
    CHECK(fetches == tries + 1, "retries every 5 minutes, not every tick");
    wnow += 10 * 60;   // 6:56
    w.weather_tick();
    CHECK(sim.rain_delay == 0 &&
              w.handle("GET", "/api/activity", "").body.find("Couldn't check the weather (offline; MET Norway: offline), so watering goes ahead") != std::string::npos,
          "still offline near 7:00: waters as scheduled and notes it");

    // the next Monday, Open-Meteo down, MET Norway up with rain on the way: skip on the forecast alone
    wnow += 7 * 86400 - 16 * 60;   // 6:40 again
    std::string met = "{\"properties\":{\"timeseries\":[";
    for (int i = 0; i < 30; i++) {
      time_t ht = time_t(wnow - wnow % 3600 + int64_t(i) * 3600);
      struct tm g;
      gmtime_r(&ht, &g);
      char iso[32];
      strftime(iso, sizeof iso, "%Y-%m-%dT%H:%M:%SZ", &g);
      met += std::string(i ? "," : "") + "{\"time\":\"" + iso + "\",\"data\":{\"instant\":{\"details\":{\"air_temperature\":9.5,\"wind_speed\":3.0}},"
             "\"next_1_hours\":{\"details\":{\"precipitation_amount\":" + (i == 3 ? "8.2" : "0.0") + "}}}}";
    }
    met += "]}}";
    Forecast mf;
    CHECK(parse_met_no(met, mf) && mf.t.size() == 30 && mf.t[0] == wnow - wnow % 3600 && std::abs(mf.wind_kmh[0] - 10.8) < 0.01, "MET Norway reply parsed (m/s to km/h)");
    fake_met = met;
    w.weather_tick();
    CHECK(wait_for([&] { return ctl.status().rain_delay_days == 1; }), "Open-Meteo down, MET Norway says 8 mm coming: skipped");
    r = w.handle("GET", "/api/weather", "");
    CHECK(r.body.find("\"knows_past\":false") != std::string::npos && r.body.find("\"source\":\"MET Norway\"") != std::string::npos,
          "says where the forecast came from, and that past rain is unknown");
    w.handle("PUT", "/api/rain-delay", "{\"days\":0}");
    wait_for([&] { return ctl.status().rain_delay_days == 0; });
    fake_met.clear();
    // a rain delay the owner set is left alone
    wnow += 7 * 86400;
    fake = meteo(wnow, 9, 0, 12, 5);
    w.handle("PUT", "/api/rain-delay", "{\"days\":3}");
    wait_for([&] { return ctl.status().rain_delay_days == 3; });
    w.weather_tick();
    CHECK(sim.rain_delay == 3, "an owner's 3-day rain delay isn't shortened");
    w.handle("PUT", "/api/rain-delay", "{\"days\":0}");
  }

  // alerts: written into each signed-up phone's iCloud (CloudKit Web Services); Apple delivers them
  {
    struct tm mon{};
    mon.tm_year = 2026 - 1900; mon.tm_mon = 11; mon.tm_mday = 7; mon.tm_hour = 9; mon.tm_min = 0; mon.tm_isdst = -1;   // a Monday, 9:00
    int64_t anow = int64_t(mktime(&mon));
    std::vector<std::string> paths, bodies;
    int status = 200;
    std::string reply = "{\"records\":[{}]}";
    bool net_ok = true;
    Api al(ctl, [] { return std::string("name\tHome\n"); }, [](const std::string&) {}, "<html>", "lb-test01");
    al.set_clock([&] { return anow; });
    al.set_history_store([] { return std::string(); }, [](const std::string&) {});
    al.set_alert_post([&](const std::string& host, const std::string& path, const std::string& json, int& st, std::string& rep, std::string& err) {
      if (!net_ok) { err = "offline"; return false; }
      if (host != "api.apple-cloudkit.com") { err = "wrong host"; return false; }
      paths.push_back(path);
      bodies.push_back(json);
      st = status;
      rep = reply;
      return true;
    });
    // the phone's alert key pair; the module derives the shared key from its own box key
    std::string phone_priv, phone_pub;
    p256_keypair(phone_priv, phone_pub);
    std::string signup = "{\"container\":\"iCloud.com.lawnbreak.app\",\"env\":\"development\",\"api_token\":\"abc123\","
                         "\"web_token\":\"86__a+b/c=\",\"name\":\"Nick's iPhone\",\"phone\":\"0123456789abcdef\",\"alert_pub\":\"" + to_hex(phone_pub) + "\"}";
    // what the phone does with a record: its own ECDH with the module's box key, the same HKDF, then open
    auto open_payload = [&](const std::string& body) -> std::string {
      std::string box_pub, shared, raw, out;
      std::string box_hex;
      json::get_string(al.handle("GET", "/api/info", "").body, "box", box_hex);
      from_hex(box_hex, box_pub);
      if (!p256_shared(phone_priv, box_pub, shared)) return "no ecdh";
      std::string key = hkdf_sha256(shared, "", "lawnbreak alerts v1lb-test01", 32);
      const std::string mark = "\"payload\":{\"value\":\"";
      size_t a = body.find(mark);
      if (a == std::string::npos) return "no payload";
      a += mark.size();
      if (!unbase64(body.substr(a, body.find('"', a) - a), raw)) return "bad base64";
      if (raw.size() < 28 || !chacha20poly1305_open(key, raw.substr(0, 12), "", raw.substr(12), out)) return "won't open";
      return out;
    };
    CHECK(al.handle("PUT", "/api/alerts/icloud", "{\"container\":\"iCloud.x\",\"env\":\"development\",\"api_token\":\"a\",\"web_token\":\"b\",\"phone\":\"x\"}").status == 400,
          "a sign-up without the phone's alert key is refused");
    CHECK(al.handle("PUT", "/api/alerts/icloud", signup).status == 200, "a phone signs up for alerts");
    Response r = al.handle("GET", "/api/alerts", "");
    CHECK(r.body.find("\"id\":\"0123456789abcdef\",\"name\":\"Nick's iPhone\"") != std::string::npos && r.body.find("86__") == std::string::npos &&
              r.body.find("abc123") == std::string::npos, "listed without its tokens");
    al.handle("POST", "/api/stop", "");
    wait_for([&] { return ctl.status().active.empty(); });
    al.history_tick();
    al.send_alerts();
    paths.clear(); bodies.clear();

    // a run starts: a visible "started" alert, and a silent update for the Lock Screen card
    CHECK(al.handle("POST", "/api/zones/4/run", "{\"minutes\":5}").status == 200, "zone 4 run");
    wait_for([&] { return !ctl.status().active.empty() && ctl.status().active[0] == 4; });
    al.history_tick();
    CHECK(al.send_alerts() == 2 && paths.size() == 2, "two records sent");
    CHECK(paths[0] == "/database/1/iCloud.com.lawnbreak.app/development/public/records/modify?ckAPIToken=abc123&ckWebAuthToken=86__a%2Bb%2Fc%3D",
          "CloudKit path, tokens URL-encoded");
    CHECK(bodies[0].find("\"operationType\":\"create\"") != std::string::npos && bodies[0].find("\"recordType\":\"Alert\"") != std::string::npos &&
              bodies[0].find("\"dest\":{\"value\":\"0123456789abcdef\"}") != std::string::npos && bodies[0].find("Zone 4") == std::string::npos,
          "the visible alert record: addressed to the phone, contents sealed");
    std::string m0 = open_payload(bodies[0]);
    CHECK(m0.find("\"kind\":\"started\"") != std::string::npos && m0.find("\"title\":\"Home: Zone 4 started\"") != std::string::npos &&
              m0.find("\"ends\":") != std::string::npos && m0.find("Tap to follow") == std::string::npos,
          "the phone opens it: Home: Zone 4 started");
    std::string m1 = open_payload(bodies[1]);
    CHECK(bodies[1].find("\"recordType\":\"Tick\"") != std::string::npos && m1.find("\"running\":1") != std::string::npos &&
              m1.find("\"steps\":\"4:Zone 4:") != std::string::npos,
          "the silent card update, with the zones still to come");
    paths.clear(); bodies.clear();
    anow += 120;
    CHECK(al.status_json().find("\"started\":" + std::to_string(anow - 120)) != std::string::npos,
          "status says when the zone watering now began (the card's bar starts there)");
    al.handle("POST", "/api/stop", "");
    wait_for([&] { return ctl.status().active.empty(); });
    al.history_tick();
    al.send_alerts();
    CHECK(bodies.size() == 2 && open_payload(bodies[0]).find("\"kind\":\"finished\"") != std::string::npos &&
              open_payload(bodies[0]).find("\"title\":\"Home: Zone 4 finished\"") != std::string::npos &&
              open_payload(bodies[0]).find("Watered for 2 min.") != std::string::npos,
          "run over: a visible \"finished\" (the phone ends the card on it)");
    CHECK(bodies[1].find("\"recordType\":\"Tick\"") != std::string::npos && open_payload(bodies[1]).find("\"running\":0") != std::string::npos,
          "and the silent update to end the card");

    // a phone that doesn't want "started" notifications still gets the silent card updates
    std::string quiet = signup;
    quiet.replace(quiet.find("\"name\""), 0, "\"started\":false,");
    al.handle("PUT", "/api/alerts/icloud", quiet);
    paths.clear(); bodies.clear();
    al.handle("POST", "/api/zones/4/run", "{\"minutes\":5}");
    wait_for([&] { return !ctl.status().active.empty(); });
    al.history_tick();
    al.send_alerts();
    CHECK(bodies.size() == 1 && bodies[0].find("\"Tick\"") != std::string::npos, "started switched off: only the card update");
    al.handle("POST", "/api/stop", "");
    wait_for([&] { return ctl.status().active.empty(); });
    al.history_tick();
    al.handle("PUT", "/api/alerts/icloud", signup);
    al.send_alerts();
    paths.clear(); bodies.clear();

    // one sign-up per Apple ID: iCloud delivers to every device on it, so two devices name the same dest
    {
      std::string acct1 = signup, acct2 = signup;
      acct1.replace(acct1.find("\"name\""), 0, "\"dest\":\"a1b2c3d4e5f60718\",");
      acct2.replace(acct2.find("\"name\""), 0, "\"dest\":\"a1b2c3d4e5f60718\",");
      acct2.replace(acct2.find("0123456789abcdef"), 16, "fedcba9876543210");
      CHECK(al.handle("PUT", "/api/alerts/icloud", acct1).status == 200 && al.handle("PUT", "/api/alerts/icloud", acct2).status == 200,
            "two devices on one Apple ID sign up");
      std::string list = al.handle("GET", "/api/alerts", "").body;
      size_t n = 0;
      for (size_t at = list.find("\"id\":\"a1b2c3d4e5f60718\""); at != std::string::npos; at = list.find("\"id\":\"a1b2c3d4e5f60718\"", at + 1)) n++;
      CHECK(n == 1, "one sign-up for the Apple ID, not one per device");
      al.handle("POST", "/api/alerts/test", "");
      al.send_alerts();
      size_t to_acct = 0;
      for (auto& b : bodies) if (b.find("\"dest\":{\"value\":\"a1b2c3d4e5f60718\"}") != std::string::npos) to_acct++;
      CHECK(to_acct == 1 && open_payload(bodies.back()).find("\"kind\":\"test\"") != std::string::npos, "each alert goes to the Apple ID once, and opens");
      // someone else naming that dest, with a different alert key: refused (no claimed module here, so no owner)
      std::string other_priv, other_pub;
      p256_keypair(other_priv, other_pub);
      std::string taker = acct2;
      taker.replace(taker.find("fedcba9876543210"), 16, "1111222233334444");
      taker.replace(taker.find(to_hex(phone_pub)), to_hex(phone_pub).size(), to_hex(other_pub));
      CHECK(al.handle("PUT", "/api/alerts/icloud", taker).status == 409, "a different alert key can't join someone's sign-up");
      std::string bad = acct1;
      bad.replace(bad.find("a1b2c3d4e5f60718"), 16, "NOT-HEX!");
      CHECK(al.handle("PUT", "/api/alerts/icloud", bad).status == 400, "dest must be hex");
      CHECK(al.handle("DELETE", "/api/alerts/icloud/a1b2c3d4e5f60718", "").status == 200, "signed off");
      paths.clear(); bodies.clear();
    }

    // the dial left on OFF for an hour: once
    sim.dial_off = true;
    wait_for([&] { return !ctl.status().dial_auto; });
    al.alerts_tick();
    anow += 61 * 60;
    al.alerts_tick();
    al.alerts_tick();
    al.send_alerts();
    CHECK(bodies.size() == 1 && open_payload(bodies[0]).find("\"kind\":\"dial_off\"") != std::string::npos, "dial off for an hour: one alert");
    sim.dial_off = false;
    wait_for([&] { return ctl.status().dial_auto; });
    al.alerts_tick();
    paths.clear(); bodies.clear();

    // a scheduled watering that didn't start: Monday's 7:00 (A), checked the next Monday at 7:12
    anow = int64_t(mktime(&mon)) + 7 * 86400 - 108 * 60;   // next Monday 7:12
    al.alerts_tick();
    al.send_alerts();
    CHECK(bodies.size() == 1 && open_payload(bodies[0]).find("\"kind\":\"missed\"") != std::string::npos &&
              open_payload(bodies[0]).find("watering due at 7:00 didn't start") != std::string::npos, "missed watering noticed");
    al.alerts_tick();
    al.send_alerts();
    CHECK(bodies.size() == 1, "...once");
    paths.clear(); bodies.clear();

    // the phone's iCloud sign-in lapsed: say so (the app refreshes it when opened)
    status = 421;
    reply = "{\"serverErrorCode\":\"AUTHENTICATION_REQUIRED\"}";
    al.handle("POST", "/api/alerts/test", "");
    al.send_alerts();
    CHECK(al.handle("GET", "/api/alerts", "").body.find("open Lawnbreak on it once") != std::string::npos, "a lapsed sign-in is reported");
    status = 200;
    reply = "{\"records\":[{}]}";
    al.handle("PUT", "/api/alerts/icloud", signup);
    // no network: kept and retried
    net_ok = false;
    al.handle("POST", "/api/alerts/test", "");
    CHECK(al.send_alerts() == 0, "offline: nothing sent");
    net_ok = true;
    paths.clear(); bodies.clear();
    CHECK(al.send_alerts() == 1 && open_payload(bodies[0]).find("\"kind\":\"test\"") != std::string::npos, "back online: the alert goes");
    CHECK(al.handle("GET", "/api/alerts", "").body.find("\"recent\":[{") != std::string::npos, "recent alerts listed");
    CHECK(al.handle("DELETE", "/api/alerts/icloud/0123456789abcdef", "").status == 200 &&
              al.handle("GET", "/api/alerts", "").body.find("\"destinations\":[]") != std::string::npos, "signed off");
  }

  // Home Assistant over MQTT: settings, discovery, state, and commands limited to what it's allowed
  {
    std::string ms;
    Api ha(ctl, [] { return std::string("name\tHome\n"); }, [&](const std::string& x) { ms = x; }, "<html>", "lb-test01");
    CHECK(ha.handle("PUT", "/api/mqtt", "{\"enabled\":true}").status == 400, "can't turn on without a broker address");
    Response r = ha.handle("PUT", "/api/mqtt", "{\"enabled\":true,\"host\":\"homeassistant.local\",\"user\":\"lawnbreak\",\"pass\":\"s3cret\",\"role\":\"operator\",\"zones\":\"3,4\"}");
    CHECK(r.status == 200 && r.body.find("\"has_password\":true") != std::string::npos && r.body.find("s3cret") == std::string::npos,
          "settings stored; the password is never shown back");
    CHECK(ms.find("mqtt\t1\thomeassistant.local\t1883\t0\tlawnbreak\ts3cret\tlawnbreak\thomeassistant\toperator\t3,4\t10\n") != std::string::npos,
          "settings saved");
    auto disc = ha.mqtt_discovery();
    auto find = [&](const std::string& t) { for (auto& d : disc) if (d.first == t) return d.second; return std::string(); };
    std::string v3 = find("homeassistant/valve/lawnbreak_lb_test01/zone_3/config");
    CHECK(v3.find("\"command_topic\":\"lawnbreak/lb-test01/zone/3/set\"") != std::string::npos && v3.find("\"device_class\":\"water\"") != std::string::npos &&
              v3.find("\"identifiers\":[\"lawnbreak_lb_test01\"],\"name\":\"Home\"") != std::string::npos,
          "zone 3 is a valve on the Lawnbreak device");
    CHECK(find("homeassistant/valve/lawnbreak_lb_test01/zone_5/config").empty(), "zone 5 isn't Home Assistant's: not offered");
    CHECK(find("homeassistant/button/lawnbreak_lb_test01/program_A/config").empty(), "limited to some zones: no whole programs");
    CHECK(!find("homeassistant/button/lawnbreak_lb_test01/stop/config").empty() && !find("homeassistant/number/lawnbreak_lb_test01/rain_delay/config").empty(),
          "stop and rain delay offered");
    ha.handle("POST", "/api/stop", "");
    wait_for([&] { return ctl.status().active.empty(); });
    CHECK(ha.mqtt_valve_pending("lawnbreak/lb-test01/zone/3/set", "OPEN") && ha.mqtt_state().find("\"opening\":[3]") != std::string::npos,
          "the moment the command arrives: zone 3 opening (so Home Assistant's toggle doesn't flick back)");
    CHECK(!ha.mqtt_valve_pending("lawnbreak/lb-test01/zone/5/set", "OPEN"), "not for a zone it may not use");
    ha.mqtt_command("lawnbreak/lb-test01/zone/3/set", "OPEN");
    CHECK(wait_for([&] { return !ctl.status().active.empty() && ctl.status().active[0] == 3; }), "OPEN from Home Assistant waters zone 3");
    CHECK(ha.mqtt_state().find("\"opening\":[]") != std::string::npos, "confirmed: no longer opening, it's open");
    CHECK(ha.mqtt_state().find("\"active\":[3],\"current\":3") != std::string::npos, "state says zone 3 is on");
    CHECK(ha.handle("GET", "/api/activity", "").body.find("\"who\":\"Home Assistant\",\"what\":\"Ran Zone 3 for 10 min\"") != std::string::npos,
          "logged as Home Assistant");
    ha.mqtt_command("lawnbreak/lb-test01/zone/3/set", "CLOSE");
    CHECK(wait_for([&] { return ctl.status().active.empty(); }), "CLOSE stops it");
    ha.mqtt_command("lawnbreak/lb-test01/zone/5/set", "OPEN");
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    CHECK(ctl.status().active.empty() && ha.handle("GET", "/api/activity", "").body.find("Not allowed to water zone 5") != std::string::npos,
          "zone 5 refused, and noted");
    ha.mqtt_command("lawnbreak/lb-test01/run_minutes/set", "3");
    CHECK(ha.mqtt_state().find("\"run_minutes\":3") != std::string::npos, "valve run length from Home Assistant");
    ha.handle("PUT", "/api/mqtt", "{\"role\":\"viewer\",\"zones\":\"\"}");
    disc = ha.mqtt_discovery();
    CHECK(find("homeassistant/valve/lawnbreak_lb_test01/zone_3/config").empty() && !find("homeassistant/binary_sensor/lawnbreak_lb_test01/zone_3/config").empty(),
          "a viewer gets sensors, not valves");
    ha.mqtt_command("lawnbreak/lb-test01/stop/set", "PRESS");
    ha.handle("PUT", "/api/mqtt", "{\"role\":\"operator\"}");
    disc = ha.mqtt_discovery();
    CHECK(!find("homeassistant/button/lawnbreak_lb_test01/program_A/config").empty(), "every zone: whole programs offered");
  }

  // Home Assistant through the ESPHome API: X25519, protobuf, and the entities and commands (the same as MQTT's)
  {
    auto unhex = [](const std::string& h) { std::string o; for (size_t i = 0; i + 1 < h.size(); i += 2) o += char(std::stoi(h.substr(i, 2), nullptr, 16)); return o; };
    std::string alice = unhex("77076d0a7318a57d3c16c17251b26645df4c2f87ebc0992ab177fba51db92c2a");
    CHECK(to_hex(x25519_base(alice)) == "8520f0098930a754748b7ddcb43ef75a0dbf3a0d26381af4eba4a98eaa9b4e6a", "X25519: RFC 7748 public key");
    CHECK(to_hex(x25519(alice, unhex("de9edb7d7b7dc1b4d35b61c2ece435373f8343c85b78674dadfc7e146f882b4f"))) ==
              "4a5d9d5ba4ce2de1728e3bf480350f25e07e21c947d19e3376f09b3c1e161742", "X25519: RFC 7748 shared secret");
    esphome::Pb pb;
    pb.fixed32(1, 0xdeadbeef); pb.str(2, "zone_3"); pb.flt(3, 0.5f); pb.varint(300, 70000); pb.boolean(4, true);
    std::vector<esphome::PbField> fs;
    CHECK(esphome::pb_parse(pb.out, fs) && fs.size() == 5 && fs[0].v == 0xdeadbeef && fs[1].bytes == "zone_3" && fs[2].f() == 0.5f &&
              fs[3].num == 300 && fs[3].v == 70000 && fs[4].v == 1, "protobuf round trip");
    esphome::Noise wrong(std::string(32, 'k'));
    CHECK(wrong.respond(std::string(48, 'x'), std::string(32, 'e')).empty() && !wrong.ready(), "a handshake that doesn't decrypt is refused");

    std::string es;
    Api eh(ctl, [] { return std::string("name\tHome\n"); }, [&](const std::string& x) { es = x; }, "<html>", "lb-test02");
    std::string key = eh.esphome_config().key;
    CHECK(key.size() == 32 && es.find("esphome\t1\t" + base64(key) + "\n") != std::string::npos, "a key made on first start, and saved");
    Api eh2(ctl, [&] { return es; }, [](const std::string&) {}, "<html>", "lb-test02");
    CHECK(eh2.esphome_config().key == key, "the key survives a restart");
    CHECK(eh.handle("GET", "/api/esphome", "").body.find(json::str(base64(key))) != std::string::npos, "the page shows the key");
    auto has = [&](uint16_t type, const std::string& object) {
      for (auto& m : eh.esphome_list()) {
        std::vector<esphome::PbField> f;
        esphome::pb_parse(m.second, f);
        if (m.first == type && esphome::pb_get(f, 1) && esphome::pb_get(f, 1)->bytes == object) return true;
      }
      return false;
    };
    CHECK(has(esphome::ListEntitiesValveResponse, "zone_3") && has(esphome::ListEntitiesButtonResponse, "stop") &&
              has(esphome::ListEntitiesTextSensorResponse, "next_watering") && has(esphome::ListEntitiesEventResponse, "watering"),
          "valves, stop, next watering and the watering event listed");
    eh.handle("POST", "/api/stop", "");
    wait_for([&] { return ctl.status().active.empty(); });
    esphome::Pb open;
    open.fixed32(1, esphome::key_for("valve/zone_3")); open.boolean(2, true); open.flt(3, 1.0f);
    bool said_opening = false;
    eh.esphome_command(esphome::ValveCommandRequest, open.out, [&] { said_opening = eh.mqtt_state().find("\"opening\":[3]") != std::string::npos; });
    CHECK(said_opening, "a valve says opening before the controller is asked");
    CHECK(wait_for([&] { auto a = ctl.status().active; return std::find(a.begin(), a.end(), 3) != a.end(); }), "a valve command waters the zone");
    auto st = eh.esphome_states();
    std::vector<esphome::PbField> vf;
    esphome::pb_parse(st[esphome::key_for("valve/zone_3")].second, vf);
    CHECK(esphome::pb_get(vf, 2) && esphome::pb_get(vf, 2)->f() == 1.0f, "its state reads open");
    eh.handle("POST", "/api/stop", "");
    wait_for([&] { return ctl.status().active.empty(); });
    eh.handle("PUT", "/api/esphome", "{\"role\":\"viewer\"}");
    CHECK(!has(esphome::ListEntitiesValveResponse, "zone_3") && has(esphome::ListEntitiesBinarySensorResponse, "zone_3") &&
              !has(esphome::ListEntitiesButtonResponse, "stop"), "a viewer gets sensors, no valves or buttons");
    eh.esphome_command(esphome::ValveCommandRequest, open.out);
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    CHECK(ctl.status().active.empty(), "and can't water");
    CHECK(eh.handle("PUT", "/api/esphome", "{\"new_key\":true}").status == 200 && eh.esphome_config().key != key, "a new key");
  }

  {   // SHA-256 at every length around its 64-byte blocks, and of a firmware-sized image (values from Python's hashlib)
    auto pattern = [](size_t n) { std::string s(n, 0); for (size_t i = 0; i < n; i++) s[i] = char((i * 7 + 3) % 256); return s; };
    std::string all;
    for (size_t n = 0; n <= 300; n++) all += to_hex(sha256(pattern(n)));
    CHECK(to_hex(sha256(all)) == "9ab015b3431ba48c0f99e81c5bb7d903f6bfea343d7d7b190120d07cc51e653b", "SHA-256 of 0 to 300 bytes");
    CHECK(to_hex(sha256(pattern(2296976))) == "124b9baf259044b2508f365706241b71b3b7adf98492ef78bb52b2bf72d50331", "SHA-256 of a firmware image");
  }

  // updates from published releases: only an image matching the release file installs
  {
    std::string image(5000, 'x'), served_image = image, release;
    auto make_release = [&](const std::string& version, const std::string& sh) {
      release = "{\"version\":\"" + version + "\",\"url\":\"https://media.example/fw/lawnbreak.bin\",\"size\":" +
                std::to_string(image.size()) + ",\"sha256\":\"" + sh + "\",\"notes\":\"Faster\",\"page\":\"https://example/notes\"}";
    };
    const std::string good = to_hex(sha256(image));
    Api up(ctl, [] { return std::string(); }, [](const std::string&) {}, "<html>", "lb-test03");
    up.set_version("1.0.0+aaa");
    up.set_release_source("rel.example", "/release.json");
    std::string asked;
    up.set_weather_fetch([&](const std::string& host, const std::string& path, std::string& body, std::string&) { asked = host + path; body = release; return true; });
    up.set_download([&](const std::string& host, const std::string& path, std::string& body, std::string&) { asked = host + path; body = served_image; return true; });
    int installs = 0;
    up.set_updater([&](const std::string& img, std::string& v, std::string&) { installs++; v = "1.1.0+bbb"; return img == image; });
    std::string err;
    make_release("1.1.0+bbb", good);
    CHECK(up.check_release(err) && asked == "rel.example/release.json" && up.latest_release().version == "1.1.0+bbb" &&
              up.handle("GET", "/api/update", "").body.find("\"available\":true") != std::string::npos, "a signed release is offered");
    make_release("1.1.0+bbb", "not-a-hash");
    CHECK(!up.check_release(err) && err.find("incomplete") != std::string::npos, "a release file without a hash is refused");
    make_release("1.1.0+bbb", good);
    served_image[100] = 'y';
    CHECK(!up.install_release("Owner", err) && installs == 0 && err.find("doesn't match") != std::string::npos, "a damaged download isn't installed");
    served_image = image;
    CHECK(up.install_release("Owner", err) && asked == "media.example/fw/lawnbreak.bin" && installs == 1, "a good one downloads and installs");
    Api same(ctl, [] { return std::string(); }, [](const std::string&) {}, "<html>", "lb-test04");
    same.set_version("1.1.0+bbb");
    same.set_release_source("rel.example", "/release.json");
    same.set_weather_fetch([&](const std::string&, const std::string&, std::string& body, std::string&) { body = release; return true; });
    same.set_download([&](const std::string&, const std::string&, std::string& body, std::string&) { body = image; return true; });
    same.set_updater([&](const std::string&, std::string&, std::string&) { installs++; return true; });
    CHECK(!same.install_release("Owner", err) && err == "already up to date" && installs == 1, "nothing to install when it's current");
    bool listed = false;
    for (auto& m : same.esphome_list()) listed |= m.first == esphome::ListEntitiesUpdateResponse;
    CHECK(listed, "Home Assistant gets a firmware update entity");
    // an older release (a stale check) is never offered or installed
    same.set_version("1.2.0+ccc");
    CHECK(same.check_release(err) && same.handle("GET", "/api/update", "").body.find("\"available\":false") != std::string::npos,
          "an older release isn't offered");
    CHECK(!same.install_release("Owner", err) && err == "already up to date" && installs == 1, "an older release isn't installed");
    CHECK(Api::newer_version("0.1.1+aaa", "0.1.0+zzz") && Api::newer_version("0.10.0", "0.9.9") && !Api::newer_version("0.1.0+bbb", "0.1.0+aaa") &&
              !Api::newer_version("0.1.0", "0.1.1+x") && Api::newer_version("1.0", "0.9.9+x"),
          "versions compare by their numbers, not the commit");
  }

  // the web page password's PBKDF2 (the fast version gives the same answers: RFC 7914's vectors, and a long key)
  {
    std::string salt16;
    for (int i = 0; i < 16; i++) salt16.push_back(char(i));
    CHECK(to_hex(pbkdf2_sha256("passwd", "salt", 1)) == "55ac046e56e3089fec1691c22544b605f94185216dde0465e68b9d57c20dacbc" &&
              to_hex(pbkdf2_sha256("Password", "NaCl", 80000)) == "4ddcd8f60b98be21830cee5ef22701f9641a4418d04c0414aeff08876b34ab56" &&
              to_hex(pbkdf2_sha256(std::string(70, 'x'), salt16, 20000)) == "95f1ef78035eb602712836c21580aa86f302a054bfd2f375bb6e36f4bcba9232",
          "PBKDF2-HMAC-SHA256 matches the published vectors");
  }

  // the schedule as a calendar, and the Home Assistant extras built on it
  {
    struct tm mon{};
    mon.tm_year = 2026 - 1900; mon.tm_mon = 11; mon.tm_mday = 14; mon.tm_hour = 5; mon.tm_min = 0; mon.tm_isdst = -1;   // Monday 5:00
    int64_t cnow = int64_t(mktime(&mon));
    std::string cs;
    std::string hist = std::to_string(cnow - 86400 + 2 * 3600) + "\t900\t10\tA\tschedule\t\n" + std::to_string(cnow - 86400 + 2 * 3600 + 900) + "\t600\t11\tA\tschedule\t\n" +
                       std::to_string(cnow - 2 * 86400) + "\t0\t0\tskip\tweather\t9 mm of rain in the last day\n";
    Api cal(ctl, [] { return std::string("name\tHome\n"); }, [&](const std::string& x) { cs = x; }, "<html>", "lb-test01");
    cal.set_clock([&] { return cnow; });
    cal.set_history_store([&] { return hist; }, [](const std::string&) {});
    cal.handle("PUT", "/api/rain-delay", "{\"days\":0}");
    wait_for([&] { return ctl.status().rain_delay_days == 0 && ctl.status().dial_auto; });
    cal.handle("PUT", "/api/programs/A", "{\"mode\":\"custom\",\"days\":[false,true,false,true,false,true,true],\"starts\":[\"07:00\"]}");
    cal.handle("PUT", "/api/programs/A/meta", "{\"name\":\"Back lawn\"}");
    auto plan = cal.planned_runs(cnow, 7);
    std::vector<Api::Planned> a;
    for (auto& r : plan) if (r.program == 0) a.push_back(r);
    CHECK(a.size() == 4 && a[0].start == cnow + 2 * 3600 && a[0].title == "Back lawn", "A planned Mon, Wed, Fri, Sat at 7:00");
    CHECK(!a.empty() && a[0].end - a[0].start > 0 && std::find(a[0].zones.begin(), a[0].zones.end(), 10) != a[0].zones.end(), "with its length and zones");
    cal.handle("PUT", "/api/rain-delay", "{\"days\":2}");
    wait_for([&] { return ctl.status().rain_delay_days == 2; });
    a.clear();
    for (auto& r : cal.planned_runs(cnow, 7)) if (r.program == 0) a.push_back(r);
    CHECK(!a.empty() && a[0].start == cnow + 2 * 86400 + 2 * 3600, "a 2-day rain delay: the first is Wednesday's");
    cal.handle("PUT", "/api/rain-delay", "{\"days\":0}");
    wait_for([&] { return ctl.status().rain_delay_days == 0; });

    Response r = cal.handle("GET", "/api/calendar.ics", "");
    CHECK(r.status == 200 && r.type.find("text/calendar") != std::string::npos && r.body.find("BEGIN:VCALENDAR\r\n") == 0 &&
              r.body.find("X-WR-CALNAME:Home watering\r\n") != std::string::npos, "the feed: an iCalendar, named after the controller");
    CHECK(r.body.find("SUMMARY:💧 Back lawn\r\n") != std::string::npos, "planned waterings ahead");
    CHECK(r.body.find("SUMMARY:✓ Back lawn\r\n") != std::string::npos && r.body.find("DESCRIPTION:Watered on schedule: Zone 10\\, Zone 11.") != std::string::npos,
          "yesterday's run, both zones as one event, commas escaped");
    CHECK(r.body.find("SUMMARY:🌧 Watering skipped: 9 mm of rain in the last day\r\n") != std::string::npos, "and the weather skip");
    bool folded = true;
    for (size_t at = 0, nl; (nl = r.body.find("\r\n", at)) != std::string::npos; at = nl + 2) folded &= nl - at <= 75;
    CHECK(folded, "no line over 75 octets");

    // claimed: the feed needs its key, by login or in the link
    Phone owner6;
    std::string store6 = "name\tHome\ngrant\t" + owner6.key() + "\towner\t\t0\t\t0\tNick\n";
    Api calc(ctl, [&] { return store6; }, [&](const std::string& x) { store6 = x; }, "<html>", "lb-test01");
    calc.set_clock([&] { return cnow; });
    CHECK(calc.handle("GET", "/api/calendar.ics", "").status == 401, "claimed: no key, no calendar");
    r = calc.handle("GET", "/api/calendar", "", owner6.sign("GET", "/api/calendar", "", cnow));
    std::string key;
    CHECK(r.status == 200 && json::get_string(r.body, "key", key) && key.size() == 32, "the owner sees the key");
    CHECK(calc.handle("GET", "/api/calendar.ics?key=" + key, "").status == 200, "with ?key=, a calendar app gets it");
    CHECK(calc.handle("GET", "/api/calendar.ics", "", {{"authorization", "Basic " + base64("lawnbreak:" + key)}}).status == 200,
          "Home Assistant's login (Basic) works too");
    CHECK(calc.handle("GET", "/api/calendar.ics?key=nope", "").status == 401, "a wrong key doesn't");
    r = calc.handle("POST", "/api/calendar/reset", "", owner6.sign("POST", "/api/calendar/reset", "", cnow + 1));
    CHECK(r.status == 200 && calc.handle("GET", "/api/calendar.ics?key=" + key, "").status == 401, "reset: the old key stops working");

    // Home Assistant extras
    cal.handle("PUT", "/api/mqtt", "{\"enabled\":true,\"host\":\"ha.local\",\"role\":\"operator\"}");
    auto disc = cal.mqtt_discovery();
    auto has = [&](const std::string& t) { for (auto& d : disc) if (d.first == t) return true; return false; };
    std::string st = cal.mqtt_state();
    CHECK(has("homeassistant/sensor/lawnbreak_lb_test01/next_watering/config") && st.find("\"next_title\":\"Back lawn\"") != std::string::npos,
          "Next watering sensor: Back lawn");
    CHECK(has("homeassistant/event/lawnbreak_lb_test01/watering/config"), "watering events entity");
    CHECK(!has("homeassistant/sensor/lawnbreak_lb_test01/water_used/config"), "no flow rates: no water meter");
    cal.handle("PUT", "/api/zones/10/flow", "{\"lpm\":30}");
    disc = cal.mqtt_discovery();
    CHECK(has("homeassistant/sensor/lawnbreak_lb_test01/water_used/config"), "with a flow rate: a water meter for the Energy dashboard");
    CHECK(!has("homeassistant/switch/lawnbreak_lb_test01/pause_A/config"), "operator: no pause switches");
    cal.handle("PUT", "/api/mqtt", "{\"role\":\"manager\"}");
    disc = cal.mqtt_discovery();
    CHECK(has("homeassistant/switch/lawnbreak_lb_test01/pause_A/config") && has("homeassistant/switch/lawnbreak_lb_test01/weather_skip/config"),
          "manager: pause and weather switches");
    cal.mqtt_command("lawnbreak/lb-test01/program/A/pause", "ON");
    CHECK(cal.mqtt_state().find("\"paused\":[\"A\"]") != std::string::npos, "paused from Home Assistant");
    cal.mqtt_command("lawnbreak/lb-test01/program/A/pause", "OFF");
    CHECK(cal.mqtt_state().find("\"paused\":[]") != std::string::npos, "and resumed");
    cal.take_mqtt_events();
    cal.handle("POST", "/api/stop", "");
    wait_for([&] { return ctl.status().active.empty(); });
    cal.history_tick();
    cal.handle("POST", "/api/zones/10/run", "{\"minutes\":2}");
    wait_for([&] { return !ctl.status().active.empty(); });
    cal.history_tick();
    cnow += 60;
    cal.handle("POST", "/api/stop", "");
    wait_for([&] { return ctl.status().active.empty(); });
    cal.history_tick();
    auto ev = cal.take_mqtt_events();
    CHECK(ev.size() == 2 && ev[0].find("\"event_type\":\"started\",\"zone\":10") != std::string::npos &&
              ev[1].find("\"event_type\":\"finished\"") != std::string::npos, "started and finished events");
    CHECK(cal.mqtt_state().find("\"water_total\":30.0") != std::string::npos && cs.find("wtotal\t30.0\n") != std::string::npos,
          "a minute at 30 L/min: 30 litres on the meter, kept");
  }

  // the controller's clock: the sim's says 11:30 on 2026-11-25; the module's is two days on, at 7:20 local time
  {
    std::tm want{};
    want.tm_year = 2026 - 1900; want.tm_mon = 10; want.tm_mday = 27; want.tm_hour = 7; want.tm_min = 20; want.tm_isdst = -1;
    int64_t cnow = int64_t(mktime(&want));
    Api ck(ctl, [] { return std::string("name\tHome\n"); }, [](const std::string&) {}, "<html>", "lb-test01");
    ck.set_clock([&] { return cnow; });
    wait_for([&] { return ctl.status().active.empty(); });
    ck.clock_tick();   // the first look, right after start: the module the owner restarted waited ten minutes here
    CHECK(sim.clock_day == 27, "set on the first look once connected");
    CHECK(sim.clock_day == 27 && sim.clock_month == 11 && sim.clock_year == 2026, "the date is set");
    CHECK(wait_for([&] { return ctl.status().time.rfind("07:", 0) == 0 && ctl.status().date == "2026-11-27"; }),
          "and the time; read back from the controller");
    CHECK(ck.handle("GET", "/api/activity", "").body.find("Set the controller's clock to 07:20 (it was 44 h slow)") != std::string::npos,
          "in the activity log, with how far off it was");
    // not again within the hour, and never mid-run
    sim.clock_day = 1;
    cnow += 1200;
    ck.clock_tick();
    CHECK(sim.clock_day == 1, "not again within the hour");
    ck.handle("POST", "/api/zones/2/run", "{\"minutes\":5}");
    wait_for([&] { return !ctl.status().active.empty(); });
    cnow += 3600;
    ck.clock_tick();
    CHECK(sim.clock_day == 1, "not while watering");
    ck.handle("POST", "/api/stop", "");
    wait_for([&] { return ctl.status().active.empty(); });
    CHECK(ck.handle("PUT", "/api/clock", "{\"sync\":false}").status == 200 && ck.handle("GET", "/api/clock", "").body.find("\"sync\":false") != std::string::npos,
          "and it can be turned off");
    cnow += 3600;
    ck.clock_tick();
    CHECK(sim.clock_day == 1, "off: left alone");
    sim.clock_day = 25;
    // the owner's time zone, by name: India (UTC+5:30, no daylight saving), whatever this machine's zone is
    CHECK(ck.handle("PUT", "/api/clock", "{\"tz\":\"Atlantis/Nowhere\"}").status == 400, "an unknown zone is refused");
    CHECK(ck.handle("PUT", "/api/clock", "{\"sync\":true,\"tz\":\"Asia/Kolkata\"}").status == 200 &&
              ck.handle("GET", "/api/clock", "").body.find("\"tz\":\"Asia/Kolkata\",\"zone_now\":\"IST\"") != std::string::npos,
          "set by name; the module's clock now calls it IST");
    cnow = 1795700000 - 1795700000 % 86400 + 6 * 3600;   // 06:00 UTC: 11:30 in India
    ck.clock_tick();
    CHECK(wait_for([&] { return ctl.status().time.rfind("11:3", 0) == 0; }), "the controller is set to India's 11:30");
    CHECK(ck.handle("PUT", "/api/clock", "{\"tz\":\"\"}").status == 200 && ck.handle("GET", "/api/clock", "").body.find("\"tz\":\"\"") != std::string::npos,
          "and back to the device's own zone");
  }

  // Keep dry: a party on the back lawn (zones 10 and 11). Program A waters 10, 11, 12, 13 in turn (the sim's real
  // run times): inside the window its protected zones are skipped and the rest still water; manual runs aren't touched;
  // with every zone protected, the run stops.
  {
    int64_t dnow = 1795700000;
    std::string ds;
    Api dk(ctl, [] { return std::string("name\tHome\n"); }, [&](const std::string& x) { ds = x; }, "<html>", "lb-test01");
    dk.set_clock([&] { return dnow; });
    dk.handle("POST", "/api/stop", "");
    wait_for([&] { return ctl.status().active.empty(); });
    std::string ev = "{\"label\":\"Party\",\"start\":" + std::to_string(dnow + 3600) + ",\"end\":" + std::to_string(dnow + 7200) +
                     ",\"before_s\":7200,\"zones\":\"10,11\"}";
    Response r = dk.handle("POST", "/api/dry/preview", ev);
    CHECK(r.status == 200 && r.body.find("\"active\":true") != std::string::npos && r.body.find("\"skips\":[") != std::string::npos,
          "a preview: open now (two hours before), with what it would skip");
    CHECK(dk.handle("GET", "/api/dry", "").body == "{\"events\":[]}", "a preview saves nothing");
    CHECK(dk.handle("POST", "/api/dry", "{\"label\":\"x\",\"start\":5,\"end\":4}").status == 400, "an end before the start is refused");
    r = dk.handle("POST", "/api/dry", ev);
    CHECK(r.status == 200 && ds.find("dry\t") != std::string::npos && ds.find("\t10,11\tParty\n") != std::string::npos, "saved");
    CHECK(dk.status_json().find("\"dry\":{\"id\":") != std::string::npos && dk.status_json().find("\"label\":\"Party\"") != std::string::npos,
          "the status says it's keeping dry");

    CHECK(dk.handle("POST", "/api/programs/A/run", "").status == 200, "program A starts (zone 10 first)");
    CHECK(wait_for([&] { Status t = ctl.status(); return !t.queue.empty() && t.queue[0].zone == 10 && t.queue[0].program == 1; }),
          "zone 10 watering, for program A");
    dk.dry_tick();
    CHECK(wait_for([&] { Status t = ctl.status(); return !t.queue.empty() && t.queue[0].zone == 11; }), "zone 10 skipped: on to zone 11");
    dk.dry_tick();
    CHECK(wait_for([&] { Status t = ctl.status(); return !t.queue.empty() && t.queue[0].zone == 12; }), "zone 11 skipped too: on to zone 12");
    dk.dry_tick();
    CHECK(wait_for([&] { Status t = ctl.status(); return !t.queue.empty() && t.queue[0].zone == 12; }), "zone 12 isn't protected: it waters");
    std::string act = dk.handle("GET", "/api/activity", "").body;
    CHECK(act.find("Kept dry for Party: skipped Zone 10 (Program A)") != std::string::npos, "the activity log says what was skipped");

    dk.handle("POST", "/api/stop", "");
    wait_for([&] { return ctl.status().active.empty(); });
    CHECK(dk.handle("POST", "/api/zones/10/run", "{\"minutes\":2}").status == 200, "a manual run of zone 10");
    CHECK(wait_for([&] { Status t = ctl.status(); return !t.queue.empty() && t.queue[0].zone == 10; }), "watering");
    dk.dry_tick();
    CHECK(wait_for([&] { Status t = ctl.status(); return !t.queue.empty() && t.queue[0].zone == 10; }), "left alone: someone meant it");

    dk.handle("POST", "/api/stop", "");
    wait_for([&] { return ctl.status().active.empty(); });
    std::string id = r.body.substr(r.body.find("\"id\":\"") + 6, 8);
    CHECK(dk.handle("DELETE", "/api/dry/" + id, "").status == 200 && dk.status_json().find("\"dry\":") == std::string::npos, "removed");
    dnow += 30;
    CHECK(dk.handle("POST", "/api/dry", "{\"label\":\"Wedding\",\"start\":" + std::to_string(dnow) + ",\"end\":" + std::to_string(dnow + 3600) + "}").status == 200,
          "a whole-lawn event");
    dk.handle("POST", "/api/programs/A/run", "");
    CHECK(wait_for([&] { Status t = ctl.status(); return !t.queue.empty() && t.queue[0].program == 1; }), "program A running");
    dk.dry_tick();
    CHECK(wait_for([&] { return ctl.status().active.empty(); }), "every zone protected: the run stops");
    CHECK(dk.handle("GET", "/api/activity", "").body.find("Kept dry for Wedding: skipped Zone 10 (Program A), the rest of the run too") != std::string::npos,
          "and says so");
    {
      Api again(ctl, [&] { return ds; }, [](const std::string&) {}, "<html>", "lb-test01");
      again.set_clock([&] { return dnow; });
      CHECK(again.handle("GET", "/api/dry", "").body.find("\"label\":\"Wedding\"") != std::string::npos, "events survive a restart");
    }
  }

  // the web page's password: claimed at the dial, logged in, limited like anyone, reset at the dial
  {
    int64_t wnow = 1795700000;
    std::string ws;
    Api web(ctl, [] { return std::string("name\tHome\n"); }, [&](const std::string& x) { ws = x; }, "<html>", "lb-test01");
    web.set_clock([&] { return wnow; });
    auto bearer = [](const std::string& t) { return std::map<std::string, std::string>{{"authorization", "Bearer " + t}}; };
    CHECK(web.handle("GET", "/api/web", "").body.find("\"password_set\":false,\"claimed\":false") != std::string::npos, "no password, unclaimed");
    CHECK(web.handle("POST", "/api/web/setup", "{\"password\":\"abc\"}").status == 400, "too short a password is refused");
    Response r = web.handle("POST", "/api/web/setup", "{\"password\":\"garden-hose\"}");
    CHECK(r.status == 200 && r.body.find("\"turns_left\":1") != std::string::npos, "setting a password: turn the dial once");
    sim.dial_off = true;
    wait_for([&] { return web.handle("GET", "/api/claim", "").body.find("turn_back") != std::string::npos; }, 5000);
    sim.dial_off = false;
    CHECK(wait_for([&] { return web.handle("GET", "/api/web", "").body.find("\"password_set\":true,\"claimed\":true") != std::string::npos; }, 5000),
          "dial back to AUTO: claimed by the web page");
    CHECK(ws.find("webpw\t") != std::string::npos && ws.find("garden-hose") == std::string::npos, "the password is stored stretched, never as typed");
    CHECK(web.handle("GET", "/api/status", "").status == 401, "claimed: no login, no status");
    CHECK(web.handle("POST", "/api/web/login", "{\"password\":\"wrong\"}").status == 401, "a wrong password");
    r = web.handle("POST", "/api/web/login", "{\"password\":\"garden-hose\"}");
    std::string tok;
    CHECK(r.status == 200 && json::get_string(r.body, "token", tok) && tok.size() == 32 && r.body.find("\"role\":\"owner\"") != std::string::npos,
          "the right one: a session, as owner");
    CHECK(web.handle("GET", "/api/status", "", bearer(tok)).status == 200, "logged in: the status");
    CHECK(web.authorize_events("/api/events?session=" + tok, {}).status == 200 && web.authorize_events("/api/events", {}).status == 401,
          "the live view with the session in its URL (EventSource can't send headers)");
    CHECK(web.handle("PUT", "/api/programs/A", "{\"seasonal_pct\":100}", bearer(tok)).status == 200, "an owner session edits programs");
    CHECK(web.handle("GET", "/api/activity", "", bearer(tok)).body.find("\"who\":\"Web page\",\"what\":\"Claimed this controller from the web page\"") != std::string::npos,
          "in the activity log");
    // guessing: five wrong, then a minute's pause even for the right one
    for (int i = 0; i < 5; i++) web.handle("POST", "/api/web/login", "{\"password\":\"guess\"}");
    CHECK(web.handle("POST", "/api/web/login", "{\"password\":\"garden-hose\"}").status == 429, "five wrong guesses: locked for a minute");
    wnow += 61;
    CHECK(web.handle("POST", "/api/web/login", "{\"password\":\"garden-hose\"}").status == 200, "then it works again");
    {
      std::string act = web.handle("GET", "/api/activity", "", bearer(tok)).body;
      size_t logins = 0;
      for (size_t i = act.find("Logged in on the web page"); i != std::string::npos; i = act.find("Logged in on the web page", i + 1)) logins++;
      CHECK(logins == 1 && act.find("Five wrong passwords on the web page") != std::string::npos,
            "three logins in a minute: one entry; five wrong passwords: one entry");
    }
    // log out
    web.handle("POST", "/api/web/logout", "", bearer(tok));
    CHECK(web.handle("GET", "/api/status", "", bearer(tok)).status == 401, "logged out: the session is gone");
    // forgot it: three turns at the controller
    r = web.handle("POST", "/api/web/reset", "{\"password\":\"new-sprinkler\"}");
    CHECK(r.status == 200 && r.body.find("\"turns_left\":3") != std::string::npos, "forgot the password: three turns");
    for (int i = 0; i < 3; i++) {
      sim.dial_off = true;
      wait_for([&] { return web.handle("GET", "/api/claim", "").body.find("turn_back") != std::string::npos; }, 5000);
      sim.dial_off = false;
      wait_for([&] { return web.handle("GET", "/api/claim", "").body.find("turn_off") != std::string::npos ||
                            web.handle("GET", "/api/claim", "").body.find("\"stage\":\"claimed\"") != std::string::npos; }, 5000);
    }
    CHECK(wait_for([&] { return web.handle("POST", "/api/web/login", "{\"password\":\"new-sprinkler\"}").status == 200; }, 5000),
          "the new password works");
    CHECK(web.handle("POST", "/api/web/login", "{\"password\":\"garden-hose\"}").status == 401, "the old one doesn't");
    // the owner (a phone) limits the web page to operator: it can water, not edit programs
    Phone own;
    std::string st7 = "name\tHome\ngrant\t" + own.key() + "\towner\t\t0\t\t0\tNick\n";
    Api app(ctl, [&] { return st7; }, [&](const std::string& x) { st7 = x; }, "<html>", "lb-test01");
    app.set_clock([&] { return wnow; });
    {   // moving to another module (core/api_backup.cpp)
      Phone stranger;
      std::string tpriv, tpub, sealed, plain, box, wrote, wrote_h, wrote_a;
      p256_keypair(tpriv, tpub);
      std::string olds = "name\tSmith\n4\tRoses\nrelay\twss://r.example\t00ff\twss://r.example\nvalve\t7\t2\t10.0000000\t20.0000000\t4.5\t99\t0\tBy the gate\tphone\t\ngrant\t" + own.key() + "\towner\t\t0\t\t0\tNick\n";
      std::string news = "grant\t" + stranger.key() + "\towner\t\t0\t\t0\tNew phone\n";
      Api a(ctl, [&] { return olds; }, [&](const std::string& x) { olds = x; }, "<html>", "lb-0000000000aa");
      a.set_clock([&] { return wnow; });
      a.set_history_store([] { return std::string("100\t60\t4\tA\tschedule\t\n"); }, [](const std::string&) {});
      std::string ask = "{\"to\":\"" + to_hex(tpub) + "\"}";
      CHECK(a.handle("POST", "/api/backup", ask).status == 401 && a.handle("POST", "/api/backup", ask, stranger.sign("POST", "/api/backup", ask, wnow)).status >= 401, "backup: owners only");
      CHECK(a.handle("POST", "/api/backup", "{\"to\":\"00\"}", own.sign("POST", "/api/backup", "{\"to\":\"00\"}", wnow)).status == 400, "backup: needs a key to seal to");
      r = a.handle("POST", "/api/backup", ask, own.sign("POST", "/api/backup", ask, wnow));
      CHECK(r.status == 200 && r.body.find("Roses") == std::string::npos && json::get_string(r.body, "sealed", sealed) &&
            open_sealed(tpriv, tpub, sealed, plain, Api::kMaxRestore) && plain.find("Roses") != std::string::npos, "backup: everything, sealed to the phone");
      {
        std::string open_state = "";
        Api u(ctl, [&] { return open_state; }, [&](const std::string& x) { open_state = x; }, "<html>", "lb-0000000000cc");
        u.set_restorer([](const std::string&, const std::string&, const std::string&, std::string&) { return true; });
        CHECK(u.handle("POST", "/api/restore", "{}").status == 409 && u.handle("POST", "/api/backup", ask).status == 409, "restore: not before it's claimed at the controller");
      }
      Api b(ctl, [&] { return news; }, [&](const std::string& x) { news = x; }, "<html>", "lb-0000000000bb");
      b.set_clock([&] { return wnow; });
      auto restore = [&](const std::string& body) { return b.handle("POST", "/api/restore", body, stranger.sign("POST", "/api/restore", body, wnow)); };
      auto to_b = [&](const std::string& what) {
        std::string pub;
        json::get_string(b.handle("GET", "/api/info", "").body, "box", box);
        from_hex(box, pub);
        return "{\"sealed\":\"" + seal_for(pub, what) + "\"}";
      };
      CHECK(restore(to_b(plain)).status == 501 && b.handle("GET", "/api/info", "").body.find("\"restore\"") == std::string::npos, "restore: only where the platform can");
      bool room = false;
      b.set_restorer([&](const std::string& s, const std::string& h, const std::string& ac, std::string& err) {
        if (!room) { err = "no room"; return false; }
        wrote = s, wrote_h = h, wrote_a = ac;
        return true;
      });
      CHECK(restore("{\"sealed\":\"" + sealed + "\"}").status == 400 && restore(to_b("{\"backup\":1,\"state\":\"name\\tx\\n\"}")).status == 400 &&
            restore(to_b("{\"backup\":2,\"state\":\"\"}")).status == 409, "restore: for another module, incomplete, or newer: refused");
      CHECK(restore(to_b(plain)).status == 503, "restore: no room: refused");
      b.handle("PUT", "/api/zones/1", "{\"name\":\"Still me\"}", stranger.sign("PUT", "/api/zones/1", "{\"name\":\"Still me\"}", wnow));
      CHECK(news.find("Still me") != std::string::npos, "restore: refused, it carries on as itself");
      room = true;
      r = restore(to_b(plain));
      CHECK(r.status == 200 && r.body.find("lb-0000000000aa") != std::string::npos && wrote_h == "100\t60\t4\tA\tschedule\t\n" &&
            wrote_a.find("Moved to this module from a backup") != std::string::npos, "restore: taken on, history and activity too");
      wnow++;
      b.handle("PUT", "/api/zones/1", "{\"name\":\"Too late\"}", stranger.sign("PUT", "/api/zones/1", "{\"name\":\"Too late\"}", wnow));
      CHECK(news.find("Too late") == std::string::npos, "restore: nothing written over it before the restart");
      // after the restart
      CHECK(Api::saved_id(wrote, "lb-0000000000bb") == "lb-0000000000aa" && Api::saved_id("name\tx\n", "lb-0000000000bb") == "lb-0000000000bb" &&
            Api::saved_id("modid\t../x\n", "own") == "own", "restore: the platform learns the id it took on");
      Api c(ctl, [&] { return wrote; }, [&](const std::string& x) { wrote = x; }, "<html>", "lb-0000000000bb");
      c.set_clock([&] { return wnow; });
      std::string was = a.handle("GET", "/api/info", "").body, is = c.handle("GET", "/api/info", "").body, boxa, boxc;
      json::get_string(was, "box", boxa);
      json::get_string(is, "box", boxc);
      CHECK(is.find("\"id\":\"lb-0000000000aa\",\"name\":\"Smith\"") != std::string::npos && !boxa.empty() && boxa == boxc && c.relay_token() == "00ff",
            "restore: the same id, name, key and relay token to every phone");
      CHECK(c.handle("GET", "/api/valves", "", own.sign("GET", "/api/valves", "", wnow)).body == a.handle("GET", "/api/valves", "", own.sign("GET", "/api/valves", "", wnow + 1)).body,
            "restore: phones that had access still do, and see the same");
      CHECK(c.handle("GET", "/api/grants", "", stranger.sign("GET", "/api/grants", "", wnow)).status == 200, "restore: the phone that did it has access");
      c.handle("PUT", "/api/zones/1", "{\"name\":\"Later\"}", own.sign("PUT", "/api/zones/1", "{\"name\":\"Later\"}", wnow));
      CHECK(wrote.find("Later") != std::string::npos && Api::saved_id(wrote, "x") == "lb-0000000000aa", "restore: the id stays through later changes");
    }
    std::string pb = "{\"password\":\"for-maria\",\"role\":\"operator\"}";
    CHECK(app.handle("PUT", "/api/web", pb, own.sign("PUT", "/api/web", pb, wnow)).status == 200, "the owner turns on the web page as operator");
    CHECK(app.handle("PUT", "/api/web", pb).status == 401, "...which needs the owner");
    r = app.handle("POST", "/api/web/login", "{\"password\":\"for-maria\"}");
    std::string t2;
    json::get_string(r.body, "token", t2);
    CHECK(app.handle("POST", "/api/zones/2/run", "{\"minutes\":1}", bearer(t2)).status == 200, "operator web page waters");
    CHECK(app.handle("PUT", "/api/programs/A", "{\"seasonal_pct\":90}", bearer(t2)).status == 403, "but can't edit programs");
    app.handle("POST", "/api/stop", "", bearer(t2));
    // API keys for integrations: made by an owner, a bearer token, limited like anyone, removed like anyone
    {
      std::string kb = "{\"name\":\"Homebridge\",\"role\":\"operator\",\"zones\":\"2,3\"}";
      CHECK(app.handle("POST", "/api/keys", kb, bearer(t2)).status == 403, "an operator can't make API keys");
      CHECK(app.handle("POST", "/api/keys", "{\"name\":\"x\",\"role\":\"owner\"}", own.sign("POST", "/api/keys", "{\"name\":\"x\",\"role\":\"owner\"}", wnow)).status == 400,
            "a key can't be an owner");
      r = app.handle("POST", "/api/keys", kb, own.sign("POST", "/api/keys", kb, wnow));
      std::string key;
      CHECK(r.status == 200 && json::get_string(r.body, "token", key) && key.size() == 36 && key.compare(0, 4, "lbk_") == 0 &&
                r.body.find("\"kind\":\"key\"") != std::string::npos, "the owner makes one: lbk_ + 32 hex, once");
      CHECK(st7.find(key) == std::string::npos, "only its hash is stored");
      CHECK(app.handle("GET", "/api/status", "", bearer(key)).status == 200, "the key reads the status");
      CHECK(app.authorize_events("/api/events?api_key=" + key, {}).status == 200, "and the live stream, by URL");
      CHECK(app.handle("POST", "/api/zones/2/run", "{\"minutes\":1}", bearer(key)).status == 200, "waters its zones");
      app.handle("POST", "/api/stop", "", bearer(key));
      CHECK(app.handle("POST", "/api/zones/5/run", "{\"minutes\":1}", bearer(key)).status == 403, "not others");
      CHECK(app.handle("PUT", "/api/programs/A", "{\"seasonal_pct\":90}", bearer(key)).status == 403, "an operator key can't edit programs");
      std::string v1 = "{\"zones\":[2,5],\"lat\":10.5,\"lon\":20.5}", v2 = "{\"zones\":[6],\"lat\":11.5,\"lon\":21.5}";
      app.handle("POST", "/api/valves", v1, own.sign("POST", "/api/valves", v1, wnow));
      app.handle("POST", "/api/valves", v2, own.sign("POST", "/api/valves", v2, wnow));
      const std::string spot = "{\"lat\":33.25,\"lon\":-44.5}";
      CHECK(app.handle("PUT", "/api/valves/controller", spot, bearer(t2)).status == 403, "controller's place: an operator can't move it");
      CHECK(app.handle("PUT", "/api/valves/controller", spot, own.sign("PUT", "/api/valves/controller", spot, wnow)).body.find("33.25") != std::string::npos, "controller's place: the owner sets it");
      r = app.handle("GET", "/api/valves", "", bearer(key));
      CHECK(r.status == 200 && r.body.find("33.25") == std::string::npos, "controller's place: not for someone with only some zones");
      CHECK(r.status == 200 && r.body.find("\"zones\":[2],\"lat\":10.5") != std::string::npos && r.body.find("11.5") == std::string::npos,
            "valve boxes: limited to some zones, only theirs");
      CHECK(app.handle("GET", "/api/valves/2/photo", "", bearer(key)).body.find("no valve box") != std::string::npos &&
            app.handle("GET", "/api/valves/1/photo", "", bearer(key)).body.find("no valve box") == std::string::npos &&
            app.handle("GET", "/api/valves/1/photo", "").status == 401, "valve boxes: nor other boxes' photos");
      CHECK(app.handle("GET", "/api/valves", "").status == 401 && app.handle("POST", "/api/valves", v1, bearer(t2)).status == 403 &&
            app.handle("DELETE", "/api/valves/1", "", bearer(key)).status == 403, "valve boxes: nobody without access; an operator can't change them");
      CHECK(app.handle("GET", "/api/status", "", bearer("lbk_" + std::string(32, '0'))).status == 401, "a made-up key gets nothing");
      CHECK(app.handle("GET", "/api/activity", "", bearer(key)).body.find("\"who\":\"Homebridge\",\"what\":\"Ran ") != std::string::npos,
            "the activity log names it");
      std::string gl = app.handle("GET", "/api/grants", "", own.sign("GET", "/api/grants", "", wnow)).body;
      size_t at = gl.find("\"name\":\"Homebridge\"");
      std::string kid;
      if (at != std::string::npos) { size_t i = gl.rfind("\"id\":\"", at); kid = gl.substr(i + 6, 16); }
      CHECK(!kid.empty() && gl.find("\"kind\":\"phone\"") != std::string::npos, "listed with the phones, as a key");
      {
        Api restarted(ctl, [&] { return st7; }, [](const std::string&) {}, "<html>", "lb-test01");
        restarted.set_clock([&] { return wnow; });
        CHECK(restarted.handle("GET", "/api/status", "", bearer(key)).status == 200, "keys survive a restart");
      }
      std::string dp = "/api/grants/" + kid;
      CHECK(app.handle("DELETE", dp, "", own.sign("DELETE", dp, "", wnow)).status == 200 &&
                app.handle("GET", "/api/status", "", bearer(key)).status == 401, "removed: it stops working");
      std::string eb = "{\"name\":\"Short\",\"role\":\"viewer\",\"expires_days\":1}";
      r = app.handle("POST", "/api/keys", eb, own.sign("POST", "/api/keys", eb, wnow));
      std::string k2;
      json::get_string(r.body, "token", k2);
      wnow += 2 * 86400;
      CHECK(app.handle("GET", "/api/status", "", bearer(k2)).status == 401, "an expired key stops working");
    }
    // Wi-Fi on the ESP32: the password crosses the open setup network sealed to the module's key
    {
      std::string joined_ssid, joined_pw;
      std::mutex jm;
      Api::WifiHooks wh;
      wh.status = [] { return std::string("{\"joined\":false,\"own\":\"Lawnbreak-1A2B\",\"ip\":\"192.168.4.1\"}"); };
      wh.scan = [] { return std::string("[{\"ssid\":\"Home\",\"rssi\":-55,\"secure\":true}]"); };
      wh.join = [&](const std::string& ss, const std::string& pw, std::string&) { std::lock_guard<std::mutex> g(jm); joined_ssid = ss; joined_pw = pw; return true; };
      app.set_wifi(wh);
      std::string box;
      json::get_string(app.handle("GET", "/api/info", "").body, "box", box);
      std::string boxraw;
      from_hex(box, boxraw);
      std::string wb = "{\"ssid\":\"Home\",\"sealed\":\"" + seal_for(boxraw, "hunter2 ünï") + "\"}";
      CHECK(app.handle("PUT", "/api/wifi", wb, bearer(t2)).status == 403, "claimed: an operator can't move it to another network");
      CHECK(app.handle("PUT", "/api/wifi", wb).status == 401, "nor someone on its open network");
      CHECK(app.handle("PUT", "/api/wifi", wb, own.sign("PUT", "/api/wifi", wb, wnow)).status == 200, "the owner can");
      CHECK(wait_for([&] { std::lock_guard<std::mutex> g(jm); return joined_ssid == "Home"; }, 3000) && joined_pw == "hunter2 ünï",
            "the sealed password opened and reached the radio");
      CHECK(wait_for([&] { return app.handle("GET", "/api/wifi", "", bearer(t2)).body.find("\"note\":\"Joined Home\"") != std::string::npos; }, 3000),
            "the status says how it went");
      bool own_up = true;
      wh.done = [&] { own_up = false; };
      app.set_wifi(wh);
      app.set_captive([&] { return own_up; }, 300);
      r = app.handle("GET", "/hotspot-detect.html", "");
      CHECK(r.status == 302 && r.location == "http://192.168.4.1/" && r.body.empty(), "the setup network: a phone's internet check is sent to the page");
      CHECK(app.handle("GET", "/", "").status == 200, "which is the page itself");
      {
        std::thread late([&] { std::this_thread::sleep_for(std::chrono::milliseconds(120)); app.handle("POST", "/api/wifi/app", "{}"); });
        r = app.handle("GET", "/hotspot-detect.html", "");
        late.join();
        CHECK(r.status == 200 && r.body.find("<BODY>Success</BODY>") != std::string::npos, "the app joined: an iPhone's check waits for it, and no page pops up");
        CHECK(app.handle("GET", "/generate_204", "").status == 302, "other phones' checks still get the page");
      }
      CHECK(app.handle("POST", "/api/wifi/done", "{}").status == 200 && !own_up, "the phone is done: the setup network goes, whoever says so");
      CHECK(app.handle("GET", "/hotspot-detect.html", "").status == 404, "and there's no portal any more");
      app.set_captive(nullptr);
      {
        auto ask = [](uint8_t type, uint8_t* b) {   // apple.com, as a phone sends it (with an EDNS record on the end)
          const uint8_t q[] = {0x12, 0x34, 1, 0, 0, 1, 0, 0, 0, 0, 0, 1, 5, 'a', 'p', 'p', 'l', 'e', 3, 'c', 'o', 'm', 0, 0, type, 0, 1,
                               0, 0, 41, 4, 0xd0, 0, 0, 0, 0, 0, 0};
          memcpy(b, q, sizeof q);
          return captive_reply(b, sizeof q, 512);
        };
        uint8_t b[512];
        CHECK(ask(1, b) == 27 + 16 && b[7] == 1 && b[11] == 0 && b[39] == 192 && b[42] == 1 && b[0] == 0x12, "portal DNS: IPv4 is the module");
        CHECK(ask(28, b) == 27 && b[7] == 0 && (b[3] & 15) == 0, "portal DNS: IPv6 has no record, not a wrong one");
        CHECK(ask(65, b) == 27 && b[7] == 0, "nor HTTPS");
        CHECK(captive_reply(b, 27, 512) == 0 && captive_reply(b, 8, 512) == 0, "a reply or a scrap gets nothing");
        ask(1, b);
        b[2] = 1; b[12] = 60;
        CHECK(captive_reply(b, 27, 512) == 0, "nor a name that runs off the end");
      }
      {
        auto lit = [](Led l) { int n = 0; for (int t = 0; t < 12000; t += 50) n += led_on(l, t); return n * 50 / 12; };   // per thousand
        CHECK(lit(Led::Ok) < 30 && lit(Led::Ok) > 0 && lit(Led::Watering) > 900 && lit(Led::Setup) == 500 && lit(Led::Joining) == 500 &&
                  lit(Led::NoController) > lit(Led::Ok) && lit(Led::SetupWifi) == 200 && led_on(Led::Joining, 0) && !led_on(Led::Joining, 250), "the LED: a pattern for each state");
      }
      {   // setup over Bluetooth: the same requests, in pieces
        auto h = [&](const std::string& m, const std::string& p, const std::string& b, const Api::Headers& hd) { return app.handle(m, p, b, hd); };
        auto ask = [&](const std::string& s, size_t piece) {   // out in pieces, and the reply back in pieces
          BleMessage in, back;
          std::string reply;
          for (auto& x : ble_pieces(s, piece)) if (in.add(x.data(), x.size())) reply = ble_answer(in.take(), h);
          for (auto& x : ble_pieces(reply, piece)) if (back.add(x.data(), x.size())) return back.take();
          return std::string("nothing");
        };
        for (size_t piece : {size_t(20), size_t(182), size_t(509)})
          CHECK(ask("GET /api/info\n\n", piece) == "200\n" + app.handle("GET", "/api/info", "").body, "Bluetooth: info arrives whole, whatever the packet size");
        CHECK(ask("PUT /api/wifi\n\n" + wb, 182).rfind("401\n", 0) == 0, "Bluetooth: a claimed module's Wi-Fi isn't a stranger's to change");
        std::string signed_ = "PUT /api/wifi\n";
        for (auto& kv : own.sign("PUT", "/api/wifi", wb, wnow)) signed_ += kv.first + ": " + kv.second + "\n";
        { std::lock_guard<std::mutex> g(jm); joined_ssid.clear(); }
        CHECK(ask(signed_ + "\n" + wb, 182).rfind("200\n", 0) == 0, "its owner's is");
        CHECK(wait_for([&] { std::lock_guard<std::mutex> g(jm); return joined_ssid == "Home"; }, 3000), "and it joins");
        for (const char* no : {"GET /api/status", "POST /api/claim", "POST /api/stop", "POST /api/restore", "GET /api/wifi/../status"})
          CHECK(ask(std::string(no) + "\n\n{}", 182).rfind("403\n", 0) == 0, "Bluetooth sets up Wi-Fi and nothing else");
        CHECK(ask("junk", 20).rfind("400\n", 0) == 0 && ask("\n\n", 20).rfind("400\n", 0) == 0, "junk is refused");
        BleMessage m;
        std::string mid = std::string(1, '\0') + "x", first = "\x01" + std::string(1500, 'a'), more = std::string(1, '\0') + std::string(1500, 'a'), last = "\x02z";
        CHECK(!m.add(mid.data(), 2) && !m.add(last.data(), 2) && !m.add("", 0), "a piece with no start is dropped");
        CHECK(!m.add(first.data(), first.size()) && !m.add(more.data(), more.size()) && !m.add(last.data(), 2), "and so is one that's too long");
      }
      std::string other_priv, other_pub;
      p256_keypair(other_priv, other_pub);
      std::string bad = "{\"ssid\":\"Home\",\"sealed\":\"" + seal_for(other_pub, "x") + "\"}";
      CHECK(app.handle("PUT", "/api/wifi", bad, own.sign("PUT", "/api/wifi", bad, wnow)).status == 400, "sealed to another module: refused");
      CHECK(app.handle("GET", "/api/wifi/scan", "", bearer(t2)).body.find("\"ssid\":\"Home\"") != std::string::npos, "the networks it sees");
      // updates over Wi-Fi (the ESP32): owner only, the image goes to the platform
      std::string got_image;
      app.set_version("v0.1.0");
      app.set_updater([&](const std::string& img, std::string& v, std::string& err) {
        if (img.compare(0, 4, "LBFW") != 0) { err = "that's not Lawnbreak firmware"; return false; }
        got_image = img; v = "v0.2.0"; return true;
      });
      CHECK(app.handle("GET", "/api/info", "").body.find("\"version\":\"v0.1.0\",\"updates\":true") != std::string::npos, "info says the version, and that it updates");
      std::string img = "LBFW" + std::string(4096, 'x');
      CHECK(app.handle("POST", "/api/update", img, bearer(t2)).status == 403, "an operator can't update the firmware");
      CHECK(app.handle("POST", "/api/update", std::string(4096, 'y'), own.sign("POST", "/api/update", std::string(4096, 'y'), wnow)).status == 400, "not firmware: refused");
      r = app.handle("POST", "/api/update", img, own.sign("POST", "/api/update", img, wnow));
      CHECK(r.status == 200 && got_image == img && r.body.find("\"version\":\"v0.2.0\"") != std::string::npos, "the owner updates it");
      CHECK(app.handle("GET", "/api/activity", "", bearer(t2)).body.find("Updated the firmware to v0.2.0") != std::string::npos, "logged");
      app.set_updater(nullptr);
      app.set_wifi({});
      CHECK(app.handle("GET", "/api/wifi", "", bearer(t2)).body == "{\"managed\":false}", "on the Pi: the OS runs Wi-Fi");
    }
    std::string gp = "/api/grants/7765622d70616765";
    CHECK(app.handle("DELETE", gp, "", own.sign("DELETE", gp, "", wnow)).status == 200 &&
              app.handle("GET", "/api/status", "", bearer(t2)).status == 401, "removing the Web page member ends its access");
    // the owner lost their phone and has no app to hand: the page sets a password at the controller (three turns),
    // becomes an owner, and removes the lost phone
    r = app.handle("POST", "/api/web/reset", "{\"password\":\"lost-my-phone\"}");
    CHECK(r.status == 200 && r.body.find("\"turns_left\":3") != std::string::npos, "claimed by a phone, no page password: three turns from the page");
    for (int i = 0; i < 3; i++) {
      sim.dial_off = true;
      wait_for([&] { return app.handle("GET", "/api/claim", "").body.find("turn_back") != std::string::npos; }, 5000);
      sim.dial_off = false;
      wait_for([&] { return app.handle("GET", "/api/claim", "").body.find("turn_off") != std::string::npos ||
                            app.handle("GET", "/api/claim", "").body.find("\"stage\":\"claimed\"") != std::string::npos; }, 5000);
    }
    std::string t3;
    CHECK(wait_for([&] { r = app.handle("POST", "/api/web/login", "{\"password\":\"lost-my-phone\"}"); return r.status == 200; }, 5000) &&
              json::get_string(r.body, "token", t3) && r.body.find("\"role\":\"owner\"") != std::string::npos, "the page is an owner");
    std::string lost = "/api/grants/" + own.key().substr(0, 16);
    CHECK(app.handle("DELETE", lost, "", bearer(t3)).status == 200 && app.handle("GET", "/api/status", "", own.sign("GET", "/api/status", "", wnow)).status == 401,
          "and removes the lost phone");
    // reset access at the controller (handing over the house): everyone out, unclaimed, the yard's settings kept
    std::string calKey;
    json::get_string(app.handle("GET", "/api/calendar", "", bearer(t3)).body, "key", calKey);
    CHECK(app.handle("POST", "/api/web/unclaim", "").body.find("\"turns_left\":3") != std::string::npos, "reset access: three turns");
    for (int i = 0; i < 3; i++) {
      sim.dial_off = true;
      wait_for([&] { return app.handle("GET", "/api/claim", "").body.find("turn_back") != std::string::npos; }, 5000);
      sim.dial_off = false;
      wait_for([&] { return app.handle("GET", "/api/claim", "").body.find("turn_off") != std::string::npos ||
                            app.handle("GET", "/api/claim", "").body.find("\"claimed\":false") != std::string::npos; }, 5000);
    }
    CHECK(wait_for([&] { return app.handle("GET", "/api/web", "").body.find("\"password_set\":false,\"claimed\":false") != std::string::npos; }, 5000),
          "unclaimed, and the page password is gone");
    CHECK(app.handle("GET", "/api/status", "", bearer(t3)).status == 200 && app.handle("POST", "/api/web/login", "{\"password\":\"lost-my-phone\"}").status != 200,
          "open again like a new controller; the old password no longer logs in");
    std::string calKey2;
    json::get_string(app.handle("GET", "/api/calendar", "").body, "key", calKey2);
    CHECK(!calKey.empty() && calKey2 != calKey, "a new calendar link");
    CHECK(app.handle("GET", "/api/programs", "").status == 200 && st7.find("name\tHome") != std::string::npos, "the yard's settings stay");
    CHECK(app.handle("GET", "/api/activity", "").body.find("Reset access at the controller") != std::string::npos, "in the activity log");
  }

  sim.drop_session();   // like the LNK2 restarting: the ME3 goes back to Manchester
  CHECK(wait_for([&] { return !ctl.status().connected; }), "notices the session dropped");
  CHECK(wait_for([&] { return ctl.status().connected && sim.handshakes == 2; }, 5000), "reconnects with a fresh handshake");

  sim.unplugged = true;
  CHECK(wait_for([&] { return !ctl.status().connected; }), "notices the controller went quiet");
  r = api.handle("POST", "/api/stop", "");
  CHECK(r.status == 503, "commands while disconnected are a 503");
  sim.unplugged = false;
  CHECK(wait_for([&] { return ctl.status().connected; }, 8000), "comes back when the controller answers again");

  ctl.stop();
  th.join();
}

#include "compat.hpp"

// ---- smart watering (core/smart.cpp, core/api_smart.cpp)
// An Open-Meteo reply: hourly from `h0` for `hours`, with the given ET0 per day and wind by local hour.
static std::string smart_meteo(int64_t h0, int hours, double et0_day_mm, const std::function<double(int64_t)>& wind_kmh,
                               const std::function<double(int64_t)>& rain_mm = nullptr, const std::function<double(int64_t)>& temp_c = nullptr) {
  std::string t, r, tc, w, e;
  for (int i = 0; i < hours; i++) {
    int64_t h = h0 + int64_t(i) * 3600;
    std::string sep = i ? "," : "";
    t += sep + std::to_string(h);
    r += sep + (rain_mm ? std::to_string(rain_mm(h)) : "0");
    tc += sep + (temp_c ? std::to_string(temp_c(h)) : "30");
    w += sep + std::to_string(wind_kmh(h));
    e += sep + std::to_string(et0_day_mm / 24);
  }
  return "{\"hourly\":{\"time\":[" + t + "],\"precipitation\":[" + r + "],\"temperature_2m\":[" + tc + "],\"wind_speed_10m\":[" + w +
         "],\"et0_fao_evapotranspiration\":[" + e + "]}}";
}

// A year of Open-Meteo archive days for feeding: each month's mean as given, lows 8 °C under it.
static std::string archive_year(int year, const double* month_c) {
  std::string t = "\"time\":[", mean = "\"temperature_2m_mean\":[", low = "\"temperature_2m_min\":[";
  static const int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  bool leap = year % 4 == 0;
  bool first = true;
  for (int m = 0; m < 12; m++)
    for (int d = 1; d <= days[m] + (m == 1 && leap); d++) {
      char b[64];
      snprintf(b, sizeof b, "%s\"%04d-%02d-%02d\"", first ? "" : ",", year, m + 1, d);
      t += b;
      snprintf(b, sizeof b, "%s%.1f", first ? "" : ",", month_c[m]);
      mean += b;
      snprintf(b, sizeof b, "%s%.1f", first ? "" : ",", month_c[m] - 8);
      low += b;
      first = false;
    }
  return "{\"latitude\":35.37,\"daily_units\":{\"time\":\"iso8601\",\"temperature_2m_mean\":\"C\"},\"daily\":{" + t + "]," + mean + "]," + low + "]}}";
}

static const double kDryValley[12] = {7, 9, 12, 15.4, 20, 24.6, 28, 27, 23, 17.2, 10.5, 6.5};
static const double kPhoenix[12] = {13, 15, 18.5, 22.5, 27.5, 32.5, 35, 34.5, 31.5, 25, 17.5, 12.5};

static void test_feeding() {
  CHECK(growth_potential(20, false) == 1 && growth_potential(31, true) == 1, "feeding: grass grows best at its own temperature");
  CHECK(std::fabs(growth_potential(12, false) - 0.347) < 0.01, "feeding: cool-season at 12 °C, about a third");
  CHECK(std::fabs(product_lb(0.5, 2000, 32) - 3.125) < 1e-9, "feeding: 0.5 lb N on 2,000 sq ft of 32-0-10 is 3.1 lb");
  CHECK(add_days(20261231, 1) == 20270101 && days_between(20260301, 20260228) == -1, "feeding: date arithmetic");
  ClimateBuild b;
  bool parsed = true;
  for (int y = 2016; y < 2026; y++) parsed &= add_archive_year(archive_year(y, kDryValley), b);
  Climate c = finish_climate(b, 2016, 35.37, -119.02, 1);
  CHECK(parsed && c.ok() && c.years == 10 && std::fabs(c.month_c[0] - 7) < 1e-6 && std::fabs(c.month_c[6] - 28) < 1e-6,
        "feeding: ten years of archive days make the yard's monthly means");
  CHECK(c.first_frost >= 334 && c.first_frost <= 336 && c.last_frost == 31, "feeding: usual first and last frost from the lows");
  FeedSettings s;
  s.area_sqft = 2000, s.bag_n = 32, s.bag_k = 10;
  FeedPlan p = plan_feeding(c, "tall_fescue", "sand", s, {}, 20261221, 0);
  CHECK(p.ok && std::fabs(p.year_n - 2.475) < 1e-9 && p.dose_cap == 0.5 && p.resting, "feeding: fescue on sand, 2.5 lb a year in half-pound feedings; resting in December");
  bool months = p.plan.size() == 5 && p.plan[0].date == 20270315 && p.plan[1].date == 20270415 && p.plan[2].date == 20270515 &&
                p.plan[3].date == 20270915 && p.plan[4].date == 20271015;
  CHECK(months, "feeding: Bakersfield fescue in March, April, May, September, October (not summer heat, not winter)");
  CHECK(p.next == 0 && p.plan[0].n == 0.5 && std::fabs(p.plan[0].lb - 3.1) < 1e-9, "feeding: next in mid-March, weigh out 3.1 lb");
  struct tm fed{};
  fed.tm_year = 2027 - 1900, fed.tm_mon = 2, fed.tm_mday = 12, fed.tm_hour = 10, fed.tm_isdst = -1;
  Fed f;
  f.at = int64_t(mktime(&fed)), f.n = 0.5;
  p = plan_feeding(c, "tall_fescue", "sand", s, {f}, 20270320, f.at + 8 * 86400);
  CHECK(p.plan[0].done && p.next == 1 && p.plan[1].date == 20270415 && std::fabs(p.given_this_year - 0.5) < 1e-9 && !p.resting,
        "feeding: a logged feeding covers March; April is next");
  ClimateBuild b2;
  for (int y = 2016; y < 2026; y++) add_archive_year(archive_year(y, kPhoenix), b2);
  Climate ph = finish_climate(b2, 2016, 33.45, -112.07, 1);
  p = plan_feeding(ph, "bermuda", "loam", s, {}, 20261221, 0);
  bool july = false;
  for (const Feeding& x : p.plan) july |= x.date / 100 % 100 >= 6 && x.date / 100 % 100 <= 8;   // June to August
  CHECK(ph.first_frost == -1 && p.ok && !p.warm == false && july, "feeding: Phoenix bermuda is fed in summer");
  CHECK(!plan_feeding(c, "shrubs", "loam", s, {}, 20261221, 0).ok, "feeding: only lawns");
  CHECK(plan_feeding(Climate(), "tall_fescue", "loam", s, {}, 20261221, 0).why == "Learning your yard's year", "feeding: waits for the yard's year");
}

// The last check before a smart program is written (core/limits.cpp)
static void test_limits(Controller& ctl, SimLink& sim) {
  const std::vector<int> order = {0, 1, 2, 3, 4, 5, 6};   // today is a Sunday
  auto zone = [](const char* heads, double rate) { SmartZone z; z.zone = 1; z.on = true; z.heads = heads; z.rate_in_hr = rate; return z; };
  auto prog = [](int minutes, int starts, std::vector<int> days) {
    Program p;
    for (int d : days) p.days[d] = true;
    for (int k = 0; k < starts; k++) p.starts[k] = 300 + 60 * k;
    p.run_s[0] = uint32_t(minutes * 60);
    return p;
  };
  Program p = prog(15, 6, {1, 3});
  CHECK(limit_program(p, {zone("spray", 1.5)}, order, {}).empty() && p.run_s[0] == 900 && p.days[3], "limits: 90 minutes of spray goes out as it is");
  p = prog(16, 6, {1});
  auto h = limit_program(p, {zone("spray", 1.5)}, order, {});
  CHECK(h.size() == 1 && h[0].zone == 1 && p.run_s[0] == 0 && !p.days[1], "limits: every round counts, and a program with nothing left has no days");
  p = prog(240, 1, {1});
  CHECK(limit_program(p, {zone("measured", 0.3)}, order, {}).empty(), "limits: 4 hours for slow or measured sprinklers");
  p = prog(410, 1, {1});
  h = limit_program(p, {zone("measured", 0.15)}, order, {});
  CHECK(h.size() == 1 && h[0].why == "6 h 50 min in a day is too long. Check its sprinkler rate", "limits: a misplaced decimal is held back, and says why");
  p = prog(170, 1, {1, 2, 3, 4, 5, 6});
  CHECK(limit_program(p, {zone("measured", 0.15)}, order, {}).size() == 1, "limits: short on any day but 17 hours a week is held back too");
  p = prog(410, 1, {1});
  p.run_s[1] = 600;
  CHECK(limit_program(p, {zone("measured", 0.15)}, order, {}).size() == 1 && p.run_s[1] == 600 && p.days[1], "limits: the other zones still water");
  p = prog(40, 1, {1});
  CHECK(limit_program(p, {zone("spray", 1.5)}, order, {{1, 4 * 3600 + 1}}).size() == 1, "limits: 6 inches scheduled in the last days, so no more yet");
  p = prog(40, 1, {3});
  CHECK(limit_program(p, {zone("spray", 1.5)}, order, {{1, 4 * 3600 + 1}}).empty(), "limits: but a later day is for a later evening to judge");
  p = prog(40, 1, {1, 2, 3, 4, 5, 6});
  CHECK(limit_program(p, {zone("spray", 1.5)}, order, {}).empty() && p.days[1] && p.days[5] && !p.days[6], "limits: a week that repeats stays under 5.5 in, the furthest day goes");
  p = prog(200, 6, {1});
  p.seasonal_pct = 10;
  CHECK(day_seconds(p, 1) == 120 * 60 && day_seconds(p, 0) == 0 && day_seconds(p, 99) == 0, "limits: seasonal adjust counts");

  // Through the module: a typo, then the right rate; and waterings it never saw run
  struct tm ev{};
  ev.tm_year = 2026 - 1900; ev.tm_mon = 6; ev.tm_mday = 20; ev.tm_hour = 20; ev.tm_min = 5; ev.tm_isdst = -1;
  int64_t now = int64_t(mktime(&ev));
  std::string store;
  auto setup = [&](Api& x) {
    x.set_clock([&] { return now; });
    x.set_history_store([] { return std::string(); }, [](const std::string&) {});
    x.set_weather_fetch([&](const std::string&, const std::string&, std::string& body, std::string&) {
      body = smart_meteo(now - now % 3600 - 24 * 3600, 216, 10, [](int64_t) { return 5.0; });
      return true;
    });
  };
  auto minutes = [&](int zone) {   // what program D holds for the zone in a day
    Program d = ctl.status().programs[3];
    return std::count(d.days, d.days + 7, true) ? day_seconds(d, zone) / 60 : 0;
  };
  Api a(ctl, [] { return std::string(); }, [&](const std::string& x) { store = x; }, "<html>", "lb-test02");
  setup(a);
  a.handle("PUT", "/api/weather", "{\"lat\":35.37,\"lon\":-119.02}");
  a.handle("PUT", "/api/smart", "{\"zones\":[{\"zone\":1,\"group\":\"Typo\",\"heads\":\"measured\",\"rate_in_hr\":0.15,\"plant\":\"tall_fescue\",\"deficit_in\":1.2},"
                                "{\"zone\":2,\"group\":\"Fine\",\"heads\":\"spray\",\"rate_in_hr\":1.5,\"plant\":\"tall_fescue\",\"deficit_in\":1.2}]}");
  CHECK(a.handle("PUT", "/api/programs/D/meta", "{\"smart\":{\"on\":true,\"groups\":[\"Typo\",\"Fine\"]}}").status == 200, "limits: a smart program with a mistyped rate");
  int w0 = sim.start_writes;
  Response r = a.handle("POST", "/api/smart/preview", "");
  CHECK(r.body.find("Zone 1 left out: ") != std::string::npos && sim.start_writes == w0, "limits: the preview says so and writes nothing");
  CHECK(a.handle("POST", "/api/smart/run", "").status == 200 && minutes(1) == 0 && minutes(2) > 20 && minutes(2) <= 90, "limits: the zone with the typo gets none, the other its water");
  r = a.handle("GET", "/api/smart", "");
  CHECK(r.body.find("\"summary\":\"Watering 1 zone at ") != std::string::npos, "limits: the plan counts only the zones it waters");
  CHECK(r.body.find("\"error\":\"Zone 1 left out: ") != std::string::npos && r.body.find("Check its sprinkler rate") != std::string::npos, "limits: shown as a problem");
  auto alerts = [&] {
    std::string b = a.handle("GET", "/api/activity", "").body;
    int n = 0;
    for (size_t k = 0; (k = b.find("Zone 1 won't be watered", k)) != std::string::npos; k++) n++;
    return n;
  };
  CHECK(alerts() == 1, "limits: and as an alert");
  a.handle("POST", "/api/smart/run", "");
  CHECK(alerts() == 1, "limits: once, not every evening");
  a.handle("PUT", "/api/smart", "{\"zones\":[{\"zone\":1,\"heads\":\"measured\",\"rate_in_hr\":1.5}]}");
  a.handle("POST", "/api/smart/run", "");
  CHECK(minutes(1) > 20 && minutes(1) <= 90 && a.handle("GET", "/api/smart", "").body.find("\"error\":\"\"") != std::string::npos, "limits: the rate fixed, it waters again");
  // No run is ever recorded (as if the module were off every morning): the lawn looks dry each evening, but what it
  // scheduled still counts, through restarts. 5.5 in of 1.5 in/hr spray is 220 minutes in any 7 days.
  int worst = 0, held = 0;
  std::vector<int> days;
  for (int n = 0; n < 12; n++) {
    Api b(ctl, [&] { return store; }, [&](const std::string& x) { store = x; }, "<html>", "lb-test02");
    setup(b);
    b.handle("PUT", "/api/smart", "{\"zones\":[{\"zone\":2,\"deficit_in\":1.2}]}");
    b.handle("POST", "/api/smart/run", "");
    time_t tt = time_t(now + 86400);
    struct tm tm;
    localtime_r(&tt, &tm);
    days.push_back(ctl.status().programs[3].days[tm.tm_wday] ? minutes(2) : 0);
    held += days.back() == 0;
    int sum = 0;
    for (size_t k = days.size() > 7 ? days.size() - 7 : 0; k < days.size(); k++) sum += days[k];
    worst = std::max(worst, sum);
    now += 86400;
  }
  CHECK(worst <= 220 && worst > 100 && held >= 2 && held < 12, "limits: unseen waterings can't pile up past the week's limit");
  CHECK(store.find("sgave\t") != std::string::npos, "limits: what was scheduled is saved");
  a.handle("PUT", "/api/programs/D/meta", "{\"smart\":{\"on\":false}}");

  // A healthy lawn in a hot, windy desert July is never held back
  int bad = 0, watered = 0;
  for (const char* soil : {"sand", "loam", "clay"}) for (const char* heads : {"spray", "rotary"}) {
    SmartConfig c;
    c.enabled = true;
    c.zones.push_back(zone(heads, std::string(heads) == "spray" ? 1.5 : 0.4));
    c.zones[0].plant = "tall_fescue", c.zones[0].soil = soil;
    std::vector<int> gave;
    for (int n = 0; n < 16; n++) {
      int64_t m = 1782802800 + n * int64_t(86400);
      Forecast f;
      parse_open_meteo(smart_meteo(m - 86400, 216, 8.4, [](int64_t) { return 24.0; }), f);
      std::vector<PlanDay> d;
      for (int k = 0; k < 7; k++) d.push_back({m + k * int64_t(86400), true});
      auto ahead = plan_ahead(c, f, 34.6, -118.1, d, std::vector<int>(7, 1), -1, -1);
      Program q;
      const Plan* next = nullptr;
      for (size_t k = 0; k < ahead.size(); k++) if (ahead[k].water) { q.days[k + 1] = true; if (!next) next = &ahead[k]; }
      if (next) {
        for (size_t k = 0; k < next->starts_min.size(); k++) q.starts[k] = next->starts_min[k];
        q.run_s[0] = uint32_t(next->zones[0].cycle_seconds);
      }
      std::map<int, int> before;
      for (size_t k = gave.size() > 6 ? gave.size() - 6 : 0; k < gave.size(); k++) before[1] += gave[k];
      bad += !limit_program(q, c.zones, order, before).empty();
      bool t = !ahead.empty() && ahead[0].water;
      watered += t;
      gave.push_back(t ? day_seconds(q, 1) : 0);
      Weather24 w = sum_weather(f, m, m + 86400, 34.6, -118.1);
      update_deficit(c.zones[0], w.et0_in, 0, t ? ahead[0].zones[0].need_in : 0, 7, sun_k(c.zones[0], w));
    }
  }
  CHECK(bad == 0 && watered > 20, "limits: a desert July goes through untouched");
}

static void test_smart() {
  CHECK(std::fabs(wind_loss(0) - 0.02) < 1e-9 && wind_loss(30) == 0.5, "wind loss: small when calm, capped when blowing");
  CHECK(wind_loss(10) > 0.08 && wind_loss(10) < 0.15, "wind loss at 10 mph: about a tenth");
  double hg = hargreaves_in(20, 40, 35.37, 196);
  CHECK(hg > 0.25 && hg < 0.40, "Hargreaves: a Bakersfield July day uses about 0.3 in");
  // Bakersfield, 2026-06-21: sunrise about 5:41 PDT = 12:41 UTC
  int64_t jun21 = 1782043200;   // 2026-06-21 12:00 UTC
  int64_t sr = sunrise_utc(35.37, -119.02, jun21);
  CHECK(std::llabs(sr - (jun21 + 41 * 60)) < 10 * 60, "sunrise in Bakersfield on the longest day");

  SmartZone z;
  z.zone = 1, z.on = true, z.rate_in_hr = 0.4, z.plant = "tall_fescue", z.soil = "loam";   // rotors: slower than loam soaks it up
  CHECK(std::fabs(bucket_in(z) - 1.2) < 1e-9, "tall fescue in loam holds 1.2 in (8 in of roots)");
  z.deficit_in = 0.5;
  update_deficit(z, 0.3, 0.05, 0);   // a hot day, a sprinkle that doesn't count
  CHECK(std::fabs(z.deficit_in - 0.74) < 1e-9, "water use: ET0 x 0.8, light rain ignored");
  update_deficit(z, 0, 0, 2);
  CHECK(z.deficit_in == 0, "a watering refills it, never past full");

  CHECK(plant_kc("tall_fescue", 4) > plant_kc("tall_fescue", 12) && plant_kc("shrubs", 4) == plant_kc("shrubs", 12),
        "grass uses more in spring than winter (by month); shrubs the same all year");
  CHECK(std::fabs(plant_kc("tall_fescue", 6) - 0.8 * 0.88 / 0.7875) < 1e-9, "tall fescue in June: 0.8 x UC's June factor");

  // Planning: UTC days so local time doesn't matter here; wind calm only 5-9 am on day 1
  int64_t d1 = 1782000000 - 1782000000 % 86400;   // a UTC midnight
  Forecast f;
  auto calm7 = [&](int64_t h) { int hr = int((h % 86400) / 3600); return (h >= d1 && h < d1 + 86400 && hr >= 5 && hr < 9) ? 5.0 : 30.0; };
  CHECK(parse_open_meteo(smart_meteo(d1 - 86400, 96, 7.6, calm7), f) && f.et0_mm.size() == 96, "forecast with hourly ET0 parsed");
  SmartConfig c;
  z.deficit_in = 0.7;   // past half of 1.2: due
  c.zones = {z};
  SmartZone shrubs = z;
  shrubs.zone = 2, shrubs.plant = "shrubs", shrubs.deficit_in = 0.2;   // 1.8 in bucket: not due
  c.zones.push_back(shrubs);
  Plan p = make_plan(c, f, 35.37, -119.02, {d1, true}, {d1 + 86400, true}, 1, -1, -1);
  CHECK(p.ok && p.water && p.start_min >= 5 * 60 && p.start_min + p.zones[0].seconds / 60 <= 9 * 60 + 5, "runs in the calm hours");
  CHECK(p.starts_min.size() == 1, "rotors in loam: no need for cycles");
  CHECK(p.zones.size() == 2 && p.zones[0].seconds > 0 && p.zones[1].seconds == 0, "only the due zone runs");
  CHECK(p.zones[0].seconds >= 115 * 60 && p.zones[0].seconds <= 135 * 60, "0.77 in at 0.4 in/hr, plus a little for wind and evaporation: about two hours");
  CHECK(p.zones[1].why.find("not yet") == 0, "says why a zone waits");

  // Windy all of tomorrow, calm the day after: a hot day can't wait (tall fescue in July)...
  auto windy1 = [&](int64_t h) { return (h >= d1 && h < d1 + 86400) ? 35.0 : 5.0; };
  parse_open_meteo(smart_meteo(d1 - 86400, 96, 7.6, windy1), f);
  c.zones[0].deficit_in = 0.6;
  p = make_plan(c, f, 35.37, -119.02, {d1, true}, {d1 + 86400, true}, 1, -1, -1);
  CHECK(p.water && !p.deferred, "July: the lawn can't wait out the wind, so it waters at the least bad time");
  // ...but a spring day can
  parse_open_meteo(smart_meteo(d1 - 86400, 96, 2.5, windy1), f);
  p = make_plan(c, f, 35.37, -119.02, {d1, true}, {d1 + 86400, true}, 1, -1, -1);
  CHECK(p.ok && !p.water && p.deferred && p.summary.find("Waiting a day for calmer weather") == 0, "spring: waits a day for calmer wind");
  p = make_plan(c, f, 35.37, -119.02, {d1, true}, {d1 + 86400, false}, 1, -1, -1);
  CHECK(p.water && !p.deferred, "doesn't wait into a day the rules don't allow");
  {   // drip under the grass: no wind or evaporation to wait out, and its minutes are just the water
    SmartConfig dc = c;
    dc.zones[0].heads = "drip";
    Plan dp = make_plan(dc, f, 35.37, -119.02, {d1, true}, {d1 + 86400, true}, 1, -1, -1);
    CHECK(dp.ok && dp.water && !dp.deferred, "drip: doesn't wait a day for calmer wind");
    CHECK(dp.zones[0].loss == 0 && dp.zones[0].seconds == int(std::ceil(dp.zones[0].need_in / z.rate_in_hr * 60 - 1e-9)) * 60,
          "drip: nothing lost, so the run is just the water it needs");
  }
  p = make_plan(c, f, 35.37, -119.02, {d1, false}, {d1 + 86400, true}, 1, -1, -1);
  CHECK(p.ok && !p.water && p.summary.find("isn't one of your watering days") != std::string::npos, "not an allowed day: nothing runs");
  // the rules' no-watering window
  parse_open_meteo(smart_meteo(d1 - 86400, 96, 7.6, calm7), f);
  c.zones[0].deficit_in = 0.7;
  p = make_plan(c, f, 35.37, -119.02, {d1, true}, {d1 + 86400, true}, 1, 6 * 60, 8 * 60);
  CHECK(p.water && (p.start_min < 6 * 60 - 30 || p.start_min >= 8 * 60), "keeps the run out of the no-watering window");

  // Keep dry: a two-day event from the night before (days 2 and 3), so nothing can run until day 4
  {
    SmartConfig k = c;
    DryWindow party;
    party.from = d1 + 86400 - 3600, party.to = d1 + 3 * 86400, party.label = "Party";
    k.dry = {party};
    k.zones[0].deficit_in = 0.3;   // a quarter used: not due, but 0.24 in a day for three days is too much
    Plan t = make_plan(k, f, 35.37, -119.02, {d1, true}, {d1 + 86400, true}, 1, -1, -1);
    CHECK(t.water && t.zones[0].seconds > 0 && t.zones[0].why.find("topping up before Party") == 0 &&
          t.summary.find("Topping up before Party. ") == 0, "keep dry: tops up the day before when it couldn't last");
    CHECK(t.zones[1].seconds == 0, "keep dry: only what needs it (the shrubs can last)");
    parse_open_meteo(smart_meteo(d1 - 86400, 96, 2.5, calm7), f);   // a cool spell: it can last
    t = make_plan(k, f, 35.37, -119.02, {d1, true}, {d1 + 86400, true}, 1, -1, -1);
    CHECK(!t.water && t.zones[0].why.find("not yet") == 0, "keep dry: no top-up when it can last until after");
    parse_open_meteo(smart_meteo(d1 - 86400, 96, 7.6, calm7), f);
    k.zones[0].deficit_in = 0.7;   // due, but tomorrow is kept dry
    party.from = d1 - 3600, party.to = d1 + 86400;
    k.dry = {party};
    t = make_plan(k, f, 35.37, -119.02, {d1, true}, {d1 + 86400, true}, 1, -1, -1);
    CHECK(t.ok && !t.water && t.zones[0].why.find("keeping it dry for Party") == 0 &&
          t.summary.find("Keeping it dry tomorrow") == 0, "keep dry: nothing runs on a day kept dry");
    party.from = d1 + 6 * 3600, party.to = d1 + 7 * 3600;   // an hour in the middle of the calm
    k.dry = {party};
    t = make_plan(k, f, 35.37, -119.02, {d1, true}, {d1 + 86400, true}, 1, -1, -1);
    int64_t a = d1 + int64_t(t.start_min) * 60, b = a + t.zones[0].seconds;
    CHECK(t.water && (b <= party.from || a >= party.to), "keep dry: waters around a short window");
  }

  // Cycle and soak: spray heads (1.5 in/hr) on loam (soaks up about 0.4): 0.77 in goes on in 4 cycles of 0.25 at
  // most, half an hour apart to soak in
  {
    parse_open_meteo(smart_meteo(d1 - 86400, 96, 7.6, [](int64_t) { return 5.0; }), f);
    SmartConfig cs;
    cs.zones = {z};
    cs.zones[0].rate_in_hr = 1.5, cs.zones[0].deficit_in = 0.7;
    cs.win_to = 12 * 60;
    Plan pc = make_plan(cs, f, 35.37, -119.02, {d1, true}, {d1 + 86400, true}, 1, -1, -1);
    CHECK(pc.water && pc.starts_min.size() == 4, "spray heads on loam: 4 cycles");
    bool spaced = pc.starts_min.size() == 4;
    for (size_t i = 1; i < pc.starts_min.size(); i++)
      spaced &= pc.starts_min[i] - pc.starts_min[i - 1] >= pc.zones[0].cycle_seconds / 60 + 30;
    CHECK(spaced && pc.zones[0].seconds == 4 * pc.zones[0].cycle_seconds, "each cycle the same length, then half an hour to soak in");
    CHECK(pc.summary.find("in 4 rounds to soak in") != std::string::npos, "says so");
    CHECK(cycle_max_in(z) == 9, "rotors on loam aren't split");
    // Slopes: the same water in shorter rounds
    bool falls = slope_k(0) == 1 && slope_k(3) == 1 && slope_k(100) == 0.4;
    for (int p = 1; p <= 100; p++) falls &= slope_k(p) <= slope_k(p - 1) && slope_k(p - 1) - slope_k(p) < 0.09;
    CHECK(falls, "a slope takes less water at a time, smoothly, down to 0.4 of flat");
    SmartZone hill = z;   // rotors (0.4 in/hr): flat loam keeps up, a 10% hill (0.22) doesn't
    hill.slope = 10;
    CHECK(std::fabs(cycle_max_in(hill) - 0.25 * 0.55) < 1e-9, "rotors on a 10% loam slope are split");
    SmartConfig ch = cs;
    ch.zones[0].slope = 10;
    Plan ph = make_plan(ch, f, 35.37, -119.02, {d1, true}, {d1 + 86400, true}, 1, -1, -1);
    CHECK(ph.water && ph.starts_min.size() == 6 && std::fabs(ph.zones[0].need_in - pc.zones[0].need_in) < 1e-9,
          "a 10% slope: 6 rounds instead of 4, the same water");
    CHECK(ph.zones[0].cycle_seconds < pc.zones[0].cycle_seconds, "each round shorter");
    // no watering from 6:00 to midnight: 6 rounds (2.5 hours of soaking and the runs) don't fit from 3:30; fewer do
    ch.win_from = 3 * 60 + 30;
    Plan pt = make_plan(ch, f, 35.37, -119.02, {d1, true}, {d1 + 86400, true}, 1, 6 * 60, 1440);
    CHECK(pt.ok && pt.water && pt.starts_min.size() >= 4 && pt.starts_min.size() < 6, "a slope's extra rounds give way rather than skip the watering");
  }
  // Shade through the year: zone 13 is shaded from 4 pm, 12 from 5, 11 from 6 (the house to the west), as seen
  // on June 21. That sets how high the house reaches in the sky; in December the low sun drops behind it sooner.
  {
    const char* old_tz = getenv("TZ");
    std::string keep = old_tz ? old_tz : "";
    setenv("TZ", "America/Los_Angeles", 1);
    tzset();
    auto local = [](int y, int mo, int d, int h, int mi) {
      struct tm m = {};
      m.tm_year = y - 1900, m.tm_mon = mo - 1, m.tm_mday = d, m.tm_hour = h, m.tm_min = mi, m.tm_isdst = -1;
      return int64_t(mktime(&m));
    };
    CHECK(sun_elevation(35.37, -119.02, local(2026, 6, 21, 12, 50)) > 76 && sun_elevation(35.37, -119.02, local(2026, 6, 21, 12, 50)) < 80,
          "the sun is about 78 degrees up at a June noon in Bakersfield");
    CHECK(sun_elevation(35.37, -119.02, local(2026, 12, 21, 12, 0)) > 29 && sun_elevation(35.37, -119.02, local(2026, 12, 21, 12, 0)) < 34,
          "and about 32 in December");
    bool morning = false;
    sun_elevation(35.37, -119.02, local(2026, 6, 21, 9, 0), &morning);
    CHECK(morning, "9 am: the sun is in the east");
    auto day = [&](int mo, int d) {   // a clear day's ET0 curve, and the sun's path
      Weather24 w;
      w.has_sun = true, w.lat = 35.37, w.lon = -119.02;
      int64_t m0 = local(2026, mo, d, 0, 0);
      for (int64_t t = m0; t < m0 + 86400; t += 900) {
        time_t tt = time_t(t);
        struct tm lt;
        localtime_r(&tt, &lt);
        w.elev[lt.tm_hour][lt.tm_min / 15] = sun_elevation(w.lat, w.lon, t + 450, &w.am[lt.tm_hour][lt.tm_min / 15]);
      }
      for (int h = 6; h < 20; h++) w.et0_hour[h] = std::sin(M_PI * (h + 0.5 - 6) / 14) / 50;
      return w;
    };
    Weather24 june = day(6, 21), dec = day(12, 21);
    SmartZone z13 = z, z12 = z, z11 = z;
    z13.sun_to = 16 * 60, z12.sun_to = 17 * 60, z11.sun_to = 18 * 60;
    z13.sun_at = z12.sun_at = z11.sun_at = local(2026, 6, 21, 20, 0);
    double k13 = sun_k(z13, june), k12 = sun_k(z12, june), k11 = sun_k(z11, june);
    CHECK(k13 < k12 && k12 < k11 && k11 < 1 && k13 > 0.75, "shade from 4, 5, 6 pm: each a bit less thirsty than the next");
    SmartZone fixed = z13;
    fixed.sun_at = 0;   // no day given: the times as they are, all year
    CHECK(std::fabs(sun_k(fixed, june) - k13) < 0.02, "on the day it was seen, the same as the times themselves");
    CHECK(sun_k(z13, dec) < k13 - 0.03, "in December the low sun goes behind the house sooner: more of the day in shade");
    CHECK(std::fabs(sun_k(fixed, dec) - sun_k(fixed, june)) < 0.05, "(without the sun's path it couldn't tell)");
    SmartZone east = z;
    east.sun_from = 10 * 60, east.sun_at = z13.sun_at;   // a tree to the east until 10 am
    CHECK(sun_k(east, june) > k13, "morning shade costs less drying than afternoon shade");
    if (old_tz) setenv("TZ", keep.c_str(), 1); else unsetenv("TZ");
    tzset();
  }
  // A group waters together: zone 1 is due, zone 2 of the same lawn is a third used, zone 3 (its own) too
  {
    parse_open_meteo(smart_meteo(d1 - 86400, 96, 7.6, [](int64_t) { return 5.0; }), f);
    SmartConfig ca;
    ca.zones = {z, z, z};
    ca.zones[0].deficit_in = 0.7, ca.zones[0].group = "Front lawn";
    ca.zones[1].zone = 2, ca.zones[1].deficit_in = 0.4, ca.zones[1].group = "Front lawn";
    ca.zones[2].zone = 3, ca.zones[2].deficit_in = 0.4;
    ca.win_to = 12 * 60;
    Plan pa = make_plan(ca, f, 35.37, -119.02, {d1, true}, {d1 + 86400, true}, 1, -1, -1);
    CHECK(pa.water && pa.zones[0].seconds > 0 && pa.zones[1].seconds > 0 && pa.zones[2].seconds == 0,
          "one zone of a lawn due: the rest of the lawn goes too, other zones don't");
    CHECK(pa.zones[1].why.find("with the rest of Front lawn") == 0, "says why");
    ca.zones[1].deficit_in = 0.2;   // barely used: no point
    pa = make_plan(ca, f, 35.37, -119.02, {d1, true}, {d1 + 86400, true}, 1, -1, -1);
    CHECK(pa.zones[1].seconds == 0, "but not a part that's barely used");
    share_group(ca, 1);
    ca.zones[0].plant = "bermuda", ca.zones[0].hold_k = 0.8;
    share_group(ca, 1);
    CHECK(ca.zones[1].plant == "bermuda" && ca.zones[1].hold_k == 1.0 && ca.zones[2].plant == "tall_fescue", "a group shares its settings, not what each zone learned");
  }
  // Rain on the way: a zone that can wait, waits for it; heat on the way: top up first
  {
    auto rain = [&](int64_t h) { return h == d1 + 10 * 3600 ? 15.0 : 0.0; };   // 0.6 in tomorrow
    parse_open_meteo(smart_meteo(d1 - 86400, 96, 2.5, [](int64_t) { return 5.0; }, rain), f);
    SmartConfig cr;
    cr.zones = {z};
    cr.zones[0].deficit_in = 0.62;
    Plan pr = make_plan(cr, f, 35.37, -119.02, {d1, true}, {d1 + 86400, true}, 1, -1, -1);
    CHECK(pr.ok && !pr.water && pr.summary == "Rain is forecast, so no watering tomorrow" && pr.zones[0].why.find("waiting for 0.59 in of rain") == 0,
          "rain coming and the lawn can wait: wait for it");
    auto hot = [&](int64_t h) { return h == d1 + 86400 + 22 * 3600 ? 42.0 : 30.0; };   // 108 °F the day after
    parse_open_meteo(smart_meteo(d1 - 86400, 96, 7.6, [](int64_t) { return 5.0; }, nullptr, hot), f);
    cr.zones[0].deficit_in = 0.4;   // a third used: normally not yet
    Plan ph = make_plan(cr, f, 35.37, -119.02, {d1, true}, {d1 + 86400, true}, 1, -1, -1);
    CHECK(ph.water && ph.zones[0].why.find("topping up before 108 °F") == 0, "heat coming: start it full");
    // Freezing: no start while it's 34 °F or colder; frozen all morning, it waits for a warmer one
    cr.zones[0].deficit_in = 0.62;
    auto icy = [&](int64_t h) { return h >= d1 && h < d1 + 7 * 3600 ? -3.0 : 8.0; };   // 27 °F until 7:00
    parse_open_meteo(smart_meteo(d1 - 86400, 96, 2.5, [](int64_t) { return 5.0; }, nullptr, icy), f);
    Plan pi = make_plan(cr, f, 35.37, -119.02, {d1, true}, {d1 + 86400, true}, 1, -1, -1);
    CHECK(pi.water && pi.start_min >= 7 * 60, "cold until 7: it starts once it's above freezing");
    auto frozen = [&](int64_t h) { return h >= d1 && h < d1 + 86400 ? -3.0 : 8.0; };
    parse_open_meteo(smart_meteo(d1 - 86400, 96, 2.5, [](int64_t) { return 5.0; }, nullptr, frozen), f);
    Plan pf = make_plan(cr, f, 35.37, -119.02, {d1, true}, {d1 + 86400, true}, 1, -1, -1);
    CHECK(pf.ok && !pf.water && pf.summary == "Too cold to water tomorrow (27 °F)", "frozen all morning: no watering, and it says why");
    // Looking ahead: a week of forecast runs the lawn forward, watering when due, and finds the next ones
    parse_open_meteo(smart_meteo(d1 - 86400, 8 * 24, 7.6, [](int64_t) { return 5.0; }), f);
    SmartConfig ca = cr;
    ca.zones[0].deficit_in = 0;   // just watered
    std::vector<PlanDay> wk;
    std::vector<int> nx;
    for (int k = 0; k < 7; k++) wk.push_back({d1 + int64_t(k) * 86400, true}), nx.push_back(1);
    std::vector<Plan> ah = plan_ahead(ca, f, 35.37, -119.02, wk, nx, -1, -1);
    int waters = 0, first = -1;
    for (size_t k = 0; k < ah.size(); k++) if (ah[k].water) { waters++; if (first < 0) first = int(k); }
    CHECK(ah.size() == 6 && !ah[0].water && first >= 1 && waters >= 2 && waters <= 4,
          "a week ahead in summer: not tomorrow (just watered), then every couple of days");
    ca.zones[0].deficit_in = 0;
    parse_open_meteo(smart_meteo(d1 - 86400, 3 * 24, 7.6, [](int64_t) { return 5.0; }), f);
    CHECK(plan_ahead(ca, f, 35.37, -119.02, wk, nx, -1, -1).size() <= 2, "and only as far as the forecast reaches");
  }
  // Learning from looks
  {
    SmartZone l = z;
    l.deficit_in = 0.24;   // the model says 20% used
    std::string m = learn(l, "dry", 30, 0.7);
    CHECK(l.hold_k < 1 && l.use_k == 1 && m.find("holds less than expected") != std::string::npos, "dry soon after watering: it holds less");
    CHECK(l.deficit_in >= 0.6 * bucket_in(l) - 1e-9, "and it's now due for water");
    SmartZone u = z;
    u.deficit_in = 0.3;
    m = learn(u, "dry", 96, 0.7);
    CHECK(u.use_k > 1 && u.hold_k == 1 && m.find("uses water faster than expected") != std::string::npos, "dry long after watering: it uses more");
    SmartZone d = z;
    d.deficit_in = 0.75;
    m = learn(d, "dry", 96, 0.7);
    CHECK(d.use_k == 1 && d.hold_k == 1 && m.find("as expected") != std::string::npos, "dry when the model says so: nothing to learn");
    SmartZone s2 = z;
    s2.deficit_in = 0.1;
    m = learn(s2, "soggy", 12, 1.0);
    CHECK(s2.hold_k < 1 && s2.deficit_in == 0 && m.find("more than it can take at once") != std::string::npos, "soggy the morning after: too much at once");
    SmartZone fi = z;
    fi.deficit_in = 0.96;
    learn(fi, "fine", 120, 0.7);
    CHECK(fi.hold_k > 1, "fine with most of it used: it holds more");
    SmartZone k = z;
    for (int i = 0; i < 20; i++) k.deficit_in = 0, learn(k, "dry", 10, 0.5);
    CHECK(k.hold_k >= 0.5 - 1e-9 && k.hold_k < 0.55, "learning is capped");
    SmartZone nw = z;   // a new lawn, never watered on record, said to be dry: due, but nothing learned
    nw.deficit_in = 0, nw.looks = 0;
    m = learn(nw, "dry", -1, 0);
    CHECK(nw.use_k == z.use_k && nw.hold_k == z.hold_k && nw.deficit_in >= 0.6 * bucket_in(nw) - 1e-9,
          "a first dry answer on a new lawn makes it due without learning");
  }

  // Evaporation and wet leaves: calm all day, water use only from 13:00 UTC (the sun up in Bakersfield, sunrise about
  // 12:40 UTC in June). A wide window: it should finish around sunrise, not at 3:00 (wet for hours) nor mid-morning.
  CHECK(evap_loss(0) == 0 && evap_loss(0.9) > 0.12 && evap_loss(5) == 0.15, "evaporation: none at night, about an eighth at the peak");
  CHECK(wet_hours(1000, 1000 + 3 * 3600) == 3 && wet_hours(1000 + 3600, 1000) == 0, "wet leaves: hours until sunrise, none after");
  CHECK(wet_hours(1000 + 12 * 3600, 1000) == 12, "an evening run: wet all night");
  {
    std::string t, r, tc, w, e;
    for (int i = 0; i < 96; i++) {
      int64_t h = d1 - 86400 + int64_t(i) * 3600;
      int hr = int((h % 86400) / 3600);
      std::string sep = i ? "," : "";
      t += sep + std::to_string(h); r += sep + "0"; tc += sep + "30"; w += sep + "5";
      e += sep + std::string(hr >= 13 && hr < 24 ? "0.7" : "0");
    }
    Forecast fs;
    parse_open_meteo("{\"hourly\":{\"time\":[" + t + "],\"precipitation\":[" + r + "],\"temperature_2m\":[" + tc + "],\"wind_speed_10m\":[" + w +
                     "],\"et0_fao_evapotranspiration\":[" + e + "]}}", fs);
    SmartConfig cs = c;
    cs.win_from = 3 * 60, cs.win_to = 18 * 60;
    cs.zones[0].deficit_in = 0.7;
    Plan ps = make_plan(cs, fs, 35.37, -119.02, {d1, true}, {d1 + 86400, true}, 1, -1, -1);
    int64_t end = ps.start + ps.zones[0].seconds;
    CHECK(ps.water && std::llabs(end - ps.sunrise) <= 20 * 60, "finishes around sunrise: no long wet spell, no hot sun");
    CHECK(ps.start_min > 6 * 60, "not at 3:00, which leaves the grass wet for hours");
  }

  // On the module, against the simulated controller: a nightly run writes program D
  SimLink sim;
  Controller ctl(sim);
  std::thread th([&] { ctl.run(); });
  CHECK(wait_for([&] { return ctl.status().connected && !ctl.status().programs.empty(); }), "smart: sim connected");
  struct tm ev{};
  ev.tm_year = 2026 - 1900; ev.tm_mon = 5; ev.tm_mday = 20; ev.tm_hour = 20; ev.tm_min = 5; ev.tm_isdst = -1;
  int64_t now = int64_t(mktime(&ev));
  struct tm tom = ev;
  tom.tm_mday += 1; tom.tm_hour = 0; tom.tm_min = 0; tom.tm_isdst = -1;
  int64_t mid = int64_t(mktime(&tom));
  std::string store, wx = smart_meteo(now - now % 3600 - 24 * 3600, 96, 7.6, [&](int64_t h) {
    return (h >= mid + 6 * 3600 && h < mid + 10 * 3600) ? 4.0 : 28.0;   // calm 6-10 local
  });
  Api a(ctl, [] { return std::string(); }, [&](const std::string& x) { store = x; }, "<html>", "lb-test01");
  a.set_clock([&] { return now; });
  a.set_history_store([] { return std::string(); }, [](const std::string&) {});
  a.set_weather_fetch([&](const std::string& host, const std::string&, std::string& body, std::string& err) {
    if (host != "api.open-meteo.com") { err = "offline"; return false; }
    body = wx;
    return true;
  });
  CHECK(a.handle("PUT", "/api/smart", "{\"enabled\":true}").status == 400, "smart: no longer turned on here (it's on the program)");
  CHECK(a.handle("PUT", "/api/programs/D/meta", "{\"smart\":{\"on\":true}}").status == 400, "smart: a program needs a lawn first");
  CHECK(a.handle("PUT", "/api/smart", "{\"zones\":[{\"zone\":1,\"on\":true}]}").status == 400, "smart: zones join through their lawn");
  CHECK(a.handle("PUT", "/api/smart", "{\"zones\":[{\"zone\":1,\"plant\":\"astroturf\"}]}").status == 400, "smart: unknown plant refused");
  CHECK(a.handle("PUT", "/api/smart", "{\"zones\":[{\"zone\":1,\"heads\":\"firehose\"}]}").status == 400, "smart: unknown heads refused");
  CHECK(a.handle("PUT", "/api/programs/D/meta", "{\"smart\":{\"on\":true,\"groups\":[\"Lawn 1\"]}}").status == 400, "smart: only lawns that exist");
  Response r = a.handle("PUT", "/api/smart",
                        "{\"zones\":[{\"zone\":1,\"group\":\"Lawn 1\",\"rate_in_hr\":0.4,\"plant\":\"tall_fescue\",\"deficit_in\":0.7},"
                        "{\"zone\":2,\"group\":\"Lawn 2\",\"rate_in_hr\":0.5,\"plant\":\"tall_fescue\",\"sun\":\"shade\"}]}");
  CHECK(r.status == 200 && a.handle("GET", "/api/status", "").body.find("\"group\":\"Lawn 1\"") != std::string::npos, "smart: the lawn is a zone setting");
  a.handle("PUT", "/api/zones/3", "{\"kind\":\"lawn\",\"group\":\"Lawn 1\"}");
  a.handle("PUT", "/api/zones/4", "{\"group\":\"Lawn 1\"}");
  CHECK(a.handle("GET", "/api/status", "").body.find("\"zone\":4,\"name\":\"Zone 4\",\"active\":false,\"kind\":\"lawn\"") != std::string::npos,
        "groups: a zone joining one takes its kind");
  a.handle("PUT", "/api/zones/3", "{\"group\":\"\"}");
  a.handle("PUT", "/api/zones/4", "{\"group\":\"\",\"kind\":\"\"}");
  r = a.handle("PUT", "/api/programs/D/meta", "{\"smart\":{\"on\":true,\"groups\":[\"Lawn 1\",\"Lawn 2\"]}}");
  CHECK(r.status == 400 && r.body.find("location") != std::string::npos, "smart: needs the location");
  a.handle("PUT", "/api/weather", "{\"lat\":35.37,\"lon\":-119.02}");
  r = a.handle("PUT", "/api/programs/D/meta", "{\"smart\":{\"on\":true,\"groups\":[\"Lawn 1\",\"Lawn 2\"]}}");
  CHECK(r.status == 200 && r.body.find("\"program\":\"D\"") != std::string::npos &&
        r.body.find("\"smart\":{\"on\":true,\"win_from\":180,\"win_to\":540,\"groups\":[\"Lawn 1\",\"Lawn 2\"]}") != std::string::npos,
        "smart: turned on for program D, with its lawns");
  r = a.handle("GET", "/api/smart", "");
  CHECK(r.body.find("\"also_in\":[]") != std::string::npos, "smart: no zone watered twice");
  CHECK(r.body.find("\"zone\":1,\"on\":true,\"program\":\"D\"") != std::string::npos, "smart: zone 1 watered by D");
  CHECK(store.find("szone\t1\t0.400\ttall_fescue\tloam\tfull\t1.00\t0.700\t1.000\t1.000\t0\t\t-1\t-1\t0\t0\t0\n") != std::string::npos &&
        store.find("sprog\tD\t1\t180\t540\tLawn 1\tLawn 2\n") != std::string::npos && store.find("zgroup\t1\tLawn 1\n") != std::string::npos,
        "smart: zones, the program and the lawns saved");
  CHECK(a.handle("PUT", "/api/programs/D", "{\"run_times\":[{\"zone\":1,\"minutes\":10}]}").status == 409,
        "smart: the program's schedule is smart watering's to set");
  r = a.handle("POST", "/api/smart/preview", "");
  CHECK(r.status == 200 && r.body.find("\"water\":true") != std::string::npos && r.body.find("\"start_min\":360") != std::string::npos,
        "smart: preview plans 6:00, the start of the calm hours");
  CHECK(sim.obj[0x1D].v[18] != 360, "smart: the preview wrote nothing");
  a.smart_tick();
  CHECK(sim.obj[0x1D].v[18] == 360 && sim.obj[0x1D].v[19] == 1440, "smart: the nightly run set D to start at 6:00, once");
  {
    int on = 0;
    for (int k = 0; k < 7; k++) on += sim.obj[0x10].v[size_t(21 + k)] != 0;
    CHECK(on == 1 && sim.obj[0x10].v[size_t(21 + tom.tm_wday)] != 0, "smart: only tomorrow is on (the forecast shows nothing else due)");
  }
  {
    int w0 = sim.start_writes;
    CHECK(w0 > 0 && a.handle("POST", "/api/smart/run", "").status == 200 && sim.start_writes == w0,
          "smart: a check with the same plan leaves the controller alone (no write)");
  }
  CHECK(sim.obj[0x15].v[66] >= 115 * 60 && sim.obj[0x15].v[66] <= 135 * 60 && sim.obj[0x15].v[67] == 0,
        "smart: zone 1 about two hours, zone 2 (not due) none");
  CHECK(sim.obj[0x18].v[3] == 100, "smart: seasonal adjust at 100% so the minutes mean what they say");
  r = a.handle("GET", "/api/smart", "");
  CHECK(r.body.find("\"summary\":\"Watering 1 zone at 6:00") != std::string::npos, "smart: the plan explained");
  CHECK(a.handle("GET", "/api/activity", "").body.find("Smart watering") != std::string::npos, "smart: logged");
  // the next night: the run happened (history), a day of ET passed
  Api b(ctl, [&] { return store; }, [&](const std::string& x) { store = x; }, "<html>", "lb-test01");
  CHECK(b.handle("GET", "/api/smart", "").body.find("\"deficit_in\":0.70") != std::string::npos, "smart: the balance survives a restart");
  // the next evening: zone 1 ran 28 minutes at 7:00 (in the run history), and a day of ET0 (7.6 mm) passed
  int64_t now2 = now + 86400;
  std::string store0 = store;
  std::string hist = std::to_string(mid + 6 * 3600) + "\t7380\t1\tD\tschedule\t\n";
  Api c2(ctl, [&] { return store; }, [&](const std::string& x) { store = x; }, "<html>", "lb-test01");
  c2.set_clock([&] { return now2; });
  c2.set_history_store([&] { return hist; }, [](const std::string&) {});
  c2.set_weather_fetch([&](const std::string&, const std::string&, std::string& body, std::string&) { body = wx; return true; });
  c2.smart_tick();
  r = c2.handle("GET", "/api/smart", "");
  // June (tall fescue 0.8 x 0.88/0.7875 = 0.894). Zone 1: 0.70 + 0.299 x 0.894 (0.267) - 123 min at 0.4 in/hr less
  // 2% wind and 4.75% evaporation (the test's flat 0.32 mm/hour) (0.765) = 0.20. Zone 2 (shade 0.6): 0.160.
  CHECK(r.body.find("\"zone\":1,\"on\":true,\"program\":\"D\",\"rate_in_hr\":0.40,\"heads\":\"\",\"plant\":\"tall_fescue\",\"soil\":\"loam\",\"sun\":\"full\",\"sun_from\":-1,\"sun_to\":-1,\"sun_at\":0,\"new_until\":0,\"adjust\":1.00,\"deficit_in\":0.20") != std::string::npos,
        "smart: next night, what ran is credited and the day's use added");
  CHECK(r.body.find("\"sun\":\"shade\",\"sun_from\":-1,\"sun_to\":-1,\"sun_at\":0,\"new_until\":0,\"adjust\":1.00,\"deficit_in\":0.16") != std::string::npos, "smart: shade uses less");
  {   // the same night on drip: all of the 0.82 in counts (0.70 + 0.267 - 0.82 = 0.147)
    std::string store3 = store0;
    Api c3(ctl, [&] { return store3; }, [&](const std::string& x) { store3 = x; }, "<html>", "lb-test01");
    int64_t now3 = now;
    c3.set_clock([&] { return now3; });
    c3.set_history_store([&] { return hist; }, [](const std::string&) {});
    c3.set_weather_fetch([&](const std::string&, const std::string&, std::string& body, std::string&) { body = wx; return true; });
    CHECK(c3.handle("PUT", "/api/smart", "{\"zones\":[{\"zone\":1,\"heads\":\"drip\"},{\"zone\":9,\"rate_in_hr\":1,\"new_days\":1}]}").status == 200, "smart: zone 1 on drip, zone 9 new on its own");
    now3 = now2;
    c3.smart_tick();
    CHECK(c3.handle("GET", "/api/smart", "").body.find("\"deficit_in\":0.15") != std::string::npos, "smart: drip loses nothing to wind or evaporation");
    now3 += 86400;
    c3.smart_tick();   // hung here once: naming an ungrouped new lawn took a lock it already had
    CHECK(c3.handle("GET", "/api/activity", "").body.find("Zone 9 is established") != std::string::npos, "smart: an ungrouped new lawn grows up");
  }
  // The day after: at 17:30 it asks about the zone that had a good drink yesterday, once
  now2 = mid + 86400 + 17 * 3600 + 30 * 60;
  c2.smart_tick();
  r = c2.handle("GET", "/api/smart", "");
  CHECK(r.body.find("\"ask\":{\"zone\":1,") != std::string::npos && r.body.find("\"reason\":\"watered\"") != std::string::npos,
        "smart: asks how the zone that was watered yesterday looks");
  CHECK(c2.handle("GET", "/api/activity", "").body.find("How's the Lawn 1 looking?") != std::string::npos, "smart: as a notification");
  now2 += 60;
  c2.smart_tick();
  CHECK(c2.handle("GET", "/api/activity", "").body.find("How's the Lawn 1 looking?") == c2.handle("GET", "/api/activity", "").body.rfind("How's the Lawn 1 looking?"),
        "smart: one question a day");
  CHECK(c2.handle("POST", "/api/smart/report", "{\"zone\":1,\"looks\":\"purple\"}").status == 400, "smart: dry, fine or soggy only");
  CHECK(c2.handle("PUT", "/api/smart", "{\"check_ins\":\"no\"}").status == 400, "smart: check_ins is a yes or no");
  CHECK(c2.handle("POST", "/api/smart/report", "{\"zone\":5,\"looks\":\"dry\"}").status == 400, "smart: only zones it waters");
  r = c2.handle("POST", "/api/smart/report", "{\"zone\":1,\"looks\":\"soggy\"}");
  CHECK(r.status == 200 && r.body.find("\"learned\":\"Soggy, so it stays wet longer than expected") != std::string::npos, "smart: a look teaches it");
  CHECK(r.body.find("\"ask\":null") != std::string::npos && r.body.find("\"use_k\":0.87") != std::string::npos &&
        r.body.find("\"looks\":1") != std::string::npos, "smart: the question answered, the zone a little slower to dry");
  CHECK(store.find("\t0.870\t1.000\t1\t\t-1\t-1\t0\t0\t0\n") != std::string::npos, "smart: what it learned is saved");
  // Groups: zone 2 joins zone 1's lawn and takes its settings; a look at one teaches both
  r = c2.handle("PUT", "/api/smart", "{\"zones\":[{\"zone\":1,\"group\":\"Front lawn\"},{\"zone\":2,\"rate_in_hr\":1.5,\"heads\":\"spray\",\"group\":\"Front lawn\"}]}");
  CHECK(r.status == 200 && c2.handle("PUT", "/api/programs/D/meta", "{\"smart\":{\"groups\":[\"Front lawn\"]}}").status == 200, "smart: the lawn renamed in D");
  r = c2.handle("GET", "/api/smart", "");
  CHECK(r.body.find("\"zone\":2,\"on\":true,\"program\":\"D\",\"rate_in_hr\":1.50,\"heads\":\"spray\",\"plant\":\"tall_fescue\",\"soil\":\"loam\",\"sun\":\"full\"") != std::string::npos &&
        r.body.find("\"use_k\":0.87,\"hold_k\":1.00,\"looks\":1,\"group\":\"Front lawn\"}") != std::string::npos,
        "smart: joining a lawn takes its settings and what it learned, not its sprinklers");
  CHECK(c2.handle("PUT", "/api/smart", "{\"zones\":[{\"zone\":1,\"group\":\"bad\\tname\"}]}").status == 400, "smart: no tabs in a group name");
  CHECK(c2.handle("PUT", "/api/smart", "{\"zones\":[{\"zone\":2,\"sun_from\":900,\"sun_to\":600}]}").status == 400, "smart: sun hours in order");
  r = c2.handle("PUT", "/api/smart", "{\"zones\":[{\"zone\":2,\"sun_to\":960}]}");
  CHECK(r.body.find("\"sun_from\":-1,\"sun_to\":960,\"sun_at\":" + std::to_string(now2)) != std::string::npos, "smart: shade from 4 pm, as seen today");
  CHECK(c2.handle("PUT", "/api/smart", "{\"zones\":[{\"zone\":2,\"slope\":101}]}").status == 400 &&
        c2.handle("PUT", "/api/smart", "{\"zones\":[{\"zone\":2,\"slope\":-1}]}").status == 400 &&
        c2.handle("PUT", "/api/smart", "{\"zones\":[{\"zone\":2,\"slope\":\"steep\"}]}").status == 400, "smart: a slope is 0 to 100 percent");
  r = c2.handle("PUT", "/api/smart", "{\"zones\":[{\"zone\":2,\"slope\":8}]}");
  CHECK(r.body.find("\"slope\":8") != std::string::npos && r.body.find("\"slope\":0") != std::string::npos, "smart: a slope is the zone's own, not its lawn's");
  {
    Api again(ctl, [&] { return store; }, [](const std::string&) {}, "<html>", "lb-test01");
    CHECK(again.handle("GET", "/api/smart", "").body.find("\"slope\":8") != std::string::npos, "smart: a slope survives a restart");
    std::string old = store;   // as 0.1.4 saved it: no slope at the end
    for (size_t i = old.find("szone\t"); i != std::string::npos; i = old.find("szone\t", i + 1)) {
      size_t e = old.find('\n', i), t = old.rfind('\t', e);
      old.erase(t, e - t);
    }
    Api from014(ctl, [&] { return old; }, [](const std::string&) {}, "<html>", "lb-test01");
    std::string b = from014.handle("GET", "/api/smart", "").body;
    CHECK(b.find("\"zone\":2,") != std::string::npos && b.find("\"slope\":0") != std::string::npos && b.find("\"slope\":8") == std::string::npos,
          "smart: zones saved by 0.1.4 load, flat");
  }
  CHECK(c2.handle("GET", "/api/info", "").body.find("\"slope\"") != std::string::npos, "the module says it takes slopes");
  r = c2.handle("PUT", "/api/smart", "{\"zones\":[{\"zone\":2,\"soil\":\"clay\",\"sun\":\"part\"}]}");
  CHECK(r.body.find("\"zone\":1,\"on\":true,\"program\":\"D\",\"rate_in_hr\":0.40,\"heads\":\"\",\"plant\":\"tall_fescue\",\"soil\":\"clay\",\"sun\":\"full\"") != std::string::npos,
        "smart: soil set on one zone of a lawn is the whole lawn's; sun stays the zone's own");
  r = c2.handle("POST", "/api/smart/report", "{\"zone\":2,\"looks\":\"soggy\"}");
  CHECK(r.status == 200 && r.body.find("\"looks\":2,\"group\":\"Front lawn\"},{\"zone\":2") != std::string::npos, "smart: a look at one part teaches the whole lawn");
  CHECK(c2.handle("GET", "/api/activity", "").body.find("Front lawn looks soggy") != std::string::npos, "smart: logged by the lawn's name");
  {   // just part of it: only that zone learns
    auto part = [&](int zone) {
      std::string b = c2.handle("GET", "/api/smart", "").body;
      size_t i = b.find("{\"zone\":" + std::to_string(zone) + ",\"on\""), j = b.find("\"deficit_in\"", i);
      return b.substr(j, b.find("}", j) - j);
    };
    std::string one = part(1), two = part(2);
    CHECK(c2.handle("POST", "/api/smart/report", "{\"zones\":[2],\"looks\":\"dry\"}").status == 200, "smart: a look at part of a lawn");
    CHECK(part(1) == one && part(2) != two && part(2).find("\"looks\":3") != std::string::npos, "smart: only the part looked at learns");
    CHECK(c2.handle("GET", "/api/activity", "").body.find("Front lawn looks dry") == std::string::npos, "smart: and it's logged as that part");
    CHECK(c2.handle("POST", "/api/smart/report", "{\"zones\":[],\"looks\":\"dry\"}").status == 400 &&
          c2.handle("POST", "/api/smart/report", "{\"zones\":[2,5],\"looks\":\"dry\"}").status == 400 &&
          c2.handle("POST", "/api/smart/report", "{\"zone\":1,\"zones\":[2],\"looks\":\"dry\"}").status == 400, "smart: the parts must be ones it waters");
  }
  CHECK(store.find("\tspray\t-1\t960\t" + std::to_string(now2) + "\t0\t8\n") != std::string::npos && store.find("zgroup\t2\tFront lawn\n") != std::string::npos,
        "smart: the group is saved");
  // Check-ins off: none waiting, none asked, and it stays off after a restart
  now2 += 3 * 86400;   // a later late afternoon, when it would otherwise ask
  r = c2.handle("PUT", "/api/smart", "{\"check_ins\":false}");
  CHECK(r.status == 200 && r.body.find("\"check_ins\":false") != std::string::npos, "smart: check-ins turned off");
  size_t asks = 0;
  for (size_t i = 0; (i = c2.handle("GET", "/api/activity", "").body.find("looking?", i)) != std::string::npos; i++) asks++;
  c2.smart_tick();
  size_t asks2 = 0;
  for (size_t i = 0; (i = c2.handle("GET", "/api/activity", "").body.find("looking?", i)) != std::string::npos; i++) asks2++;
  CHECK(asks2 == asks && c2.handle("GET", "/api/smart", "").body.find("\"ask\":null") != std::string::npos, "smart: no questions while they're off");
  CHECK(store.find("\t0\t0\nsprog") != std::string::npos, "smart: check-ins off is saved");
  CHECK(c2.handle("PUT", "/api/smart", "{\"check_ins\":true}").body.find("\"check_ins\":true") != std::string::npos, "smart: and back on");
  CHECK(c2.handle("PUT", "/api/programs/A", "{\"run_times\":[{\"zone\":1,\"minutes\":10}]}").status == 200, "smart: zone 1 put in A too");
  r = c2.handle("GET", "/api/smart", "");
  CHECK(r.body.find("\"also_in\":[{\"zone\":1,\"program\":\"A\",\"seconds\":600}]") != std::string::npos,
        "smart: warns that zone 1 is also in program A (it would get watered twice)");
  c2.handle("PUT", "/api/programs/A", "{\"run_times\":[{\"zone\":1,\"seconds\":0}]}");
  CHECK(c2.handle("GET", "/api/smart", "").body.find("\"also_in\":[]") != std::string::npos, "smart: and the warning goes once it's out");
  CHECK(r.body.find("Nothing needs water tomorrow") != std::string::npos && sim.obj[0x10].v[size_t(21 + (tom.tm_wday + 1) % 7)] == 0,
        "smart: nothing due, so D is off tomorrow");
  // Two smart programs: a lawn moves from one to the other, and the second fits around the first's watering
  {
    std::string st2;
    Api m(ctl, [] { return std::string(); }, [&](const std::string& x) { st2 = x; }, "<html>", "lb-test01");
    m.set_clock([&] { return now; });
    m.set_history_store([] { return std::string(); }, [](const std::string&) {});
    m.set_weather_fetch([&](const std::string&, const std::string&, std::string& body, std::string&) { body = wx; return true; });
    m.handle("PUT", "/api/weather", "{\"lat\":35.37,\"lon\":-119.02}");
    m.handle("PUT", "/api/smart", "{\"zones\":[{\"zone\":1,\"group\":\"Front\",\"rate_in_hr\":0.4,\"plant\":\"tall_fescue\",\"deficit_in\":0.7},"
                                  "{\"zone\":2,\"group\":\"Back\",\"rate_in_hr\":0.5,\"plant\":\"tall_fescue\",\"deficit_in\":0.7}]}");
    CHECK(m.handle("PUT", "/api/programs/D/meta", "{\"smart\":{\"on\":true,\"groups\":[\"Front\",\"Back\"]}}").status == 200, "two: D waters both");
    r = m.handle("PUT", "/api/programs/B/meta", "{\"smart\":{\"on\":true,\"groups\":[\"Back\"]}}");
    CHECK(r.status == 200 && r.body.find("\"groups\":[\"Front\"]") != std::string::npos, "two: Back moves from D to B");
    r = m.handle("POST", "/api/smart/preview", "");
    size_t pb = r.body.find("\"program\":\"B\""), pd = r.body.find("\"program\":\"D\"");
    auto start_after = [&](size_t at) { size_t k = r.body.find("\"start_min\":", at); return k == std::string::npos ? -1 : std::atoi(r.body.c_str() + k + 12); };
    CHECK(pb != std::string::npos && pd != std::string::npos && start_after(pb) == 360, "two: B waters Back at 6:00");
    int d0 = start_after(pd), d1 = d0 + 10500 / 60;   // Front: 175 minutes; Back: 4 rounds of 25 from 6:00, 30 apart
    bool clear = true;
    for (int b0 : {360, 415, 470, 525}) clear &= d1 <= b0 || d0 >= b0 + 25;
    CHECK(d0 >= 0 && clear, "two: D waters Front around B's rounds, not at the same time");
    CHECK(m.handle("PUT", "/api/programs/D/meta", "{\"smart\":{\"on\":false}}").status == 200 &&
          m.handle("GET", "/api/smart", "").body.find("\"zone\":1,\"on\":false") != std::string::npos, "two: D off, Front isn't watered");
  }
  // A test build's saved settings (before smart watering moved onto programs): the zones and their lawns load
  {
    Api o(ctl, [] { return std::string("smart\t1\t3\t180\t540\t0\t0\t1\t0\nszone\t11\t1\t1.500\ttall_fescue\tsand\tfull\t1.00\t0.100\t1.000\t1.000\t0\tspray\tBack Lawn\t-1\t-1\t0\t0\t0\n"); },
          [](const std::string&) {}, "<html>", "lb-test01");
    r = o.handle("GET", "/api/smart", "");
    CHECK(r.body.find("\"zone\":11,\"on\":false,\"program\":\"\",\"rate_in_hr\":1.50,\"heads\":\"spray\",\"plant\":\"tall_fescue\",\"soil\":\"sand\"") != std::string::npos &&
          r.body.find("\"group\":\"Back Lawn\"") != std::string::npos && r.body.find("\"programs\":[]") != std::string::npos,
          "old save: the zone and its lawn load; no program is smart until turned on");
  }
  // The extras: a hot afternoon cools the fescue; a new lawn is kept damp. The module starts them zone by zone.
  {
    auto stop = std::make_shared<Command>();
    stop->type = CmdType::Stop;
    ctl.submit(stop, 5000);
    CHECK(wait_for([&] { return ctl.status().active.empty() && ctl.status().queue.empty(); }), "extras: the controller is idle");
    struct tm hot{};
    hot.tm_year = 2026 - 1900; hot.tm_mon = 6; hot.tm_mday = 15; hot.tm_hour = 13; hot.tm_min = 5; hot.tm_isdst = -1;
    int64_t xnow = int64_t(mktime(&hot));
    std::string xwx = smart_meteo(xnow - xnow % 3600 - 24 * 3600, 72, 9, [](int64_t) { return 6.0; }, nullptr, [](int64_t) { return 40.0; });
    Api x(ctl, [&] { return store; }, [&](const std::string& v) { store = v; }, "<html>", "lb-test01");
    x.set_clock([&] { return xnow; });
    x.set_history_store([] { return std::string(); }, [](const std::string&) {});
    x.set_weather_fetch([&](const std::string&, const std::string&, std::string& body, std::string&) { body = xwx; return true; });
    x.smart_tick();
    CHECK(x.handle("GET", "/api/activity", "").body.find("Cooling") == std::string::npos, "extras: cooling is off unless asked for");
    r = x.handle("PUT", "/api/smart", "{\"cool\":true}");
    CHECK(r.status == 200 && r.body.find("\"cool\":true") != std::string::npos && store.find("\t1\n") != std::string::npos, "extras: cooling turned on, and saved");
    x.smart_tick();
    CHECK(x.handle("GET", "/api/activity", "").body.find("Cooling Front lawn for a 104 °F afternoon") != std::string::npos, "extras: a 104 °F afternoon cools the lawn");
    x.smart_tick();
    CHECK(wait_for([&] { return sim.zone_running == 1; }), "extras: zone 1 sprayed first");
    CHECK(extra_minutes(kCoolIn, 0.4, 2, 5) == 5 && extra_minutes(kCoolIn, 3, 2, 5) == 2 && extra_minutes(kNewLawnIn, 1.5, 2, 10) == 4,
          "extras: a few minutes, not a watering");
    ctl.submit(stop, 5000);
    CHECK(wait_for([&] { return ctl.status().active.empty() && ctl.status().queue.empty(); }), "extras: idle again");
    x.smart_tick();
    CHECK(wait_for([&] { return sim.zone_running == 2; }), "extras: then zone 2");
    ctl.submit(stop, 5000);
    wait_for([&] { return ctl.status().active.empty() && ctl.status().queue.empty(); });
    xnow += 30 * 60;
    x.smart_tick();
    CHECK(sim.zone_running == 0, "extras: once a day");
    // A new lawn: three short waterings a day, out of the morning plan, back to normal when its days are up
    r = x.handle("PUT", "/api/smart", "{\"cool\":false,\"zones\":[{\"zone\":2,\"new_days\":14}]}");
    CHECK(r.status == 200 && r.body.find("\"new_until\":0") == std::string::npos, "new lawn: the whole lawn is new");
    hot.tm_mday = 16; hot.tm_hour = 9; hot.tm_min = 5;
    xnow = int64_t(mktime(&hot));
    x.smart_tick();
    CHECK(x.handle("GET", "/api/activity", "").body.find("Keeping Front lawn damp") != std::string::npos, "new lawn: kept damp in the morning");
    x.smart_tick();
    CHECK(wait_for([&] { return sim.zone_running == 1; }), "new lawn: zone 1 runs");
    ctl.submit(stop, 5000);
    wait_for([&] { return ctl.status().active.empty() && ctl.status().queue.empty(); });
    x.smart_tick();
    ctl.submit(stop, 5000);
    wait_for([&] { return ctl.status().active.empty() && ctl.status().queue.empty(); });
    r = x.handle("POST", "/api/smart/preview", "");
    CHECK(r.status == 200 && r.body.find("\"water\":true") == std::string::npos, "new lawn: not in the morning plan");
    xnow += 15 * 86400;
    x.smart_tick();
    CHECK(x.handle("GET", "/api/activity", "").body.find("Front lawn is established") != std::string::npos &&
          x.handle("GET", "/api/smart", "").body.find("\"new_until\":0") != std::string::npos, "new lawn: established after its days");
  }
  test_limits(ctl, sim);
  {   // feeding on the Api: learns the yard's year once, settings and the log survive a restart
    int archive = 0;
    Api fa(ctl, [&] { return store; }, [&](const std::string& x) { store = x; }, "<html>", "lb-test01");
    fa.set_clock([&] { return now; });
    fa.set_history_store([] { return std::string(); }, [](const std::string&) {});
    fa.set_weather_fetch([&](const std::string& host, const std::string& path, std::string& body, std::string& err) {
      if (host != "archive-api.open-meteo.com" || path.find("latitude=35.37&longitude=-119.02") == std::string::npos) { err = "offline"; return false; }
      archive++;
      body = archive_year(atoi(path.c_str() + path.find("start_date=") + 11), kDryValley);
      return true;
    });
    fa.handle("PUT", "/api/weather", "{\"lat\":35.37,\"lon\":-119.02}");
    r = fa.handle("GET", "/api/feeding", "");
    CHECK(r.status == 200 && r.body.find("\"climate\":{\"ok\":false,\"loading\":true") != std::string::npos &&
          r.body.find("\"group\":\"Front lawn\"") != std::string::npos && r.body.find("\"why\":\"Learning your yard's year\"") != std::string::npos,
          "feeding: asks for the yard's year");
    fa.feeding_tick();
    r = fa.handle("GET", "/api/feeding", "");
    CHECK(archive == 10 && r.body.find("\"climate\":{\"ok\":true,\"loading\":false,\"located\":true,\"years\":10") != std::string::npos,
          "feeding: ten years, one request each");
    CHECK(fa.handle("PUT", "/api/feeding", "{\"group\":\"Nowhere\",\"area_sqft\":10}").status == 400, "feeding: only zone groups");
    CHECK(fa.handle("PUT", "/api/feeding", "{\"group\":\"Front lawn\",\"bag\":{\"n\":60,\"p\":30,\"k\":20}}").status == 400, "feeding: a bag adds up to 100 at most");
    r = fa.handle("PUT", "/api/feeding", "{\"group\":\"Front lawn\",\"area_sqft\":2000,\"bag\":{\"n\":32,\"p\":0,\"k\":10,\"slow\":null}}");
    CHECK(r.status == 200 && r.body.find("\"area_sqft\":2000,\"clippings\":true,\"budget\":0,\"bag\":{\"n\":32,\"p\":0,\"k\":10,\"slow\":null}") != std::string::npos &&
          r.body.find("\"plan\":[{\"date\":") != std::string::npos, "feeding: a lawn's size and bag");
    r = fa.handle("POST", "/api/feeding/fed", "{\"group\":\"Front lawn\",\"lb\":3}");
    CHECK(r.status == 200 && r.body.find("\"n\":0.48,\"lb\":3.0,\"what\":\"32-0-10\"") != std::string::npos, "feeding: 3 lb of 32-0-10 on 2,000 sq ft is 0.48 lb N");
    Api fb(ctl, [&] { return store; }, [&](const std::string& x) { store = x; }, "<html>", "lb-test01");
    fb.set_clock([&] { return now; });
    r = fb.handle("GET", "/api/feeding", "");
    CHECK(r.body.find("\"years\":10") != std::string::npos && r.body.find("\"what\":\"32-0-10\"") != std::string::npos &&
          r.body.find("\"area_sqft\":2000") != std::string::npos, "feeding: the year, settings and log survive a restart");
    CHECK(fb.handle("POST", "/api/feeding/unfed", "{\"group\":\"Front lawn\",\"at\":" + std::to_string(now) + "}").status == 200 &&
          fb.handle("GET", "/api/feeding", "").body.find("\"log\":[]") != std::string::npos, "feeding: a logged feeding can be taken back");
  }
  {   // valve boxes: where they're buried and whose valves are in them
    Api va(ctl, [&] { return store; }, [&](const std::string& x) { store = x; }, "<html>", "lb-test01");
    va.set_clock([&] { return now; });
    CHECK(va.handle("GET", "/api/valves", "").body == "{\"valves\":[]}", "valves: none to start");
    for (const char* bad : {"{}", "{\"zones\":[],\"note\":\"x\"}", "{\"zones\":[1]}", "{\"zones\":[99],\"note\":\"x\"}", "{\"zones\":[1.5],\"note\":\"x\"}",
                            "{\"zones\":[1],\"lat\":10}", "{\"zones\":[1],\"lat\":91,\"lon\":0}", "{\"zones\":[1],\"lat\":\"10\",\"lon\":0}"})
      CHECK(va.handle("POST", "/api/valves", bad).status == 400, "valves: a bad box is refused");
    r = va.handle("POST", "/api/valves", "{\"zones\":[2,1,2],\"lat\":10.1234567,\"lon\":-20.7654321,\"accuracy_m\":4.5,\"note\":\"3 ft left\\tof the hose bib\"}");
    CHECK(r.status == 200 && r.body.find("{\"id\":1,\"zones\":[1,2],\"lat\":10.1234567,\"lon\":-20.7654321,\"accuracy_m\":4.5,\"note\":\"3 ft left of the hose bib\"") != std::string::npos,
          "valves: a box two zones share");
    CHECK(va.handle("POST", "/api/valves", "{\"zones\":[3],\"note\":\"By the gate\"}").body.find("{\"id\":2,\"zones\":[3],\"note\":\"By the gate\"") != std::string::npos, "valves: a note alone");
    CHECK(va.status_json().find("10.1234567") == std::string::npos, "valves: the spot isn't in the status");
    {   // the controller's own place, beside them
      for (const char* bad : {"{}", "{\"note\":\"Garage\"}", "{\"lat\":91,\"lon\":0}", "{\"lat\":1}", "{\"lat\":1,\"lon\":2,\"source\":\"guess\"}"})
        CHECK(va.handle("PUT", "/api/valves/controller", bad).status == 400, "controller's place: a bad one is refused");
      CHECK(va.handle("GET", "/api/valves", "").body.find("\"controller\"") == std::string::npos, "controller's place: none to start");
      std::string b = va.handle("PUT", "/api/valves/controller", "{\"lat\":11.7654321,\"lon\":-21.5,\"accuracy_m\":3,\"source\":\"phone\",\"note\":\"Garage,\\tleft wall\"}").body;
      CHECK(b.find("],\"controller\":{\"lat\":11.7654321,\"lon\":-21.5000000,\"accuracy_m\":3.0,\"source\":\"phone\",\"note\":\"Garage, left wall\",\"at\":") != std::string::npos, "controller's place: saved");
      CHECK(va.status_json().find("11.7654321") == std::string::npos && va.handle("GET", "/api/activity", "").body.find("left wall") == std::string::npos, "controller's place: only with the valves");
      CHECK(va.handle("GET", "/api/info", "").body.find("\"place\"") != std::string::npos, "controller's place: in the features");
      CHECK(va.handle("POST", "/api/valves/controller", "{}").status == 405, "controller's place: PUT or DELETE");
    }
    CHECK(va.handle("GET", "/api/activity", "").body.find("hose bib") == std::string::npos, "valves: nor in the activity log");
    r = va.handle("GET", "/api/valves", "");
    Api vb(ctl, [&] { return store; }, [&](const std::string& x) { store = x; }, "<html>", "lb-test01");
    vb.set_clock([&] { return now; });
    CHECK(vb.handle("GET", "/api/valves", "").body == r.body && r.body.find("\"controller\"") != std::string::npos, "valves: survive a restart, the controller's place too");
    CHECK(vb.handle("DELETE", "/api/valves/controller", "").body.find("\"controller\"") == std::string::npos && vb.handle("GET", "/api/valves", "").body.find("\"id\":1") != std::string::npos, "controller's place: removed, the boxes stay");
    r = vb.handle("PUT", "/api/valves/2", "{\"zones\":[2,3],\"note\":\"By the gate\"}");
    CHECK(r.body.find("\"id\":1,\"zones\":[1],") != std::string::npos && r.body.find("\"id\":2,\"zones\":[2,3]") != std::string::npos, "valves: a zone moves to its new box");
    r = vb.handle("PUT", "/api/valves/2", "{\"zones\":[1,2,3],\"note\":\"By the gate\"}");
    CHECK(r.body.find("\"id\":1,") == std::string::npos, "valves: an empty box goes");
    CHECK(vb.handle("PUT", "/api/valves/1", "{\"zones\":[1],\"note\":\"x\"}").status == 404 && vb.handle("DELETE", "/api/valves/2x", "").status == 404 &&
          vb.handle("DELETE", "/api/valves", "").status == 405, "valves: no such box");
    // photos
    std::string jpg = std::string("\xFF\xD8\xFF\xE0") + std::string(5000, 'x'), heic = std::string("\0\0\0\x18", 4) + "ftypheic" + std::string(100, '\0');
    CHECK(vb.handle("PUT", "/api/valves/2/photo", jpg).status == 503, "valve photos: refused with nowhere to keep them");
    std::map<int, std::string> kept;
    bool room = true;
    Api::PhotoStore ps;
    ps.load = [&](int n) { return kept.count(n) ? kept[n] : std::string(); };
    ps.save = [&](int n, const std::string& s) { if (room) kept[n] = s; return room; };
    ps.remove = [&](int n) { kept.erase(n); };
    vb.set_photo_store(ps);
    CHECK(vb.handle("GET", "/api/valves/2/photo", "").status == 404 && vb.handle("PUT", "/api/valves/9/photo", jpg).status == 404 &&
          vb.handle("PUT", "/api/valves/2/photo", "hello there").status == 400 && vb.handle("PUT", "/api/valves/2/photo", jpg + std::string(40000, 'x')).status == 413 &&
          vb.handle("POST", "/api/valves/2/photo", jpg).status == 405, "valve photos: bad requests");
    r = vb.handle("PUT", "/api/valves/2/photo", jpg);
    std::string first = "\"photo\":" + std::to_string(now), second = "\"photo\":" + std::to_string(now + 1);
    CHECK(r.status == 200 && r.body.find(first) != std::string::npos, "valve photos: saved, and the box says so");
    r = vb.handle("GET", "/api/valves/2/photo", "");
    CHECK(r.body == jpg && r.type == "image/jpeg", "valve photos: the same bytes back");
    r = vb.handle("PUT", "/api/valves/2/photo", heic);
    CHECK(r.body.find(second) != std::string::npos && vb.handle("GET", "/api/valves/2/photo", "").type == "image/heic", "valve photos: a new one, marked as changed");
    room = false;
    CHECK(vb.handle("PUT", "/api/valves/2/photo", jpg).status == 503 && kept[2] == heic, "valve photos: no room: the old one stays");
    room = true;
    r = vb.handle("PUT", "/api/valves/2", "{\"zones\":[1,2,3],\"note\":\"By the back gate\"}");
    CHECK(r.body.find(second) != std::string::npos, "valve photos: kept when the box changes");
    {
      Api vc(ctl, [&] { return store; }, [](const std::string&) {}, "<html>", "lb-test01");
      CHECK(vc.handle("GET", "/api/valves", "").body == r.body, "valve photos: remembered after a restart");
    }
    CHECK(vb.handle("DELETE", "/api/valves/2/photo", "").body.find("\"photo\"") == std::string::npos && kept.empty(), "valve photos: removed");
    vb.handle("PUT", "/api/valves/2/photo", jpg);
    r = vb.handle("POST", "/api/valves", "{\"zones\":[1,2,3],\"note\":\"New\"}");
    CHECK(r.body.find("\"id\":3") != std::string::npos && r.body.find("\"id\":2") == std::string::npos && kept.empty(), "valve photos: go when their box does");
    vb.handle("PUT", "/api/valves/3", "{\"zones\":[1],\"note\":\"New\"}");
    vb.handle("PUT", "/api/valves/3/photo", jpg);
    r = vb.handle("PUT", "/api/valves/3", "{\"zones\":[1],\"lat\":10,\"lon\":20,\"accuracy_m\":0.014,\"source\":\"survey\",\"point\":\"V001\",\"note\":\"New\"}");
    CHECK(r.body.find("\"accuracy_m\":0.014,\"source\":\"survey\",\"point\":\"V001\"") != std::string::npos, "valves: a surveyed point, to the centimetre");
    {
      Api vd(ctl, [&] { return store; }, [&](const std::string& x) { store = x; }, "<html>", "lb-test01");
      CHECK(vd.handle("GET", "/api/valves", "").body == r.body, "valves: where it came from survives a restart");
      std::string old = "valve\t7\t2\t10.0000000\t20.0000000\t4.5\t99\t0\tBy the gate\n";
      Api ve(ctl, [&] { return old; }, [&](const std::string&) {}, "<html>", "lb-test01");
      CHECK(ve.handle("GET", "/api/valves", "").body.find("\"accuracy_m\":4.5,\"note\":\"By the gate\",\"at\":99}") != std::string::npos, "valves: boxes saved by older firmware load");
    }
    CHECK(vb.handle("PUT", "/api/valves/3", "{\"zones\":[1],\"lat\":10,\"lon\":20,\"note\":\"Old app\"}").body.find("\"source\":\"survey\",\"point\":\"V001\"") != std::string::npos,
          "valves: an app that doesn't know the source keeps it");
    r = vb.handle("PUT", "/api/valves/3", "{\"zones\":[1],\"lat\":11,\"lon\":20,\"note\":\"Old app\"}");
    CHECK(r.body.find("\"source\"") == std::string::npos && r.body.find("\"point\":\"V001\"") != std::string::npos, "valves: moved, it's no longer the survey's spot");
    CHECK(vb.handle("PUT", "/api/valves/3", "{\"zones\":[1],\"note\":\"x\",\"source\":\"guess\"}").status == 400 &&
          vb.handle("PUT", "/api/valves/3", "{\"zones\":[1],\"note\":\"x\",\"point\":\"" + std::string(41, 'x') + "\"}").status == 400, "valves: bad source or point");
    CHECK(vb.handle("DELETE", "/api/valves/3", "").body == "{\"valves\":[]}" && kept.empty() && store.find("valve\t") == std::string::npos, "valves: removed");
  }
  {   // mowing on the Api: uses feeding's climate; heights, the log and what it learned survive a restart
    Api ma(ctl, [&] { return store; }, [&](const std::string& x) { store = x; }, "<html>", "lb-test01");
    int64_t mnow = now;
    ma.set_clock([&] { return mnow; });
    r = ma.handle("GET", "/api/mowing", "");
    CHECK(r.status == 200 && r.body.find("\"group\":\"Front lawn\",\"lawn\":true,\"ok\":true") != std::string::npos &&
          r.body.find("\"last\":null") != std::string::npos, "mowing: a height and pace before any mowing");
    CHECK(ma.handle("PUT", "/api/mowing", "{\"group\":\"Nowhere\",\"height\":3}").status == 400 &&
          ma.handle("PUT", "/api/mowing", "{\"group\":\"Front lawn\",\"height\":9}").status == 400 &&
          ma.handle("POST", "/api/mowing/mowed", "{\"group\":\"Front lawn\",\"cut\":\"bald\"}").status == 400 &&
          ma.handle("POST", "/api/mowing/unmowed", "{\"group\":\"Front lawn\"}").status == 400, "mowing: bad requests");
    r = ma.handle("PUT", "/api/mowing", "{\"group\":\"Front lawn\",\"height\":3}");
    CHECK(r.body.find("\"own_height\":true,\"height\":3.00") != std::string::npos && r.body.find("\"mow_at\":4.50") != std::string::npos, "mowing: the owner's height");
    CHECK(ma.handle("POST", "/api/mowing/mowed", "{\"group\":\"Front lawn\"}").body.find("\"pace\":1.00") != std::string::npos, "mowing: the first cut teaches nothing");
    mnow += 7 * 86400;
    r = ma.handle("POST", "/api/mowing/mowed", "{\"group\":\"Front lawn\",\"cut\":\"more\"}");
    CHECK(r.status == 200 && r.body.find("\"pace\":1.00") == std::string::npos && r.body.find("\"cut\":\"more\"") != std::string::npos, "mowing: a big cut after a week: it grows faster");
    Api mb(ctl, [&] { return store; }, [&](const std::string& x) { store = x; }, "<html>", "lb-test01");
    mb.set_clock([&] { return mnow; });
    CHECK(mb.handle("GET", "/api/mowing", "").body == r.body, "mowing: survives a restart");
    r = mb.handle("POST", "/api/mowing/unmowed", "{\"group\":\"Front lawn\",\"at\":" + std::to_string(mnow) + "}");
    CHECK(r.status == 200 && r.body.find("\"pace\":1.00") != std::string::npos, "mowing: taking it back unlearns it");
  }
  ctl.stop();
  th.join();
}

void test_mowing() {
  Climate c;
  c.years = 10;
  double pal[12] = {8, 9.5, 11.1, 15.7, 18.6, 24.4, 28.1, 27.5, 24, 18.6, 12.6, 8.7};   // Bakersfield
  for (int m = 0; m < 12; m++) c.month_c[m] = pal[m];
  MowSettings s;
  auto at = [&](int d, bool watered = true) { return plan_mowing(c, "tall_fescue", watered, s, {}, d); };
  CHECK(at(20270501).height == 3.5 && !at(20270501).raised && at(20270501).mow_at == 5.25, "mowing: fescue at 3.5 in, cut by 5.25");
  CHECK(at(20270520).height == 4 && at(20270520).raised && at(20270815).height == 4 && at(20270905).height == 3.5, "mowing: 4 in from mid-May through August");
  CHECK(at(20270715, false).height == 3.5, "mowing: not raised when it isn't smart watered");
  MowPlan may = at(20270510), jul = at(20270710), jan = at(20270110);
  CHECK(may.days >= 7 && may.days <= 12 && jul.days > may.days && jul.days <= 20, "mowing: quickest in May, slower in July but not stopped");
  CHECK(jan.state == "resting" && jan.days > 35, "mowing: resting in January");
  CHECK(plan_mowing(c, "bermuda", true, s, {}, 20271220).state == "resting", "mowing: bermuda dormant in winter");
  CHECK(!plan_mowing(c, "shrubs", true, s, {}, 20270510).ok, "mowing: shrubs aren't mowed");
  // the window: a fifth of the growth either side
  struct tm t = {};
  t.tm_year = 127, t.tm_mon = 4, t.tm_mday = 1, t.tm_hour = 12, t.tm_isdst = -1;
  Mowed m;
  m.at = int64_t(mktime(&t));
  auto on = [&](int d) { return plan_mowing(c, "tall_fescue", true, s, {m}, d); };
  CHECK(on(20270501).last == 20270501 && on(20270501).now_in == 3.5 && on(20270503).state == "wait", "mowing: just cut");
  int from = on(20270502).from, to = on(20270502).to;
  CHECK(days_between(20270501, from) >= 6 && days_between(from, to) >= 2 && days_between(from, to) <= 6 &&
        on(from).state == "due" && on(add_days(to, 1)).state == "late", "mowing: due in a window, then late");
  // learning
  int week = 20270510;
  double k0 = learn_mowing(c, "tall_fescue", true, s, 20270501, week, "third");
  CHECK(std::fabs(k0 - 1) < 0.15, "mowing: about a third when expected: about right");
  CHECK(learn_mowing(c, "tall_fescue", true, s, 20270501, week, "more") > 1.1 && learn_mowing(c, "tall_fescue", true, s, 20270501, week, "tips") < 0.9,
        "mowing: more came off: faster; just the tips: slower");
  CHECK(learn_mowing(c, "tall_fescue", true, s, 20270501, 20270504, "tips") == 1, "mowing: a trim after three days is no surprise");
  CHECK(learn_mowing(c, "tall_fescue", true, s, 20270501, week, "") == 1 && learn_mowing(c, "tall_fescue", true, s, 20270201, 20270510, "more") == 1,
        "mowing: nothing said, or too long ago: nothing learned");
}

int main() {
  test_mowing();
  test_proto();
  test_manchester();
  test_controller_and_api();
  test_compatibility();
  test_smart();
  test_feeding();

  // A deaf controller (the 2026-11-25 outage): after 10 unanswered attempts the module goes quiet for a
  // minute, and a port that only recovers after a quiet spell connects again by itself.
  {
    SimLink sim2;
    sim2.stuck = true;
    sim2.stuck_quiet_ms = 30000;
    Controller c2(sim2);
    std::thread t2([&] { c2.run(); });
    CHECK(wait_for([&] { return c2.status().state == "resting"; }, 20000), "goes quiet after repeated unanswered handshakes");
    CHECK(sim2.releases >= 1, "the line was released while resting");
    CHECK(wait_for([&] { return c2.status().connected; }, 20000), "a stuck port that needs a quiet spell reconnects by itself");
    c2.stop();
    t2.join();
  }
  {
    SimLink sim3;
    sim3.unplugged = true;
    Controller c3(sim3);
    std::thread t3([&] { c3.run(); });
    CHECK(wait_for([&] { return c3.status().state == "resting"; }, 20000), "unplugged: rests instead of hammering");
    auto t0 = std::chrono::steady_clock::now();
    c3.stop();
    t3.join();
    CHECK(std::chrono::steady_clock::now() - t0 < std::chrono::seconds(2), "stop() ends a resting session promptly");
    CHECK(c3.last_probe().find("Nothing heard") != std::string::npos, "unplugged: the automatic probe says nothing was heard");
  }

  // ---- debugging and the probe (core/debug.cpp, core/api_debug.cpp)
  {
    // A TM2-like controller: the handshake works but the fast link never answers, so the module can't connect.
    // After its run of failed attempts it probes once by itself, and the report says what it is.
    SimLink st;
    st.tm2 = true;
    Controller ct(st);
    std::thread tt([&] { ct.run(); });
    CHECK(wait_for([&] { return !ct.last_probe().empty(); }, 20000), "TM2-like: an automatic probe after the failed attempts");
    std::string pr = ct.last_probe();
    CHECK(pr.find("Talks like the ESP-TM2") != std::string::npos && pr.find("\"model\":5") != std::string::npos,
          "TM2-like: the probe says so, with its model");
    CHECK(pr.find("\"accepted\":true") != std::string::npos && pr.find("\"ask\":\"02\",\"replies\":[\"82 00 05 01 00\"]") != std::string::npos,
          "TM2-like: the report shows the handshake and the slow-link answer");
    CHECK(!ct.status().connected, "TM2-like: still not connected (that needs TM2 support)");
    ct.stop();
    tt.join();
  }
  {
    SimLink sd;
    Controller cd(sd);
    std::thread td([&] { cd.run(); });
    CHECK(wait_for([&] { return cd.status().connected; }), "debug: connected first");
    Api a(cd, [] { return std::string(); }, [](const std::string&) {}, "<html>", "lb-debug");
    Response r = a.handle("POST", "/api/debug/probe", "");
    CHECK(r.status == 200 && r.body.find("session still open") != std::string::npos && r.body.find("\"model\":9") != std::string::npos,
          "probe on a connected ME3: its session is still open, so it answers on the fast link straight away");
    sd.drop_session();
    r = a.handle("POST", "/api/debug/probe", "");
    CHECK(r.status == 200 && r.body.find("Talks like the ESP-Me3: handshake") != std::string::npos && r.body.find("\"model\":9") != std::string::npos,
          "probe on a fresh ME3: handshake, then the fast link, model 9");
    CHECK(cd.status().state == "debug" && !cd.status().connected, "debugging pauses the normal session");
    CHECK(a.handle("GET", "/api/debug", "").body.find("\"paused_s\":1") != std::string::npos, "the pause is reported");
    CHECK(a.handle("GET", "/api/debug/probe", "").body == r.body, "the report is kept");
    sd.drop_session();
    r = a.handle("POST", "/api/debug/handshake", "");
    CHECK(r.status == 200 && r.body.find("\"ok\":true") != std::string::npos, "raw: the module's handshake");
    r = a.handle("POST", "/api/debug/uart", "{\"frame\":\"02\"}");
    CHECK(r.status == 200 && r.body.find("\"reply\":\"82 00 09 02 0C\"") != std::string::npos, "raw: a question on the fast link");
    CHECK(a.handle("GET", "/api/debug/backup", "").status == 404, "no backup while only reading");
    r = a.handle("POST", "/api/debug/uart", "{\"frame\":\"0C 20 00 01 00 0D 05 00 00 00 00 0C\"}");
    CHECK(r.status == 403 && r.body.find("firmware-update") != std::string::npos, "firmware-update messages are refused");
    CHECK(a.handle("POST", "/api/debug/uart", "{\"frame\":\"0G\"}").status == 400, "bad hex is refused");
    r = a.handle("POST", "/api/debug/uart", "{\"frame\":\"11 0C 00 00\"}");   // set the clock to noon: a write
    CHECK(r.status == 200 && r.body.find("\"reply\":\"01 11\"") != std::string::npos, "raw: a write reaches the controller");
    r = a.handle("GET", "/api/debug/backup", "");
    CHECK(r.status == 200 && r.body.find("\"link\":\"uart\"") != std::string::npos && r.body.find("\"ask\":\"02\"") != std::string::npos,
          "before the first write, a backup was read on the same link");
    CHECK(a.handle("GET", "/api/activity", "").body.find("Sent 11 0C 00 00 to the controller while debugging") != std::string::npos,
          "writes go in the activity log");
    r = a.handle("POST", "/api/debug/manchester", "{\"frames\":\"04 04, 0D\"}");
    CHECK(r.status == 200 && r.body.find("\"sent\":[\"04 04\",\"0D\"]") != std::string::npos, "raw: a burst on the slow link");
    CHECK(a.handle("POST", "/api/debug/end", "").status == 200, "end the pause");
    CHECK(wait_for([&] { return cd.status().connected; }, 20000), "after the pause the module reconnects by itself");
    cd.stop();
    td.join();
  }

  // ---- access: keys, not accounts
  CHECK(to_hex(sha256("abc")) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "SHA-256 of abc (FIPS 180-4 vector)");
  CHECK(to_hex(sha256("")) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", "SHA-256 of nothing");
  CHECK(to_hex(sha256(std::string(1000, 'a'))).substr(0, 16) == "41edece42d63e8d9", "SHA-256 over several blocks");
  {
    // signed by Python's cryptography library: our check accepts a standard P-256 signature
    std::string pub, sig;
    from_hex("6a10537af1c05d35980d682562d76e7c0c523733b15b394f8d6a3a988cf27f451dfc99a8f52615b12ecbbe057a17f698afaeb12b0d481b755e9c1ddd54323650", pub);
    from_hex("c6958585f01e4e43a866c9fdacd4d17bc66b4f0d7e2b9c4b54b2ac6c19a906310b1573a90a7c027971e7fdd98c342b0bbecd8029ae85e36f759faa69d55d7108", sig);
    std::string msg = "GET\n/api/status\n1795650000\ne3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855";
    CHECK(p256_verify(pub, msg, sig), "P-256 signature from an independent implementation verifies");
    CHECK(!p256_verify(pub, msg + "x", sig), "...and fails for a different message");
  }
  {
    SimLink sim4;
    Controller c4(sim4);
    std::thread t4([&] { c4.run(); });
    CHECK(wait_for([&] { return c4.status().connected; }), "access tests: connected");
    std::string store;
    int64_t now = 1795650000;
    Api a(c4, [] { return std::string(); }, [&](const std::string& s) { store = s; }, "<html>", "lb-auth");
    a.set_clock([&] { return now; });
    Phone owner, gardener, stranger;

    CHECK(a.handle("GET", "/api/status", "").status == 200, "unclaimed: open as before");
    now = 40;   // just started: 1970, until it hears the time
    Response r = a.handle("POST", "/api/claim", "{\"key\":\"" + owner.key() + "\",\"name\":\"Nick\"}");
    CHECK(r.status == 200 && r.body.find("turn_off") != std::string::npos, "claim started: turn the dial off");
    now = 1795650000;   // the time arrives while someone's walking to the dial
    std::this_thread::sleep_for(std::chrono::milliseconds(600));
    CHECK(a.handle("GET", "/api/claim", "").body.find("\"stage\":\"turn_off\"") != std::string::npos, "the clock being set doesn't use up the 2 minutes");
    CHECK(a.handle("GET", "/api/status", "").status == 200, "still open until the dial proof is done");
    sim4.dial_off = true;
    CHECK(wait_for([&] { return a.handle("GET", "/api/claim", "").body.find("turn_back") != std::string::npos; }, 5000), "dial OFF seen");
    sim4.dial_off = false;
    CHECK(wait_for([&] { return a.handle("GET", "/api/claim", "").body.find("\"claimed\":true") != std::string::npos; }, 5000),
          "dial back to AUTO: claimed by the phone that asked");
    CHECK(store.find("grant\t" + owner.key() + "\towner") != std::string::npos, "owner grant saved");
    CHECK(a.handle("POST", "/api/claim", "{\"key\":\"" + stranger.key() + "\"}").status == 409, "a second claim is refused");

    CHECK(a.handle("GET", "/api/status", "").status == 401, "claimed: unsigned request refused");
    CHECK(a.handle("GET", "/api/info", "").status == 200, "info stays open (discovery)");
    CHECK(a.handle("GET", "/api/status", "", stranger.sign("GET", "/api/status", "", now)).status == 401, "a stranger's key is refused");
    auto h = owner.sign("GET", "/api/status", "", now);
    CHECK(a.handle("GET", "/api/status", "", h).status == 200, "owner's signed request accepted");
    CHECK(a.handle("GET", "/api/status", "", h).status == 401, "the same signed request can't be replayed");
    CHECK(a.handle("GET", "/api/status", "", owner.sign("GET", "/api/status", "", now - 900)).status == 401, "a stale timestamp is refused");
    auto tampered = owner.sign("PUT", "/api/rain-delay", "{\"days\":1}", now);
    CHECK(a.handle("PUT", "/api/rain-delay", "{\"days\":7}", tampered).status == 401, "a changed body breaks the signature");
    CHECK(a.authorize_events("/api/events", {}).status == 401 &&
          a.authorize_events("/api/events", owner.sign("GET", "/api/events", "", now)).status == 200, "event stream needs a signature too");

    // invite a gardener: operator for zones 1 and 2, for 30 days
    std::string ib = "{\"role\":\"operator\",\"zones\":\"1,2\",\"access_days\":30,\"label\":\"Maria (gardener)\"}";
    r = a.handle("POST", "/api/invites", ib, owner.sign("POST", "/api/invites", ib, now));
    std::string secret;
    CHECK(r.status == 200 && json::get_string(r.body, "secret", secret) && secret.size() == 32, "owner creates an invite");
    CHECK(store.find(secret) == std::string::npos, "the invite secret itself is never stored");
    std::string rb2 = "{\"secret\":\"" + secret + "\",\"key\":\"" + gardener.key() + "\",\"name\":\"Maria\"}";
    r = a.handle("POST", "/api/invites/redeem", rb2);
    CHECK(r.status == 200 && r.body.find("\"role\":\"operator\"") != std::string::npos, "gardener redeems the invite");
    CHECK(a.handle("POST", "/api/invites/redeem", rb2).status == 404, "an invite works once");
    std::string run1 = "{\"minutes\":1}";
    CHECK(a.handle("POST", "/api/zones/2/run", run1, gardener.sign("POST", "/api/zones/2/run", run1, now)).status == 200, "gardener runs zone 2");
    CHECK(a.handle("POST", "/api/zones/5/run", run1, gardener.sign("POST", "/api/zones/5/run", run1, now)).status == 403, "...but not zone 5");
    CHECK(a.handle("POST", "/api/programs/A/run", "", gardener.sign("POST", "/api/programs/A/run", "", now)).status == 403,
          "...nor a whole program, with limited zones");
    std::string prog = "{\"seasonal_pct\":90}";
    CHECK(a.handle("PUT", "/api/programs/A", prog, gardener.sign("PUT", "/api/programs/A", prog, now)).status == 403, "an operator can't edit programs");
    CHECK(a.handle("GET", "/api/grants", "", gardener.sign("GET", "/api/grants", "", now)).status == 403, "an operator can't see who has access");
    r = a.handle("GET", "/api/activity", "", owner.sign("GET", "/api/activity", "", now));
    CHECK(r.body.find("\"who\":\"Maria\",\"what\":\"Ran Zone 2 for 1 min\"") != std::string::npos, "activity log: Maria ran zone 2");
    CHECK(r.body.find("Claimed this controller") != std::string::npos && r.body.find("Joined as operator") != std::string::npos, "activity log: claim and join");

    now += 31 * 86400;   // past the 30 days
    CHECK(a.handle("GET", "/api/status", "", gardener.sign("GET", "/api/status", "", now)).status == 403, "access expires");
    CHECK(a.handle("GET", "/api/status", "", owner.sign("GET", "/api/status", "", now)).status == 200, "the owner's doesn't");

    // revoke, and the last owner can't be removed
    std::string gpath = "/api/grants/" + gardener.id();
    CHECK(a.handle("DELETE", gpath, "", owner.sign("DELETE", gpath, "", now)).status == 200, "owner removes the gardener");
    CHECK(a.handle("GET", "/api/status", "", gardener.sign("GET", "/api/status", "", now)).status == 401, "removed: refused at once");
    std::string opath = "/api/grants/" + owner.id();
    CHECK(a.handle("DELETE", opath, "", owner.sign("DELETE", opath, "", now)).status == 409, "the last owner can't be removed");

    // survives a restart
    Api again(c4, [&] { return store; }, [](const std::string&) {}, "<html>", "lb-auth");
    again.set_clock([&] { return now; });
    CHECK(again.handle("GET", "/api/status", "").status == 401 &&
          again.handle("GET", "/api/status", "", owner.sign("GET", "/api/status", "", now)).status == 200, "access list survives a restart");

    // the owner lost their phone: reset ownership at the dial (three OFF->AUTO turns)
    {
      Phone newphone, interloper;
      std::string ib2 = "{\"role\":\"viewer\",\"access_days\":0,\"label\":\"x\"}";
      CHECK(again.handle("POST", "/api/invites", ib2, owner.sign("POST", "/api/invites", ib2, now)).status == 200, "an open invite before the reset");
      CHECK(again.handle("POST", "/api/claim", "{\"key\":\"" + newphone.key() + "\"}").status == 409, "claiming an owned controller needs reset");
      Response rr = again.handle("POST", "/api/claim", "{\"key\":\"" + newphone.key() + "\",\"name\":\"Nick (new phone)\",\"reset\":true}");
      CHECK(rr.status == 200 && rr.body.find("\"turns_left\":3") != std::string::npos && rr.body.find("\"reset\":true") != std::string::npos,
            "reset started: three turns");
      CHECK(again.handle("POST", "/api/claim", "{\"key\":\"" + interloper.key() + "\",\"reset\":true}").status == 409,
            "another phone can't take over a claim in progress");
      CHECK(again.handle("GET", "/api/status", "", owner.sign("GET", "/api/status", "", now)).status == 200, "the old owner still works meanwhile");
      auto turn = [&](int left_after) {
        sim4.dial_off = true;
        bool off = wait_for([&] { return again.handle("GET", "/api/claim", "").body.find("turn_back") != std::string::npos; }, 5000);
        sim4.dial_off = false;
        if (left_after == 0) return off && wait_for([&] { return again.handle("GET", "/api/claim", "").body.find("\"stage\":\"claimed\"") != std::string::npos; }, 5000);
        return off && wait_for([&] { return again.handle("GET", "/api/claim", "").body.find("\"turns_left\":" + std::to_string(left_after)) != std::string::npos; }, 5000);
      };
      CHECK(turn(2), "first turn counted");
      CHECK(again.handle("GET", "/api/status", "", owner.sign("GET", "/api/status", "", now)).status == 200, "one turn isn't enough to reset");
      CHECK(turn(1) && turn(0), "three turns: reset done");
      CHECK(again.handle("GET", "/api/status", "", owner.sign("GET", "/api/status", "", now)).status == 401, "the lost phone is locked out");
      CHECK(again.handle("GET", "/api/status", "", newphone.sign("GET", "/api/status", "", now)).status == 200, "the new phone is the owner");
      Response g2 = again.handle("GET", "/api/grants", "", newphone.sign("GET", "/api/grants", "", now));
      CHECK(g2.status == 200 && g2.body.find(owner.id()) == std::string::npos && g2.body.find("\"invites\":[]") != std::string::npos,
            "old grants and invites are gone");
      Response act = again.handle("GET", "/api/activity", "", newphone.sign("GET", "/api/activity", "", now));
      CHECK(act.body.find("Reset ownership at the controller") != std::string::npos, "the reset is in the activity log");
    }
    c4.stop();
    t4.join();
  }

  // ---- MQTT 3.1.1 packets (Home Assistant), checked byte for byte against the spec's layout
  {
    std::string c = mqtt::connect("lb-1", "ha", "pw", 60, "lawnbreak/lb-1/status", "offline");
    CHECK(to_hex(c) == "1038" "00044d515454" "04" "e6" "003c" "00046c622d31" "00156c61776e627265616b2f6c622d312f737461747573"
                       "00076f66666c696e65" "00026861" "00027077",
          "CONNECT: MQTT 3.1.1, clean session, retained will, user and password, keepalive 60");
    CHECK(to_hex(mqtt::publish("a/b", "on", true)) == "3107" "0003612f62" "6f6e", "PUBLISH retained");
    CHECK(to_hex(mqtt::subscribe(1, {"x/#"})) == "8208" "0001" "0003782f23" "00", "SUBSCRIBE (QoS 0)");
    std::string big = mqtt::publish("t", std::string(200, 'x'), false);
    CHECK(uint8_t(big[1]) == 0xCB && uint8_t(big[2]) == 0x01 && mqtt::frame_length(big) == long(big.size()), "remaining length over 127 bytes: two bytes");
    CHECK(mqtt::frame_length(big.substr(0, 2)) == 0 && mqtt::frame_length(std::string("\x30\xff\xff\xff\xff\x01", 6)) == -1,
          "frame length: need more, and malformed");
    mqtt::Packet p;
    std::string topic, payload;
    CHECK(mqtt::parse(mqtt::publish("lawnbreak/lb-1/zone/3/set", "OPEN", false), p) && mqtt::parse_publish(p, topic, payload) &&
              topic == "lawnbreak/lb-1/zone/3/set" && payload == "OPEN", "an incoming command parsed");
    std::string q1 = std::string("\x32\x09\x00\x03" "a/b" "\x00\x07" "hi", 11);   // QoS 1: a packet id before the payload
    CHECK(mqtt::parse(q1, p) && mqtt::parse_publish(p, topic, payload) && payload == "hi", "QoS 1 publish: packet id skipped");
    CHECK(mqtt::parse(std::string("\x20\x02\x00\x04", 4), p) && mqtt::connack_code(p) == 4 &&
              mqtt::connack_reason(4) == "wrong user name or password", "CONNACK: a bad password, in words");
  }

  // ---- tunnel crypto, against RFC vectors and Python's cryptography (OpenSSL)
  {
    auto hx = [](const char* h) { std::string r; from_hex(h, r); return r; };
    std::string key, nonce = hx("070000004041424344454647"), aad = hx("50515253c0c1c2c3c4c5c6c7");
    for (int i = 0x80; i < 0xa0; i++) key.push_back(char(i));
    std::string pt = "Ladies and Gentlemen of the class of '99: If I could offer you only one tip for the future, sunscreen would be it.";
    std::string sealed = chacha20poly1305_seal(key, nonce, aad, pt);
    CHECK(to_hex(sealed) == "d31a8d34648e60db7b86afbc53ef7ec2a4aded51296e08fea9e2b5a736ee62d63dbea45e8ca9671282fafb69da92728b1a71de0a9e060b2905d6a5b67ecd3b3692ddbd7f2d778b8c9803aee328091b58fab324e4fad675945585808b4831d7bc3ff4def08e4b7a9de576d26586cec64b61161ae10b594f09e26a7e902ecbd0600691",
          "ChaCha20-Poly1305 matches RFC 8439 2.8.2");
    std::string back;
    CHECK(chacha20poly1305_open(key, nonce, aad, sealed, back) && back == pt, "...and opens again");
    std::string bad = sealed; bad[5] ^= 1;
    CHECK(!chacha20poly1305_open(key, nonce, aad, bad, back), "a flipped bit fails the tag");
    CHECK(!chacha20poly1305_open(key, nonce, aad + "x", sealed, back), "different associated data fails");
    CHECK(to_hex(chacha20poly1305_seal(std::string(32, '\0'), std::string(12, '\0'), "", "")) == "4eb972c9a8fb3a1b382bb4d36f5ffad1", "empty message tag");
    std::string longpt;
    for (int i = 0; i < 1000; i++) longpt.push_back(char(i % 251));
    CHECK(to_hex(sha256(chacha20poly1305_seal(key, nonce, "x", longpt))) == "352e3a059f1f2466dd8d4c34899393276111094fdcc955645ee011409eafd4e6",
          "1000-byte message across many blocks");
    CHECK(to_hex(hmac_sha256("Jefe", "what do ya want for nothing?")) == "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843", "HMAC-SHA256 (RFC 4231 case 2)");
    std::string ikm(22, char(0x0b)), salt, info;
    for (int i = 0; i < 13; i++) salt.push_back(char(i));
    for (int i = 0xf0; i < 0xfa; i++) info.push_back(char(i));
    CHECK(to_hex(hkdf_sha256(ikm, salt, info, 42)) == "3cb25f25faacd57a90434f64d0362f2a2d2d0a90cf1a5a4c5db02d56ecc4c5bf34007208d5b887185865", "HKDF (RFC 5869 case 1)");
    std::string shared;
    CHECK(p256_shared(hx("476e8615953010ae1a4a01580120aeb473ca4dd2e71d4d4ab643f3ced3522309"),
                      hx("8baf04e2dc8b61a5f509d5e687be5810e1ca0467ffa8720477024b6007dfdfe6e2329cfdb3049ff342747a76fa77e5c460a556bd5c514b7221294cd58ab080f5"), shared) &&
          to_hex(shared) == "63b9b9571839722df0652467fc965fa0cdf37bfd5a1b20217b2065078b0fca81", "P-256 ECDH matches OpenSSL");
    std::string a1, A1, b1, B1, s1, s2;
    CHECK(p256_keypair(a1, A1) && p256_keypair(b1, B1) && p256_shared(a1, B1, s1) && p256_shared(b1, A1, s2) && s1 == s2 && a1 != b1,
          "fresh key pairs agree on a secret");
  }

  // ---- the encrypted tunnel, end to end in one process: a phone, the module, a claimed controller
  {
    SimLink sim5;
    Controller c5(sim5);
    std::thread t5([&] { c5.run(); });
    CHECK(wait_for([&] { return c5.status().connected; }), "tunnel tests: connected");
    std::string store5;
    int64_t now5 = int64_t(time(nullptr));
    Api a5(c5, [] { return std::string(); }, [&](const std::string& s) { store5 = s; }, "<html>", "lb-tun");
    Phone owner5;
    store5 += "grant\t" + owner5.key() + "\towner\t\t0\t\t0\tNick\n";   // claimed, as if by the dial
    Api a6(c5, [&] { return store5; }, [&](const std::string& s) { store5 = s; }, "<html>", "lb-tun");
    CHECK(a6.box_pub().size() == 64 && a6.box_pub() == a5.box_pub(), "the module's tunnel key is made once and kept");
    CHECK(a6.handle("GET", "/api/info", "").body.find(to_hex(a6.box_pub())) != std::string::npos, "info publishes the tunnel key");

    std::vector<std::string> out;   // frames the module sends on channel 7
    std::mutex om;
    Tunnel tun(a6, a6.box_priv(), a6.box_pub(), [&] { return c5.status().version; }, [&](uint32_t ch, const std::string& f) {
      if (ch == 7) { std::lock_guard<std::mutex> g(om); out.push_back(f); }
    });
    auto take = [&](int ms = 3000) -> std::string {
      for (int i = 0; i < ms / 10; i++) {
        { std::lock_guard<std::mutex> g(om); if (!out.empty()) { std::string f = out.front(); out.erase(out.begin()); return f; } }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
      }
      return "";
    };
    // phone side of the handshake
    std::string e_priv, e_pub, k_c2m, k_m2c;
    p256_keypair(e_priv, e_pub);
    tun.opened(7);
    tun.frame(7, char(0x01) + e_pub);
    std::string hs = take();
    CHECK(hs.size() == 1 + 64 + 9 + 16 && hs[0] == 0x02, "module answers the handshake");
    std::string f_pub = hs.substr(1, 64), ss1, ss2;
    p256_shared(e_priv, a6.box_pub(), ss1);
    p256_shared(e_priv, f_pub, ss2);
    std::string okm = hkdf_sha256(ss1 + ss2, "", std::string("lawnbreak tunnel v1") + e_pub + f_pub + a6.box_pub(), 64);
    k_c2m = okm.substr(0, 32); k_m2c = okm.substr(32, 32);
    auto nonce = [](uint64_t n) { std::string o(12, '\0'); for (int i = 0; i < 8; i++) o[size_t(4 + i)] = char(n >> (8 * i)); return o; };
    std::string conf;
    CHECK(chacha20poly1305_open(k_m2c, nonce(0), "", hs.substr(65), conf) && conf == "lawnbreak", "phone confirms it's talking to the module that holds the key");
    uint64_t nin = 1, nout = 0;
    auto send = [&](const std::string& json) { tun.frame(7, char(0x03) + chacha20poly1305_seal(k_c2m, nonce(nout++), "", json)); };
    auto recv = [&]() -> std::string {
      std::string f = take(), p;
      if (f.empty() || f[0] != 0x03 || !chacha20poly1305_open(k_m2c, nonce(nin), "", f.substr(1), p)) return "";
      nin++;
      return p;
    };
    auto req = [&](long id, const std::string& m, const std::string& path, const std::string& body) {
      auto h = owner5.sign(m, path, body, now5);
      return "{\"id\":" + std::to_string(id) + ",\"m\":\"" + m + "\",\"p\":\"" + path + "\",\"h\":{\"x-lb-key\":\"" + h["x-lb-key"] +
             "\",\"x-lb-time\":\"" + h["x-lb-time"] + "\",\"x-lb-sig\":\"" + h["x-lb-sig"] + "\"},\"b\":\"" + base64(body) + "\"}";
    };
    send(req(1, "GET", "/api/status", ""));
    std::string r1 = recv(), b1, rb;
    json::get_string(r1, "b", b1);
    unbase64(b1, rb);
    CHECK(r1.find("\"id\":1,\"s\":200") != std::string::npos && rb.find("\"connected\":true") != std::string::npos, "a signed request through the tunnel gets the status");
    std::string rd = "{\"days\":2}";
    send(req(2, "PUT", "/api/rain-delay", rd));
    std::string r2 = recv();
    CHECK(r2.find("\"id\":2,\"s\":200") != std::string::npos && c5.status().rain_delay_days == 2, "a command through the tunnel reaches the controller");
    send("{\"id\":3,\"m\":\"GET\",\"p\":\"/api/status\",\"h\":{},\"b\":\"\"}");
    CHECK(recv().find("\"id\":3,\"s\":401") != std::string::npos, "an unsigned request inside the tunnel is still refused");
    send(req(4, "GET", "/api/events", ""));
    CHECK(recv().find("\"id\":4,\"s\":200") != std::string::npos, "event stream opened through the tunnel");
    tun.tick();
    CHECK(recv().find("\"id\":4,\"ev\":") != std::string::npos, "first status pushed at once");
    send(req(5, "PUT", "/api/rain-delay", "{\"days\":0}"));
    std::string got;
    for (int i = 0; i < 40 && got.find("\"ev\"") == std::string::npos; i++) {
      tun.tick();
      std::string r = recv();
      if (r.find("\"ev\"") != std::string::npos) got = r;
    }
    CHECK(got.find("rain_delay_days\\\":0") != std::string::npos, "a change is pushed to the subscriber");
    // tampering kills the session
    std::string sealed = chacha20poly1305_seal(k_c2m, nonce(nout++), "", req(6, "GET", "/api/status", ""));
    sealed[3] ^= 1;
    tun.frame(7, char(0x03) + sealed);
    send(req(7, "GET", "/api/status", ""));
    CHECK(take(500).empty(), "a tampered frame ends the session (nothing more is answered)");
    // remote access needs a claimed controller
    Api open5(c5, [] { return std::string(); }, [](const std::string&) {}, "<html>", "lb-open");
    CHECK(open5.handle("PUT", "/api/relay", "{\"url\":\"wss://relay.example\"}").status == 409, "an unclaimed controller can't turn on remote access");
    std::string rbody = "{\"url\":\"wss://relay.example\"}";
    Response rr = a6.handle("PUT", "/api/relay", rbody, owner5.sign("PUT", "/api/relay", rbody, now5));
    CHECK(rr.status == 200 && a6.relay_url() == "wss://relay.example" && a6.relay_token().size() == 32, "the owner turns on remote access; a relay token is made");
    CHECK(a6.handle("GET", "/api/info", "").body.find("\"relay\":\"wss://relay.example\"") != std::string::npos, "info tells phones where the relay is");
    {   // off and on again with the same relay keeps the token (the relay refuses any other); a new relay gets a new one
      auto put = [&](const std::string& u) { std::string b = "{\"url\":\"" + u + "\"}"; return a6.handle("PUT", "/api/relay", b, owner5.sign("PUT", "/api/relay", b, now5)).status; };
      std::string first = a6.relay_token();
      CHECK(put("") == 200 && a6.relay_url().empty(), "the owner turns remote access off");
      CHECK(a6.handle("GET", "/api/relay", "", owner5.sign("GET", "/api/relay", "", now5)).body.find("\"last\":\"wss://relay.example\"") != std::string::npos, "off: the module remembers the last relay, so the app can offer it");
      CHECK(put("wss://relay.example") == 200 && a6.relay_token() == first, "back on with the same relay: the same token");
      CHECK(a6.handle("GET", "/api/relay", "", owner5.sign("GET", "/api/relay", "", now5)).body.find("\"last\":\"\"") != std::string::npos, "on: nothing to offer");
      CHECK(put("wss://other.example") == 200 && a6.relay_token() != first && a6.relay_token().size() == 32, "a different relay: a new token");
      CHECK(put("wss://other.example") == 200 && put("") == 200, "off again");
    }
    c5.stop();
    t5.join();
  }
  printf("%d/%d checks passed\n", checks - fails, checks);
  return fails ? 1 : 0;
}
