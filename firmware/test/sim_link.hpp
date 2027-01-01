// A simulated ESP-Me3 behind a Link, for testing the core on any machine. It behaves like ours did on
// the wire (research/02-protocol.md §5.2): Manchester until the handshake and 0E 02, then UART; queue
// page 1 only filled after a page-0 read; drops back to Manchester when told the module went away.
#pragma once
#include <atomic>
#include <chrono>
#include <map>
#include <mutex>
#include <thread>

#include "../core/link.hpp"

namespace rb {

class SimLink : public Link {
 public:
  // test knobs
  std::atomic<bool> controller_uart{false};   // controller's link layer
  // A TM2-like controller (research/05): the same handshake, then it stays on Manchester and answers questions there.
  std::atomic<bool> tm2{false};
  std::atomic<bool> unplugged{false};         // no answers at all
  // A stuck accessory port: ignores everything until the module has left the line quiet for
  // `stuck_quiet_ms` (the 2026-11-25 outage hypothesis). Cleared by such a quiet spell.
  std::atomic<bool> stuck{false};
  int64_t stuck_quiet_ms = 30000;
  std::atomic<int> releases{0};
  std::atomic<bool> dial_off{false};          // the controller's dial turned to OFF
  std::atomic<int> handshakes{0};
  std::atomic<int> rain_delay{0};
  std::atomic<int64_t> clock_base{11 * 3600 + 30 * 60};   // seconds since midnight at now_ = 0
  int clock_day = 25, clock_month = 11, clock_year = 2026;
  std::atomic<int> zone_running{0};   // the zone watering now (0: none); tests may set it with zone_end_ms
  int64_t zone_end_ms = 0;
  std::atomic<int> start_writes{0};    // how many times program start times were written
  // What's queued after it, as the ME3 runs a program zone by zone: {program (0 manual, 1 = A), zone, seconds}.
  struct Step { int program, zone, secs; };
  std::vector<Step> after;
  int running_program = 0;
  bool page0_read = false;
  bool verbose = false;

  void manchester_mode() override {
    if (released_ && now_ - released_at_ >= stuck_quiet_ms) stuck = false;
    released_ = false;
    tx_uart_ = false;
  }
  void uart_mode() override {
    if (released_ && now_ - released_at_ >= stuck_quiet_ms) stuck = false;
    released_ = false;
    tx_uart_ = true;
  }
  void release() override {
    releases++;
    released_ = true;
    released_at_ = now_;
  }

  std::vector<Bytes> manchester_exchange(const std::vector<Bytes>& payloads, int listen_ms) override {
    advance(listen_ms + 20 * int(payloads.size()));
    std::vector<Bytes> out;
    if (unplugged || stuck || controller_uart || tx_uart_) return out;
    for (const Bytes& p : payloads) {
      if (p.size() == 5 && p[0] == 0x06) {
        uint32_t a = be(p, 1);
        uint32_t ta = T(a);
        out.push_back({0x86, uint8_t(ta >> 24), uint8_t(ta >> 16), uint8_t(ta >> 8), uint8_t(ta),
                       uint8_t(b_ >> 24), uint8_t(b_ >> 16), uint8_t(b_ >> 8), uint8_t(b_)});
      } else if (p.size() == 5 && p[0] == 0x07) {
        if (be(p, 1) == T(b_)) { open_ = true; out.push_back({0x87}); }
      } else if (p == Bytes{0x04, 0x04}) {
        out.push_back({0x84, 0x04, 0x01});
      } else if (p == Bytes{0x0D}) {
        out.push_back({0x8D, 0x04, 0x04});
      } else if (tm2 && open_ && p == Bytes{0x02}) {
        out.push_back({0x82, 0x00, 0x05, 0x01, 0x00});
      } else if (tm2 && open_ && p == Bytes{0x0B}) {
        out.push_back({0x8B, 0x02, 0x05, 0x00, 0x00});
      } else if (tm2 && open_ && p == Bytes{0x03, 0x00}) {
        out.push_back({0x83, 0x00, 0x3F, 0x00, 0x00, 0x00});
      } else if (tm2 && p == Bytes{0x0E, 0x02}) {
        out.push_back({0x00, 0x0E, 0x01});   // not supported: it has no fast link
      } else if (p == Bytes{0x0E, 0x02} && open_ && !controller_uart) {   // sent twice; count once
        controller_uart = true;
        handshakes++;
      }
    }
    return out;
  }

