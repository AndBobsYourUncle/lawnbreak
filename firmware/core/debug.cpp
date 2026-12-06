// Debugging and probing: the controller thread lends the line to a person (or their agent) working out a
// controller we don't support yet. See docs/compatibility.md and docs/onboarding-a-controller.md.
//
// Everything here runs on the controller thread. While debugging, the module's normal session is paused and the
// line is left alone between steps; two minutes after the last step it reconnects as usual.
#include <chrono>
#include <sstream>

#include "controller.hpp"
#include "json.hpp"

namespace rb {

namespace {

constexpr int kHoldMs = 120 * 1000;
constexpr size_t kMaxEdges = 1500;   // per report: a handshake burst and its reply are a few hundred
constexpr size_t kLogLines = 300;

Bytes u32be(uint8_t op, uint32_t v) {
  return Bytes{op, uint8_t(v >> 24), uint8_t(v >> 16), uint8_t(v >> 8), uint8_t(v)};
}

uint32_t be32at(const Bytes& b, size_t i) {
  return uint32_t(b[i]) << 24 | uint32_t(b[i + 1]) << 16 | uint32_t(b[i + 2]) << 8 | b[i + 3];
}

const Bytes* find(const std::vector<Bytes>& r, uint8_t op) {
  for (const Bytes& p : r)
    if (!p.empty() && p[0] == op) return &p;
  return nullptr;
}

std::string hex_list(const std::vector<Bytes>& r) {
  std::string s = "[";
  for (size_t i = 0; i < r.size(); i++) s += (i ? "," : "") + json::str(hex(r[i]));
  return s + "]";
}

// The receive line as its starting level and the microseconds between changes: small, and all a person needs to
// redraw the waveform.
std::string edges_json(const std::vector<Edge>& e) {
  if (e.empty()) return "null";
  std::ostringstream o;
  o << "{\"start_level\":" << e[0].level << ",\"changes\":" << e.size() - 1 << ",\"us\":[";
  for (size_t i = 1; i < e.size() && i <= kMaxEdges; i++) o << (i > 1 ? "," : "") << long(e[i].t_us - e[i - 1].t_us);
  o << "]" << (e.size() - 1 > kMaxEdges ? ",\"truncated\":true" : "") << "}";
  return o.str();
}

std::string model_of(const Bytes* r) {
  if (!r || r->size() < 3) return "";
  return std::to_string(int((*r)[1]) << 8 | (*r)[2]);
}

}  // namespace

void Controller::dlog(const std::string& line) {
  link_.log("debug: " + line);
  std::lock_guard<std::mutex> g(mu_);
  dlog_.push_back(line);
  while (dlog_.size() > kLogLines) dlog_.pop_front();
}

std::vector<std::string> Controller::debug_log() {
  std::lock_guard<std::mutex> g(mu_);
  return {dlog_.begin(), dlog_.end()};
}

std::string Controller::last_probe() {
  std::lock_guard<std::mutex> g(mu_);
  return probe_report_;
}

int Controller::debug_hold_s() {
  std::lock_guard<std::mutex> g(mu_);
  uint64_t now = link_.now_ms();
  return hold_until_ > now ? int((hold_until_ - now + 999) / 1000) : 0;
}

void Controller::debug_end() {
  std::lock_guard<std::mutex> g(mu_);
  hold_until_ = 0;
  cv_.notify_all();
}

std::string Controller::debug(const DebugOp& op, int timeout_ms, std::string& err) {
  auto j = std::make_shared<DebugJob>();
  j->op = op;
  std::unique_lock<std::mutex> lk(mu_);
  if (stop_) { err = "the module is stopping"; return ""; }
  jobs_.push_back(j);
  cv_.notify_all();
  if (!cv_.wait_for(lk, std::chrono::milliseconds(timeout_ms), [&] { return j->done || stop_; })) {
    err = "timed out waiting for the controller thread";
    return "";
  }
  err = j->err;
  return j->out;
}

int Controller::service_debug() {
  std::shared_ptr<DebugJob> j;
  bool held = false, ended = false;
  {
    std::lock_guard<std::mutex> g(mu_);
    if (!jobs_.empty()) { j = jobs_.front(); jobs_.pop_front(); }
    uint64_t now = link_.now_ms();
    if (hold_until_ > now) held = true;
    else if (hold_until_) { hold_until_ = 0; ended = true; }
  }
  if (j) {
    std::string err;
    std::string out = run_debug(j->op, err);
    if (status().state != "debug") set_state("debug", "paused while someone debugs the link");
    std::lock_guard<std::mutex> g(mu_);
    j->out = out;
    j->err = err;
    j->done = true;
    hold_until_ = link_.now_ms() + kHoldMs;
    cv_.notify_all();
    return 1;
  }
  if (held) {
    link_.sleep_ms(20);
    return 1;
  }
  if (ended) {
    dlog("pause over: reconnecting");
    link_.release();
    set_state("starting");
    return 1;
  }
  return 0;
}

std::string Controller::run_debug(const DebugOp& op, std::string& err) {
  std::ostringstream o;
  switch (op.kind) {
    case DebugOp::Listen: {
      int ms = op.ms > 0 ? op.ms : 2000;
      std::vector<Edge> e = link_.listen(ms);
      dlog("listened " + std::to_string(ms) + " ms: " + std::to_string(e.empty() ? 0 : e.size() - 1) + " changes");
      o << "{\"ms\":" << ms << ",\"edges\":" << edges_json(e) << "}";
      return o.str();
    }
    case DebugOp::Handshake: {
      bool ok = handshake();   // ends in UART mode when it works, as the ME3 needs
      Status s = status();
      dlog(std::string("handshake: ") + (ok ? "ok" : s.last_error));
      o << "{\"ok\":" << (ok ? "true" : "false") << ",\"error\":" << json::str(ok ? "" : s.last_error)
        << ",\"edges\":" << edges_json(link_.last_edges) << "}";
      return o.str();
    }
    case DebugOp::Manchester: {
      if (op.frames.empty()) { err = "no frames to send"; return ""; }
      link_.manchester_mode();
      std::vector<Bytes> r = link_.manchester_exchange(op.frames, op.ms > 0 ? op.ms : 150);
      dlog("manchester: sent " + hex_list(op.frames) + ", got " + hex_list(r));
      o << "{\"sent\":" << hex_list(op.frames) << ",\"replies\":" << hex_list(r)
        << ",\"edges\":" << edges_json(link_.last_edges) << "}";
      return o.str();
    }
    case DebugOp::Uart: {
      if (op.frames.empty() || op.frames[0].empty()) { err = "no frame to send"; return ""; }
      link_.uart_mode();
      Bytes rep;
      bool ok = false;
      bool got = link_.uart_request(op.frames[0], op.ms > 0 ? op.ms : 300, rep, ok);
      dlog("uart: sent " + hex(op.frames[0]) + ", " + (got ? "got " + hex(rep) + (ok ? "" : " (bad CRC)") : "no reply"));
      o << "{\"sent\":" << json::str(hex(op.frames[0])) << ",\"reply\":" << (got ? json::str(hex(rep)) : "null")
        << ",\"crc_ok\":" << (got && ok ? "true" : "false") << "}";
      return o.str();
    }
    case DebugOp::Probe: {
      std::string r = probe();
      std::lock_guard<std::mutex> g(mu_);
      probe_report_ = r;
      return r;
    }
  }
  err = "unknown debug step";
  return "";
}

// The read-only probe: listen, try the handshake step by step, then ask who it is on both link layers. It sends only
// what an LNK2 sends when it starts, plus questions (02 model, 0B firmware, 03 zones). Its verdict sorts a controller
// into "like the ESP-Me3", "like the ESP-TM2" or "something new", and the raw timings keep the rest for a person.
std::string Controller::probe() {
  dlog("probe: starting");
  std::ostringstream o;
  // 1. Listen with the line idle, as an LNK2 leaves it before its first handshake.
  link_.manchester_mode();
  std::vector<Edge> quiet = link_.listen(3000);
  int idle = quiet.empty() ? -1 : quiet[0].level;
  size_t idle_changes = quiet.empty() ? 0 : quiet.size() - 1;
  // 2. The handshake, step by step.
  link_.sleep_ms(500);
  uint32_t a = link_.random32();
  std::vector<Bytes> r06;
  std::vector<Edge> e06;
  int tries = 0;
  const Bytes* p86 = nullptr;
  for (; tries < 3 && !p86; tries++) {
    r06 = link_.manchester_exchange({u32be(0x06, a)}, 150);
    if (tries == 0 || find(r06, 0x86)) e06 = link_.last_edges;
    p86 = find(r06, 0x86);
    if (!p86) link_.sleep_ms(60);
  }
  size_t heard = e06.empty() ? 0 : e06.size() - 1;
  bool t_ok = false, accepted = false;
  std::vector<Bytes> r07;
  if (p86 && p86->size() >= 9) {
    uint32_t b = be32at(*p86, 5);
    t_ok = be32at(*p86, 1) == T(a);
    if (t_ok) {
      r07 = link_.manchester_exchange({u32be(0x07, T(b))}, 150);
      accepted = find(r07, 0x87) != nullptr;
    }
  }
  // 3. Questions on the slow (Manchester) link: the TM2 stays on it.
  const std::vector<Bytes> asks = {{0x02}, {0x0B}, {0x03, 0x00}};
  std::vector<std::pair<Bytes, std::vector<Bytes>>> slow;
  const Bytes* slow_model = nullptr;
  if (accepted)
    for (const Bytes& q : asks) {
      slow.push_back({q, link_.manchester_exchange({q}, 150)});
      if (q[0] == 0x02) slow_model = find(slow.back().second, 0x82);
    }
  // 4. Switch to the fast (UART) link as the ME3 does, and ask again. Without a handshake, try it anyway: a
  // controller that still has a session open answers there.
  std::vector<Bytes> switch_r;
  if (accepted) {
    switch_r = link_.manchester_exchange({{0x04, 0x04}, {0x04, 0x04}}, 150);
    for (const Bytes& p : link_.manchester_exchange({{0x0D}}, 150)) switch_r.push_back(p);
    for (const Bytes& p : link_.manchester_exchange({{0x0E, 0x02}, {0x0E, 0x02}}, 150)) switch_r.push_back(p);
    link_.sleep_ms(50);
  }
  link_.uart_mode();
  std::vector<std::pair<Bytes, std::string>> fast;
  std::string fast_model;
  for (const Bytes& q : asks) {
    Bytes rep;
    bool ok = false;
    bool got = link_.uart_request(q, 300, rep, ok);
    fast.push_back({q, got ? hex(rep) + (ok ? "" : " (bad CRC)") : ""});
    if (got && ok && q[0] == 0x02 && rep.size() >= 3 && rep[0] == 0x82) fast_model = model_of(&rep);
    link_.sleep_ms(100);
  }
  link_.release();
  // 5. The verdict.
  std::string verdict, model = !fast_model.empty() ? fast_model : model_of(slow_model);
  if (!fast_model.empty() && accepted) verdict = "Talks like the ESP-Me3: handshake, then the fast serial link. Model " + fast_model + ".";
  else if (!fast_model.empty())
    verdict = "Talks like the ESP-Me3: it answered on the fast serial link with a session still open, so it skipped the handshake. Model " + fast_model + ".";
  else if (slow_model) verdict = "Talks like the ESP-TM2: handshake, then stays on the slow link. Model " + model + ".";
  else if (accepted) verdict = "The handshake works, but it didn't answer questions on either link afterwards.";
  else if (p86 && !t_ok) verdict = "It answered the handshake, but with a different calculation from the Me3 and TM2.";
  else if (p86) verdict = "It answered the handshake but rejected our reply (07).";
  else if (heard > 2) verdict = "Something came back, but not in a form we decode yet. The raw timings below are what we need.";
  else if (idle_changes > 2) verdict = "The line was busy before we said anything: an unfamiliar link. The raw timings below are what we need.";
  else verdict = "Nothing heard. Check the wiring (slots 2, 3 and 4) and that the controller is on.";
  dlog("probe: " + verdict);

  o << "{\"verdict\":" << json::str(verdict) << ",\"model\":" << (model.empty() ? "null" : model)
    << ",\"idle\":{\"rx_level\":" << idle << ",\"changes\":" << idle_changes << ",\"edges\":" << edges_json(quiet) << "}"
    << ",\"handshake\":{\"tries\":" << tries << ",\"replies\":" << hex_list(r06) << ",\"answered\":"
    << (p86 ? "true" : "false") << ",\"t_matches\":" << (t_ok ? "true" : "false") << ",\"accepted\":"
    << (accepted ? "true" : "false") << ",\"reply_07\":" << hex_list(r07) << ",\"edges\":" << edges_json(e06) << "}"
    << ",\"slow\":[";
  for (size_t i = 0; i < slow.size(); i++)
    o << (i ? "," : "") << "{\"ask\":" << json::str(hex(slow[i].first)) << ",\"replies\":" << hex_list(slow[i].second) << "}";
  o << "],\"switch\":" << hex_list(switch_r) << ",\"fast\":[";
  for (size_t i = 0; i < fast.size(); i++)
    o << (i ? "," : "") << "{\"ask\":" << json::str(hex(fast[i].first)) << ",\"reply\":"
      << (fast[i].second.empty() ? "null" : json::str(fast[i].second)) << "}";
  o << "]}";
  return o.str();
}

}  // namespace rb
