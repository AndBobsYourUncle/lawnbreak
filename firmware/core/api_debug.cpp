// Debugging the link (docs/onboarding-a-controller.md): the probe report, and raw steps for a person or their agent
// working out a controller we don't support yet.
//   GET  /api/debug              {"paused_s","probe","backup","log"}: the state of debugging
//   GET  /api/debug/probe        the newest probe report (one runs by itself if the controller never answers)
//   GET  /api/debug/backup       what was read from the controller before the first write
//   POST /api/debug/probe        run the read-only probe (about 6 s)
//   POST /api/debug/listen       {"ms"}: record the receive line (up to 5000 ms)
//   POST /api/debug/handshake    the module's own handshake (ends on the fast link if it works)
//   POST /api/debug/manchester   {"frames":"06 12345678, 02","listen_ms"}: one burst on the slow link, then listen
//   POST /api/debug/uart         {"frame":"02","timeout_ms"}: one request on the fast link
//   POST /api/debug/end          end the pause now; the module reconnects as usual
// Each step pauses the module's normal work for two minutes. Two guards hold whoever is asking:
//   - firmware-update messages (object manager 0D) are refused: a half-finished update can't be undone from the panel;
//   - before the first message that isn't a known read, the module reads and keeps what it can (GET /api/debug/backup).
#include <algorithm>
#include <ctime>

#include "api.hpp"
#include "json.hpp"