  bool uart_request(const Bytes& q, int timeout_ms, Bytes& r, bool& ok) override {
    advance(15);
    std::lock_guard<std::mutex> g(mu_);
    if (unplugged || !controller_uart || !tx_uart_ || q.empty()) { advance(timeout_ms); return false; }
    ok = true;
    tick();
    switch (q[0]) {
      case 0x02: r = {0x82, 0x00, 0x09, 0x02, 0x0C}; break;
      case 0x0B: r = {0x8B, 0x03, 0x0B, 0x00, 0x01, 0xB1, 0x00, 0x19, 0x00}; break;
      case 0x03: r = {0x83, 0x00, 0xFF, 0x1F, 0x00, 0x00}; break;   // zones 1-13
      case 0x3F: {
        r = {0xBF, 0x00, 0, 0, 0, 0};
        int z = zone_running;
        if (z) r[2 + (z - 1) / 8] |= uint8_t(1 << ((z - 1) % 8));
        break;
      }
      case 0x3B:
        if (q.size() > 1 && q[1] == 0) {
          page0_read = true;
          r = {0xBB, 0x00, uint8_t(zone_running ? 0x04 : 0x00), 0x01, 0, 0, 0};
        } else {
          r.assign(50, 0);
          r[0] = 0xBB;
          r[1] = 0x01;
          if (zone_running && page0_read) {
            int left = int((zone_end_ms - now_) / 1000);
            r[2] = uint8_t(running_program); r[3] = uint8_t(zone_running.load()); r[4] = uint8_t(left); r[5] = uint8_t(left >> 8);
            size_t i = 8;   // entries are 6 bytes, <prog> <zone> <secs16 LE> 00 00, as the real queue page lists them
            for (const Step& s : after) {   // the rest of the program
              if (i + 6 > r.size()) break;
              r[i] = uint8_t(s.program); r[i + 1] = uint8_t(s.zone); r[i + 2] = uint8_t(s.secs); r[i + 3] = uint8_t(s.secs >> 8);
              i += 6;
            }
          }
        }
        break;
      case 0x48: r = {0xC8, uint8_t(dial_off ? 0x00 : 0x01)}; break;
      case 0x36: r = {0xB6, uint8_t(rain_delay >> 8), uint8_t(rain_delay)}; break;
      case 0x3E: r = {0xBE, 0x00}; break;
      case 0x10: {   // its own clock: 11:30 on 2026-11-25 until set (SetCurrentTime 0x11 / SetCurrentDate 0x13)
        int64_t t = (clock_base + int64_t(now_ / 1000)) % 86400;
        r = {0x90, uint8_t(t / 3600), uint8_t(t / 60 % 60), uint8_t(t % 60)};
        break;
      }
      case 0x12: r = {0x92, uint8_t(clock_day), uint8_t(clock_month << 4 | clock_year >> 8), uint8_t(clock_year & 0xFF)}; break;
      case 0x11:
        if (q.size() == 4 && q[1] < 24 && q[2] < 60 && q[3] < 60) {
          clock_base = int64_t(q[1]) * 3600 + q[2] * 60 + q[3] - int64_t(now_ / 1000);
          r = {0x01, 0x11};
        } else r = {0x00, 0x11, 0x02};
        break;
      case 0x13:
        if (q.size() == 4 && q[1] >= 1 && q[1] <= 31 && (q[2] >> 4) >= 1 && (q[2] >> 4) <= 12) {
          clock_day = q[1]; clock_month = q[2] >> 4; clock_year = (q[2] & 0x0F) << 8 | q[3];
          r = {0x01, 0x13};
        } else r = {0x00, 0x13, 0x02};
        break;
      case 0x4B:
        if (q.size() == 4 && q[2] >= 1 && q[2] <= 13) {
          zone_running = q[2];
          zone_end_ms = now_ + q[3] * 60000;
          running_program = 0;
          after.clear();
          r = {0x01, 0x4B};
        } else {
          r = {0x00, 0x4B, 0x02};
        }
        break;
      case 0x40: zone_running = 0; after.clear(); r = {0x01, 0x40}; break;
      case 0x38: {   // run a program: its zones in order, with the run times in the object store (0x15)
        int pi = q.size() > 1 ? q[1] : 0;
        after.clear();
        for (int z = 0; z < 22 && pi < 4; z++)
          if (uint32_t s = obj[0x15].v[size_t(pi * 22 + z)]) after.push_back({pi + 1, z + 1, int(s)});
        next_step();
        r = {0x01, 0x38};
        break;
      }
      case 0x42: next_step(); r = {0x01, 0x42}; break;   // advance: the next zone of the program, or done
      case 0x0C: r = objects(q); break;
      default: r = {0x00, q[0], 0x01};
    }
    if (verbose) log("sim: " + hex(q) + " -> " + hex(r));
    return true;
  }

