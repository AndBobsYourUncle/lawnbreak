#include "controller.hpp"

#include <chrono>
#include <cstdio>

namespace rb {

namespace {

uint32_t be32(const Bytes& b, size_t i) {
  return uint32_t(b[i]) << 24 | uint32_t(b[i + 1]) << 16 | uint32_t(b[i + 2]) << 8 | b[i + 3];
}

Bytes u32(uint8_t op, uint32_t v) {
  return Bytes{op, uint8_t(v >> 24), uint8_t(v >> 16), uint8_t(v >> 8), uint8_t(v)};
}

const Bytes* find_op(const std::vector<Bytes>& r, uint8_t op, size_t len) {
  for (const Bytes& p : r)
    if (!p.empty() && p[0] == op && (len == 0 || p.size() == len)) return &p;
  return nullptr;
}

std::vector<int> bitmask_zones(const Bytes& r, size_t from) {
  std::vector<int> z;
  for (size_t k = from; k < r.size(); k++)
    for (int j = 0; j < 8; j++)
      if (r[k] >> j & 1) z.push_back(int(8 * (k - from) + j + 1));
  return z;
}

// Polled in this order, one request every 100 ms, like the LNK2. Queue page 0 must come before
// page 1, or page 1 reads empty (found 2026-11-25).
const Bytes kPolls[] = {{0x3F, 0x00}, {0x3B, 0x00}, {0x3B, 0x01}, {0x48}, {0x36}, {0x3E}, {0x10}, {0x12}};

constexpr int kPollGapMs = 100;
constexpr int kReplyTimeoutMs = 300;
constexpr int kTimeoutsBeforeReconnect = 3;
constexpr int kFailsBeforeRest = 10;   // ~45 s of unanswered attempts...
constexpr int kRestMs = 60000;         // ...then a minute of silence, as if unplugged

}  // namespace

void Controller::set_state(const std::string& s, const std::string& err) {
  std::lock_guard<std::mutex> g(mu_);
  if (st_.state == s && st_.last_error == err) return;
  st_.state = s;
  st_.connected = s == "connected";
  if (!err.empty() || s == "connected") st_.last_error = err;
  changed();
  link_.log("state: " + s + (err.empty() ? "" : " (" + err + ")"));
}

void Controller::changed() {   // mu_ held
  st_.version++;
  st_.updated_ms = link_.now_ms();
  cv_.notify_all();
}

Status Controller::status() {
  std::lock_guard<std::mutex> g(mu_);
  return st_;
}

uint64_t Controller::wait_change(uint64_t seen, int timeout_ms) {
  std::unique_lock<std::mutex> lk(mu_);
  cv_.wait_for(lk, std::chrono::milliseconds(timeout_ms), [&] { return st_.version != seen || stop_; });
  return st_.version;
}

bool Controller::submit(std::shared_ptr<Command> cmd, int timeout_ms) {
  std::unique_lock<std::mutex> lk(mu_);
  if (!st_.connected) {
    cmd->error = "not connected to the controller";
    return false;
  }
  cmds_.push_back(cmd);
  bool fin = cv_.wait_for(lk, std::chrono::milliseconds(timeout_ms), [&] { return cmd->done || stop_; });
  if (!fin) cmd->error = "timed out waiting for the controller";
  return fin && cmd->ok;
}

void Controller::rest(int ms) {
  link_.release();
  set_state("resting", "no answer after " + std::to_string(fail_streak_) + " tries; line quiet for " +
                           std::to_string(ms / 1000) + " s, as if unplugged");
  link_.log("controller: no answer after " + std::to_string(fail_streak_) + " tries, resting the line");
  for (int waited = 0; waited < ms; waited += 100) {
    {
      std::lock_guard<std::mutex> g(mu_);
      if (stop_ || !jobs_.empty()) return;   // stopping, or someone wants to debug the line
    }
    link_.sleep_ms(100);
  }
}

void Controller::stop() {
  std::lock_guard<std::mutex> g(mu_);
  stop_ = true;
  cv_.notify_all();
}

bool Controller::request(const Bytes& req, Bytes& reply) {
  bool ok = false;
  if (!link_.uart_request(req, kReplyTimeoutMs, reply, ok) || !ok) {
    timeouts_++;
    return false;
  }
  if (reply.size() >= 2 && reply[0] == 0x00 && reply[1] == req[0]) {
    // NAK. Polls only get refused when the session has gone (the controller fell back to Manchester).
    timeouts_++;
    return true;
  }
  timeouts_ = 0;
  return true;
}

bool Controller::handshake() {
  set_state("handshake");
  link_.manchester_mode();
  link_.sleep_ms(500);   // a fresh module holds pin 4 low for a while before its first 06
  uint32_t a = link_.random32();
  const Bytes* p86 = nullptr;
  std::vector<Bytes> r;
  for (int i = 0; i < 3 && !p86; i++) {   // the LNK2 also needs two 06s: the first often goes unanswered
    r = link_.manchester_exchange({u32(0x06, a)}, 150);
    p86 = find_op(r, 0x86, 9);
    if (!p86) link_.sleep_ms(60);
  }
  if (!p86) {
    set_state("retrying", "no answer to the handshake (06)");
    return false;
  }
  uint32_t ta = be32(*p86, 1), b = be32(*p86, 5);
  if (ta != T(a)) {
    set_state("retrying", "the controller's T(A) didn't match");
    return false;
  }
  r = link_.manchester_exchange({u32(0x07, T(b))}, 150);
  if (!find_op(r, 0x87, 0)) {
    set_state("retrying", "the controller did not accept T(B)");
    return false;
  }
  link_.manchester_exchange({{0x04, 0x04}, {0x04, 0x04}}, 150);
  link_.manchester_exchange({{0x0D}}, 150);
  link_.manchester_exchange({{0x0E, 0x02}, {0x0E, 0x02}}, 150);
  link_.sleep_ms(50);
  link_.uart_mode();
  return true;
}

bool Controller::probe_uart() {
  link_.uart_mode();
  Bytes rep;
  bool ok = false;
  return link_.uart_request({0x02}, kReplyTimeoutMs, rep, ok) && ok && !rep.empty() && rep[0] == 0x82;
}

void Controller::read_identity() {
  for (const Bytes& q : {Bytes{0x02}, Bytes{0x0B}, Bytes{0x03, 0x00}}) {
    Bytes rep;
    if (request(q, rep)) apply(rep);
    link_.sleep_ms(kPollGapMs);
  }
}

void Controller::poll_next() {
  const Bytes& q = kPolls[poll_i_++ % (sizeof kPolls / sizeof kPolls[0])];
  Bytes rep;
  if (request(q, rep)) apply(rep);
}

void Controller::apply(const Bytes& r) {
  if (r.empty()) return;
  std::lock_guard<std::mutex> g(mu_);
  Status before = st_;
  char t[32];
  switch (r[0]) {
    case 0x82:
      if (r.size() >= 5) {
        st_.model = r[1] << 8 | r[2];
        snprintf(t, sizeof t, "%d.%d", r[3], r[4]);
        st_.protocol = t;
      }
      break;
    case 0x8B:
      if (r.size() >= 5) {
        snprintf(t, sizeof t, "%d.%d.%d", r[1], r[2], r[3] << 8 | r[4]);
        st_.firmware = t;
      }
      break;
    case 0x83:
      if (r.size() >= 3 && r[1] == 0) st_.zones = bitmask_zones(r, 2);
      break;
    case 0xBF:
      if (r.size() >= 3 && r[1] == 0) st_.active = bitmask_zones(r, 2);
      break;
    case 0xBB:
      if (r.size() >= 3 && r[1] == 0) st_.queue_status = r[2];
      if (r.size() >= 2 && r[1] == 1) {
        st_.queue.clear();
        for (size_t i = 2; i + 4 <= r.size(); i += 6) {
          if (r[i + 1] == 0) break;
          st_.queue.push_back({r[i], r[i + 1], r[i + 2] | r[i + 3] << 8});
        }
      }
      break;
    case 0xC8:
      if (r.size() >= 2) st_.dial_auto = r[1] != 0;
      break;
    case 0xB6:
      if (r.size() >= 3) st_.rain_delay_days = r[1] << 8 | r[2];
      break;
    case 0xBE:
      if (r.size() >= 2) st_.rain_sensor = r[1];
      break;
    case 0x90:
      if (r.size() >= 4) {
        snprintf(t, sizeof t, "%02d:%02d:%02d", r[1], r[2], r[3]);
        st_.time = t;
      }
      break;
    case 0x92:
      if (r.size() >= 4) {
        snprintf(t, sizeof t, "%04d-%02d-%02d", (r[2] & 0x0F) << 8 | r[3], r[2] >> 4, r[1]);
        st_.date = t;
      }
      break;
    default:
      return;
  }
  auto same = [](const Status& a, const Status& b) {
    if (a.queue.size() != b.queue.size()) return false;
    for (size_t i = 0; i < a.queue.size(); i++)
      if (a.queue[i].program != b.queue[i].program || a.queue[i].zone != b.queue[i].zone ||
          a.queue[i].remaining_s != b.queue[i].remaining_s)
        return false;
    return a.model == b.model && a.protocol == b.protocol && a.firmware == b.firmware && a.zones == b.zones &&
           a.active == b.active && a.queue_status == b.queue_status && a.dial_auto == b.dial_auto &&
           a.rain_delay_days == b.rain_delay_days && a.rain_sensor == b.rain_sensor && a.time == b.time &&
           a.date == b.date;
  };
  if (!same(before, st_)) changed();
}

namespace {
ObjItem item(uint8_t id, std::vector<std::pair<uint16_t, uint16_t>> dims, uint8_t size = 1,
             std::vector<uint32_t> values = {}) {
  ObjItem it;
  it.id = id;
  it.dims = std::move(dims);
  it.size = size;
  it.values = std::move(values);
  return it;
}
}  // namespace

// Reads every program the way the LNK2 does at start-up: 7 object reads, about 1 s in all.
bool Controller::read_programs() {
  std::vector<Program> progs(kPrograms);
  for (int p = 0; p < kPrograms; p++) progs[p].index = p;
  const uint16_t last = kPrograms - 1;
  std::vector<std::vector<ObjItem>> reads = {
      {item(0x18, {{0, last}}), item(0x13, {{0, last}})},
      {item(0x12, {{0, last}}), item(0x11, {{0, last}}), item(0x10, {{0, last}, {0, 6}})},
      {item(0x1D, {{0, last}, {0, 0}, {0, kStarts - 1}})},
  };
  for (uint16_t p = 0; p < kPrograms; p++) reads.push_back({item(0x15, {{p, p}, {0, kZoneSlots - 1}})});
  for (auto& rq : reads) {
    Bytes rep;
    std::vector<ObjItem> got;
    link_.sleep_ms(kPollGapMs);
    if (!request(object_read_request(rq), rep) || !parse_object_reply(rep, got)) {
      link_.log("programs: read failed (reply: " + hex(rep) + ")");
      return false;
    }
    for (const ObjItem& it : got) {
      size_t n = it.values.size();
      switch (it.id) {
        case 0x18: for (size_t i = 0; i < n && i < kPrograms; i++) progs[i].seasonal_pct = int(it.values[i]); break;
        case 0x13: for (size_t i = 0; i < n && i < kPrograms; i++) progs[i].mode = int(it.values[i]); break;
        case 0x12: for (size_t i = 0; i < n && i < kPrograms; i++) progs[i].cycle_days = int(it.values[i]); break;
        case 0x11: for (size_t i = 0; i < n && i < kPrograms; i++) progs[i].days_left = int(it.values[i]); break;
        case 0x10:
          for (size_t i = 0; i < n && i < kPrograms * 7; i++) progs[i / 7].days[i % 7] = it.values[i] != 0;
          break;
        case 0x1D:
          for (size_t i = 0; i < n && i < kPrograms * kStarts; i++) progs[i / kStarts].starts[i % kStarts] = int(it.values[i]);
          break;
        case 0x15: {
          int p = it.dims.empty() ? 0 : it.dims[0].first;
          if (p < kPrograms)
            for (size_t i = 0; i < n && i < kZoneSlots; i++) progs[p].run_s[i] = it.values[i];
          break;
        }
      }
    }
  }
  std::lock_guard<std::mutex> g(mu_);
  st_.programs = progs;
  st_.programs_read_ms = link_.now_ms();
  changed();
  return true;
}

// Writes one program in the three object writes the Rain Bird app uses (captured 2026-11-24), each
// acknowledged with 06 0B 00. The cycle/soak write the app adds is per zone, not per program: skipped.
bool Controller::write_program(const Program& pr, std::string& err) {
  const uint16_t p = uint16_t(pr.index);
  std::vector<uint32_t> days, starts, runs;
  for (bool d : pr.days) days.push_back(d ? 1 : 0);
  for (int s : pr.starts) starts.push_back(uint32_t(s));
  for (uint32_t r : pr.run_s) runs.push_back(r);
  std::vector<std::vector<ObjItem>> writes = {
      {item(0x18, {{p, p}}, 2, {uint32_t(pr.seasonal_pct)}), item(0x13, {{p, p}}, 1, {uint32_t(pr.mode)}),
       item(0x12, {{p, p}}, 1, {uint32_t(pr.cycle_days)}), item(0x11, {{p, p}}, 1, {uint32_t(pr.days_left)}),
       item(0x10, {{p, p}, {0, 6}}, 1, days)},
      {item(0x1D, {{p, p}, {0, 0}, {0, kStarts - 1}}, 2, starts)},
      {item(0x15, {{p, p}, {0, kZoneSlots - 1}}, 4, runs)},
  };
  for (auto& w : writes) {
    Bytes req = object_write_request(w), rep;
    link_.log("program write: " + hex(req));
    if (!request(req, rep)) { err = "no reply from the controller"; return false; }
    if (!object_write_ok(rep)) { err = "the controller refused the change (" + hex(rep) + ")"; return false; }
    link_.sleep_ms(kPollGapMs);
  }
  return true;
}

void Controller::execute(Command& c) {
  if (c.type == CmdType::SetClock) {
    int hh = c.a / 3600, mm = c.a / 60 % 60, ss = c.a % 60, y = c.b / 10000, mo = c.b / 100 % 100, d = c.b % 100;
    if (c.a < 0 || hh > 23 || mo < 1 || mo > 12 || d < 1 || d > 31 || y < 2000 || y > 4095) { c.error = "bad time"; return; }
    for (const Bytes& req : {Bytes{0x11, uint8_t(hh), uint8_t(mm), uint8_t(ss)},
                             Bytes{0x13, uint8_t(d), uint8_t(mo << 4 | y >> 8), uint8_t(y & 0xFF)}}) {
      link_.log("command: " + hex(req) + " (" + name(req) + ")");
      Bytes rep;
      if (!request(req, rep)) { c.error = "no reply from the controller"; return; }
      link_.log("  reply: " + hex(rep) + " (" + name(rep) + ")");
      if (!(rep.size() >= 2 && rep[0] == 0x01 && rep[1] == req[0])) {
        c.error = rep.size() >= 3 && rep[0] == 0x00 ? "the controller refused it (code " + std::to_string(rep[2]) + ")" : "unexpected reply " + hex(rep);
        return;
      }
      link_.sleep_ms(kPollGapMs);
    }
    for (const Bytes& q : {Bytes{0x10}, Bytes{0x12}}) {   // read back what it now says
      Bytes r;
      if (request(q, r)) apply(r);
      link_.sleep_ms(kPollGapMs);
    }
    c.ok = true;
    return;
  }
  if (c.type == CmdType::WriteProgram) {
    c.ok = write_program(c.prog, c.error);
    read_programs();   // read back what the controller actually stored
    return;
  }
  Bytes req;
  uint8_t want_ack = 0;
  {
    std::lock_guard<std::mutex> g(mu_);
    switch (c.type) {
      case CmdType::RunZone: {
        bool known = false;
        for (int z : st_.zones) known |= z == c.a;
        if (!known) { c.error = "no such zone"; return; }
        if (c.b < 1 || c.b > 199) { c.error = "minutes must be 1-199"; return; }
        req = {0x4B, 0x00, uint8_t(c.a), uint8_t(c.b)};
        want_ack = 0x4B;
        break;
      }
      case CmdType::Stop: req = {0x40}; want_ack = 0x40; break;
      case CmdType::RunProgram:
        if (c.a < 0 || c.a > 3) { c.error = "program must be A-D"; return; }
        req = {0x38, uint8_t(c.a)};
        want_ack = 0x38;
        break;
      case CmdType::Advance: req = {0x42, 0x00}; want_ack = 0x42; break;
      case CmdType::RainDelay:
        if (c.a < 0 || c.a > 14) { c.error = "days must be 0-14"; return; }
        req = object_request({0x05, 0x0B, 0x01, 0x14, 0x00, 0x00, 0x01, uint8_t(c.a)});
        break;
      case CmdType::WriteProgram:
      case CmdType::SetClock: return;   // handled above
    }
  }
  link_.log("command: " + hex(req) + " (" + name(req) + ")");
  Bytes rep;
  if (!request(req, rep)) {
    c.error = "no reply from the controller";
    return;
  }
  link_.log("  reply: " + hex(rep) + " (" + name(rep) + ")");
  if (want_ack) {
    c.ok = rep.size() >= 2 && rep[0] == 0x01 && rep[1] == want_ack;
  } else {   // object write: the reply ends with 06 0B 00
    size_t n = rep.size();
    c.ok = n >= 4 && rep[0] == 0x8C && rep[n - 3] == 0x06 && rep[n - 2] == 0x0B && rep[n - 1] == 0x00;
  }
  if (!c.ok) {
    c.error = rep.size() >= 3 && rep[0] == 0x00 ? "the controller refused it (code " + std::to_string(rep[2]) + ")"
                                                : "unexpected reply " + hex(rep);
    return;
  }
  // Refresh what the command changed straight away instead of waiting for the poll cycle.
  for (const Bytes& q : {Bytes{0x3F, 0x00}, Bytes{0x3B, 0x00}, Bytes{0x3B, 0x01}, Bytes{0x36}}) {
    link_.sleep_ms(kPollGapMs);
    Bytes r;
    if (request(q, r)) apply(r);
  }
}

void Controller::run() {
  bool connected = false;
  for (;;) {
    {
      std::lock_guard<std::mutex> g(mu_);
      if (stop_) break;
    }
    if (service_debug()) {   // debugging has the line; reconnect from scratch afterwards
      connected = false;
      continue;
    }
    if (!connected) {
      // A controller that still has a session open (e.g. after a quick restart of this program)
      // ignores Manchester, so try UART when the handshake gets no answer.
      bool hs = handshake();
      if (!hs && probe_uart()) hs = true;   // handshake() already recorded why it failed
      if (hs) {
        timeouts_ = 0;
        read_identity();
        if (timeouts_ == 0) {
          connected = true;
          fail_streak_ = 0;
          set_state("connected");
          read_programs();
          continue;
        }
        set_state("retrying", "handshake done, but no replies on the serial link");
      }
      // After a run of unanswered attempts, stop knocking and go quiet for a while: the
      // controller's accessory port once stayed deaf until it had been left alone (2026-11-25).
      if (++fail_streak_ % kFailsBeforeRest == 0) {
        // The first time, find out what we can about this controller before going quiet (docs/compatibility.md).
        if (!auto_probed_) {
          auto_probed_ = true;
          std::string err;
          run_debug({DebugOp::Probe, {}, 0}, err);
        }
        rest(kRestMs);
        continue;
      }
      for (int w = 0; w < 3000; w += 100) {   // between attempts; a debugging request cuts it short
        {
          std::lock_guard<std::mutex> g(mu_);
          if (stop_ || !jobs_.empty()) break;
        }
        link_.sleep_ms(100);
      }
      continue;
    }
    uint64_t t0 = link_.now_ms();
    uint64_t age;
    {
      std::lock_guard<std::mutex> g(mu_);
      age = t0 - st_.programs_read_ms;
    }
    // Front-panel edits are never pushed to the module, so re-read the programs every minute
    // (7 requests, about 1 s, against ~600 status polls a minute).
    if (refresh_.exchange(false) || (age > 60 * 1000 && t0 - last_prog_try_ > 30 * 1000)) {
      last_prog_try_ = t0;
      read_programs();
    }
    std::shared_ptr<Command> c;
    {
      std::lock_guard<std::mutex> g(mu_);
      if (!cmds_.empty()) { c = cmds_.front(); cmds_.pop_front(); }
    }
    if (c) {
      execute(*c);
      std::lock_guard<std::mutex> g(mu_);
      c->done = true;
      cv_.notify_all();
    } else {
      poll_next();
    }
    if (timeouts_ >= kTimeoutsBeforeReconnect) {
      connected = false;
      set_state("retrying", "the controller stopped answering");
      continue;
    }
    uint64_t el = link_.now_ms() - t0;
    if (el < kPollGapMs) link_.sleep_ms(int(kPollGapMs - el));
  }
  // fail anything still queued
  std::lock_guard<std::mutex> g(mu_);
  for (auto& c : cmds_) { c->done = true; c->error = "stopping"; }
  cmds_.clear();
  cv_.notify_all();
}

}  // namespace rb