namespace rb {

namespace {
Response error(int code, const std::string& msg) {
  return {code, "application/json", "{\"ok\":false,\"error\":" + json::str(msg) + "}"};
}

Response ok_json(const std::string& body) { return {200, "application/json", body}; }

// "06 12345678, 02" -> {{06 12 34 56 78}, {02}}
bool parse_frames(const std::string& s, std::vector<Bytes>& out, std::string& err) {
  Bytes cur;
  int nib = -1;
  auto flush = [&]() {
    if (nib >= 0) { err = "odd number of hex digits"; return false; }
    if (!cur.empty()) out.push_back(cur);
    cur.clear();
    return true;
  };
  for (char c : s) {
    int v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
    if (v >= 0) {
      if (nib < 0) nib = v;
      else { cur.push_back(uint8_t(nib << 4 | v)); nib = -1; }
    } else if (c == ',' || c == ';' || c == '|') {
      if (!flush()) return false;
    } else if (c != ' ' && c != ':' && c != '-') {
      err = std::string("not hex: '") + c + "'";
      return false;
    }
  }
  if (!flush()) return false;
  if (out.empty()) err = "no frames";
  return !out.empty();
}

// Firmware updates live behind object manager 0D (research/02-protocol.md §6): refused, whoever asks.
bool blocked(const Bytes& q) {
  return !q.empty() && q[0] == 0x0C && ((q.size() > 5 && q[5] == 0x0D) || (q.size() > 11 && q[11] == 0x0D));
}

// Questions and session steps: safe to send without a backup first.
bool read_only(const Bytes& q) {
  if (q.empty()) return true;
  switch (q[0]) {
    case 0x02: case 0x03: case 0x04: case 0x05: case 0x06: case 0x07: case 0x0B: case 0x0D: case 0x0E:
    case 0x10: case 0x12: case 0x20: case 0x30: case 0x32: case 0x36: case 0x3B: case 0x3D: case 0x3E:
    case 0x3F: case 0x48: case 0x4A: case 0x4C: case 0x62: case 0x63:
      return true;
  }
  return false;
}
}  // namespace

std::string Api::debug_backup(bool uart) {
  std::vector<Bytes> asks = {{0x02}, {0x0B}, {0x03, 0x00}, {0x36}, {0x20, 0x00, 0x00}};
  for (int pg : {0x10, 0x11, 0x12, 0x13, 0x60, 0x61, 0x62, 0x63}) asks.push_back({0x20, 0x00, uint8_t(pg)});
  for (int pg = 0x80; pg <= 0x8A; pg++) asks.push_back({0x20, 0x00, uint8_t(pg)});
  for (int prog = 0; prog < 4; prog++) asks.push_back({0x30, uint8_t(prog)});
  std::string reads = "[";
  for (size_t i = 0; i < asks.size(); i++) {
    DebugOp op;
    op.kind = uart ? DebugOp::Uart : DebugOp::Manchester;
    op.frames = {asks[i]};
    std::string err, r = c_.debug(op, 5000, err);
    reads += (i ? "," : "") + std::string("{\"ask\":") + json::str(hex(asks[i])) + ",\"result\":" + (r.empty() ? "null" : r) + "}";
  }
  reads += "]";
  Status s = c_.status();
  std::string programs = s.programs.empty() ? "null" : serve("GET", "/api/programs", "").body;
  int64_t now = clock_ ? clock_() : int64_t(time(nullptr));
  return "{\"taken_at\":" + std::to_string(now) + ",\"link\":" + json::str(uart ? "uart" : "manchester") +
         ",\"programs\":" + programs + ",\"reads\":" + reads + "}";
}

Response Api::debug_route(const std::string& m, const std::vector<std::string>& p, const std::string& body, const std::string& who) {
  std::string what = p.size() >= 3 ? p[2] : "";
  if (m == "GET") {
    if (what.empty()) {
      std::string probe = c_.last_probe(), log = "[";
      std::vector<std::string> lines = c_.debug_log();
      for (size_t i = 0; i < lines.size(); i++) log += (i ? "," : "") + json::str(lines[i]);
      std::lock_guard<std::mutex> g(debug_mu_);
      return ok_json("{\"paused_s\":" + std::to_string(c_.debug_hold_s()) + ",\"probe\":" + (probe.empty() ? "null" : probe) +
                     ",\"backup\":" + (debug_backup_.empty() ? "false" : "true") + ",\"log\":" + log + "]}");
    }
    if (what == "probe") {
      std::string probe = c_.last_probe();
      return probe.empty() ? error(404, "no probe yet: POST /api/debug/probe runs one") : ok_json(probe);
    }
    if (what == "backup") {
      std::lock_guard<std::mutex> g(debug_mu_);
      return debug_backup_.empty() ? error(404, "nothing written yet, so no backup") : ok_json(debug_backup_);
    }
    return error(404, "not found");
  }
  if (m != "POST") return error(405, "use GET or POST");
  if (what == "end") {
    c_.debug_end();
    return ok_json("{\"ok\":true}");
  }
  DebugOp op;
  long v = 0;
  int timeout = 15000;
  if (what == "probe") {
    op.kind = DebugOp::Probe;
    timeout = 30000;
  } else if (what == "listen") {
    op.kind = DebugOp::Listen;
    op.ms = json::get_int(body, "ms", v) ? int(std::max(50L, std::min(v, 5000L))) : 2000;
  } else if (what == "handshake") {
    op.kind = DebugOp::Handshake;
  } else if (what == "manchester" || what == "uart") {
    bool uart = what == "uart";
    op.kind = uart ? DebugOp::Uart : DebugOp::Manchester;
    std::string src, err;
    if (!json::get_string(body, uart ? "frame" : "frames", src)) return error(400, uart ? "body needs {\"frame\": \"02\"}" : "body needs {\"frames\": \"06 12345678, 02\"}");
    if (!parse_frames(src, op.frames, err)) return error(400, err);
    if (uart && op.frames.size() != 1) return error(400, "one frame at a time on the fast link");
    if (json::get_int(body, uart ? "timeout_ms" : "listen_ms", v)) op.ms = int(std::max(20L, std::min(v, 3000L)));
    bool writes = false;
    for (const Bytes& f : op.frames) {
      if (blocked(f)) return error(403, "refused: that's a firmware-update message (object manager 0D). A half-finished "
                                        "update can't be undone from the controller's panel, so the module never sends one.");
      if (!read_only(f)) writes = true;
    }
    if (writes) {
      bool need;
      {
        std::lock_guard<std::mutex> g(debug_mu_);
        need = debug_backup_.empty();
      }
      if (need) {
        std::string b = debug_backup(uart);
        std::lock_guard<std::mutex> g(debug_mu_);
        debug_backup_ = b;
      }
      std::string list;
      for (const Bytes& f : op.frames) list += (list.empty() ? "" : ", ") + hex(f);
      log(who, "Sent " + list + " to the controller while debugging");
    }
  } else {
    return error(404, "not found");
  }
  std::string err, out = c_.debug(op, timeout, err);
  if (!err.empty()) return error(500, err);
  return ok_json(out);
}

}  // namespace rb