  // Object store, seeded with our ME3's real values (overnight1_sniff.log, 2026-11-24).
  struct Obj { std::vector<int> shape; std::vector<uint32_t> v; uint8_t size; };
  std::map<int, Obj> obj = [] {
    std::map<int, Obj> m;
    m[0x18] = {{4}, {100, 100, 100, 100}, 2};
    m[0x13] = {{4}, {0, 2, 0, 0}, 1};
    m[0x12] = {{4}, {2, 3, 3, 3}, 1};
    m[0x11] = {{4}, {0, 1, 0, 2}, 1};
    m[0x10] = {{4, 7}, {0,1,0,1,0,1,1, 1,1,1,1,1,1,1, 1,0,1,0,1,0,1, 1,1,1,1,1,1,1}, 1};
    std::vector<uint32_t> st(24, 1440);
    st[0] = 420;
    m[0x1D] = {{4, 1, 6}, st, 2};
    std::vector<uint32_t> rt(88, 0);
    rt[9] = 900; rt[10] = rt[11] = rt[12] = 600; rt[44 + 2] = 1200;
    m[0x15] = {{4, 22}, rt, 4};
    m[0x14] = {{}, {0}, 1};
    m[0x0D] = {{}, {0}, 1};
    return m;
  }();
  int object_writes = 0;

  // The module went away: the ME3 falls back to Manchester and needs a fresh handshake.
  void drop_session() { controller_uart = false; open_ = false; }

  uint64_t now_ms() override { return uint64_t(now_); }
  void sleep_ms(int ms) override { advance(ms); }
  uint32_t random32() override { return 0x0B4C6064u + uint32_t(handshakes); }
  void log(const std::string& line) override { if (verbose) printf("  [log] %s\n", line.c_str()); }

 private:
  // Object protocol (core/objects.hpp): reads 07 0B, writes 05 0B, generic over the store above.
  Bytes objects(const Bytes& q) {
    Bytes hdr{0x8C, 0x20, 0, 0, 0, 0x0C, 0, 0, 0, 0, 0, 0x08, 0x05, 0, 0, 0, 0, 0x05, 0, 0xFF, 0xFF};
    auto reply = [&](const Bytes& inner) {
      Bytes r = hdr;
      r.push_back(uint8_t(inner.size()));
      r.push_back(uint8_t(inner.size() >> 8));
      r.insert(r.end(), inner.begin(), inner.end());
      return r;
    };
    if (q.size() < 26) return {0x00, 0x0C, 0x01};
    size_t p = 23;
    uint8_t op = q[p], n = q[p + 2];
    p += 3;
    Bytes out{uint8_t(op == 0x07 ? 0x08 : 0x06), 0x0B};
    if (op == 0x07) out.push_back(n);
    Bytes verdicts;     // a write's per-item result, as our ME3 sends it on a refusal: status, id, 00
    bool refused = false;
    for (int i = 0; i < n; i++) {
      uint8_t id = q[p];
      int nd = q[p + 2];
      size_t spec = p;
      p += 3;
      std::vector<std::pair<int, int>> dims;
      for (int d = 0; d < nd; d++, p += 4) dims.push_back({q[p] | q[p + 1] << 8, q[p + 2] | q[p + 3] << 8});
      auto it = obj.find(id);
      if (it == obj.end()) return reply({0x00, 0x0B, 0x01});
      Obj& o = it->second;
      // flat indices of the requested block, row-major
      std::vector<size_t> idx{0};
      for (size_t d = 0; d < dims.size(); d++) {
        size_t stride = 1;
        for (size_t k = d + 1; k < o.shape.size(); k++) stride *= size_t(o.shape[k]);
        std::vector<size_t> nx;
        for (size_t base : idx)
          for (int x = dims[d].first; x <= dims[d].second; x++) nx.push_back(base + size_t(x) * stride);
        idx = nx;
      }
      if (op == 0x07) {
        out.insert(out.end(), q.begin() + long(spec), q.begin() + long(p));
        out.push_back(o.size);
        for (size_t k : idx)
          for (int b = 0; b < o.size; b++) out.push_back(uint8_t(o.v[k] >> (8 * b)));
      } else {
        uint8_t sz = q[p++];
        bool bad = false;
        for (size_t k : idx) {
          uint32_t val = 0;
          for (int b = 0; b < sz; b++) val |= uint32_t(q[p++]) << (8 * b);
          if (id == 0x12 && val < 2) { bad = true; continue; }   // a cycle of fewer than 2 days (seen 2026-12-20)
          o.v[k] = val;
        }
        if (id == 0x1D) start_writes++;   // program start times: one per program write
        verdicts.insert(verdicts.end(), {uint8_t(bad ? 1 : 0), id, 0x00});
        refused = refused || bad;
        if (id == 0x14) rain_delay = int(o.v[0]);
      }
    }
    if (op == 0x05 && refused) {
      out.push_back(0x01);
      out.push_back(n);
      out.insert(out.end(), verdicts.begin(), verdicts.end());
      return reply(out);
    }
    if (op == 0x05) { object_writes++; out.push_back(0x00); }
    return reply(out);
  }
  static uint32_t be(const Bytes& b, size_t i) {
    return uint32_t(b[i]) << 24 | uint32_t(b[i + 1]) << 16 | uint32_t(b[i + 2]) << 8 | b[i + 3];
  }
  void advance(int ms) {   // virtual time, plus a sliver of real time so the test thread gets a turn
    if (realtime) {
      // by the wall clock, not by summing sleeps: the app's demo is suspended while the phone is locked, and a
      // 1-minute run went on for minutes after the Lock Screen card said it was done
      std::this_thread::sleep_for(std::chrono::milliseconds(ms));
      int64_t w = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
      if (!wall0_) { wall0_ = w; base0_ = now_; }
      now_ = base0_ + (w - wall0_);
      return;
    }
    now_ += ms;
    std::this_thread::sleep_for(std::chrono::microseconds(int64_t(ms) * 20));
  }
  int64_t wall0_ = 0, base0_ = 0;
 public:
  // Tests run the clock ~50x fast; the sim server (tools/sim-fleet.sh) sets this so a 2-minute run takes 2 minutes.
  std::atomic<bool> realtime{false};
 private:
  void tick() {
    if (zone_running && now_ >= zone_end_ms) next_step();
  }
  void next_step() {
    if (after.empty()) { zone_running = 0; running_program = 0; return; }
    Step s = after.front();
    after.erase(after.begin());
    running_program = s.program;
    zone_running = s.zone;
    zone_end_ms = now_ + int64_t(s.secs) * 1000;
  }
  std::atomic<int64_t> now_{1000000};
  bool released_ = false;
  int64_t released_at_ = 0;
  std::mutex mu_;
  bool tx_uart_ = false, open_ = false;
  uint32_t b_ = 0x72D1501Au;
};

}  // namespace rb
