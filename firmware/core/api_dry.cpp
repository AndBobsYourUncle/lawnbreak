// Keep dry (docs/api.md, Keep dry): a party on the lawn needs the grass dry, which used to mean editing every
// program that might water it, overlaps included, and remembering to put them back. Instead the owner says when
// ("Party, Sat 4-11 PM"), how long before it must be dry (8 hours by default, for the grass to dry) and maybe some
// time after, and which zones (all, or the back lawn). The schedules are never touched: while an event's window is
// open, the module watches what's watering and, the moment a *scheduled* run reaches a protected zone, skips it
// (Advance: the program carries on with its other zones) or, if every zone it has left is protected, stops it.
// Manual runs (the app, the front panel) are deliberate and left alone.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <sstream>

#include "api.hpp"
#include "crypto.hpp"
#include "json.hpp"

namespace rb {

namespace {
Response error(int code, const std::string& msg) {
  return {code, "application/json", "{\"ok\":false,\"error\":" + json::str(msg) + "}"};
}
std::vector<int> parse_zone_list(const std::string& s) {
  std::vector<int> out;
  size_t a = 0;
  while (a < s.size()) {
    size_t b = s.find(',', a);
    int z = std::atoi(s.substr(a, b == std::string::npos ? b : b - a).c_str());
    if (z >= 1 && z <= kZoneSlots && std::find(out.begin(), out.end(), z) == out.end()) out.push_back(z);
    if (b == std::string::npos) break;
    a = b + 1;
  }
  std::sort(out.begin(), out.end());
  return out;
}
std::string zone_list(const std::vector<int>& zs) {
  std::string o;
  for (int z : zs) o += (o.empty() ? "" : ",") + std::to_string(z);
  return o;
}
}  // namespace

bool Api::DryEvent::covers(int zone) const { return zones.empty() || std::find(zones.begin(), zones.end(), zone) != zones.end(); }

// One event, with what it will skip (from the planned waterings: each zone's own minutes inside the window).
std::string Api::dry_json(const DryEvent& e, int64_t now) {
  std::ostringstream o;
  o << "{\"id\":" << json::str(e.id) << ",\"label\":" << json::str(e.label) << ",\"start\":" << e.start << ",\"end\":" << e.end
    << ",\"before_s\":" << e.before_s << ",\"after_s\":" << e.after_s << ",\"zones\":[" << zone_list(e.zones) << "]"
    << ",\"from\":" << e.from() << ",\"until\":" << e.until() << ",\"active\":" << (e.active(now) ? "true" : "false") << ",\"skips\":[";
  Status s = c_.status();
  bool first = true;
  for (const Planned& p : planned_runs(std::max(now, e.from()) - 6 * 3600, 15)) {
    if (p.start >= e.until()) break;
    if (p.end <= e.from() || p.program < 0 || p.program >= int(s.programs.size())) continue;
    // walk the program's zones in order, each for its (seasonally adjusted) time
    const Program* prog = nullptr;
    for (const Program& q : s.programs) if (q.index == p.program) prog = &q;
    if (!prog) continue;
    std::vector<int> hit;
    int64_t t = p.start;
    bool all = true;
    for (int z = 0; z < kZoneSlots; z++) {
      if (!prog->run_s[z]) continue;
      int64_t len = int64_t(prog->run_s[z]) * prog->seasonal_pct / 100;
      bool in = t < e.until() && t + len > e.from();
      if (in && e.covers(z + 1)) hit.push_back(z + 1);
      else all = false;
      t += len;
    }
    if (hit.empty()) continue;
    o << (first ? "" : ",") << "{\"start\":" << p.start << ",\"title\":" << json::str(p.title) << ",\"program\":\""
      << char('A' + p.program) << "\",\"zones\":[" << zone_list(hit) << "],\"whole\":" << (all ? "true" : "false") << "}";
    first = false;
  }
  o << "]}";
  return o.str();
}

std::string Api::dry_status(int64_t now) {
  std::lock_guard<std::mutex> g(mu_);
  for (const DryEvent& e : dry_)
    if (e.active(now))
      return "{\"id\":" + json::str(e.id) + ",\"label\":" + json::str(e.label) + ",\"until\":" + std::to_string(e.until()) +
             ",\"zones\":[" + zone_list(e.zones) + "]}";
  return "";
}

// GET /api/dry: the events (past ones a day after they end are forgotten). POST: a new one ({"label","start","end",
// "before_s","after_s","zones":"1,2"}); POST /api/dry/preview: what it would skip, without saving. DELETE /api/dry/ID.
Response Api::dry_route(const std::string& method, const std::vector<std::string>& p, const std::string& body) {
  int64_t now = clock_ ? clock_() : int64_t(time(nullptr));
  {
    std::lock_guard<std::mutex> g(mu_);
    dry_.erase(std::remove_if(dry_.begin(), dry_.end(), [&](const DryEvent& e) { return e.until() < now - 86400; }), dry_.end());
  }
  if (method == "GET" && p.size() == 2) {
    std::vector<DryEvent> all;
    {
      std::lock_guard<std::mutex> g(mu_);
      all = dry_;
    }
    std::string o = "{\"events\":[";
    for (size_t i = 0; i < all.size(); i++) o += (i ? "," : "") + dry_json(all[i], now);
    return {200, "application/json", o + "]}"};
  }
  if (method == "POST" && (p.size() == 2 || (p.size() == 3 && p[2] == "preview"))) {
    DryEvent e;
    long v = 0;
    json::get_string(body, "label", e.label);
    if (e.label.empty()) e.label = "Event";
    e.label = e.label.substr(0, 40);
    if (json::get_int(body, "start", v)) e.start = v;
    if (json::get_int(body, "end", v)) e.end = v;
    if (json::get_int(body, "before_s", v)) e.before_s = int(v);
    if (json::get_int(body, "after_s", v)) e.after_s = int(v);
    std::string zs;
    if (json::get_string(body, "zones", zs)) e.zones = parse_zone_list(zs);
    if (e.start <= 0 || e.end <= e.start) return error(400, "the event needs a start and an end after it");
    if (e.end - e.start > 7 * 86400) return error(400, "an event can be at most a week long");
    if (e.until() <= now) return error(400, "that's already over");
    if (e.before_s < 0 || e.before_s > 48 * 3600 || e.after_s < 0 || e.after_s > 48 * 3600)
      return error(400, "dry from at most 48 hours before, until at most 48 hours after");
    if (p.size() == 3) return {200, "application/json", dry_json(e, now)};
    e.id = to_hex(random_bytes(4));
    {
      std::lock_guard<std::mutex> g(mu_);
      if (dry_.size() >= 10) return error(409, "that's 10 events already; remove one first");
      dry_.push_back(e);
      std::sort(dry_.begin(), dry_.end(), [](const DryEvent& a, const DryEvent& b) { return a.start < b.start; });
    }
    save_state();
    c_.touch();   // streams show it
    return {200, "application/json", "{\"ok\":true,\"event\":" + dry_json(e, now) + "}"};
  }
  if (method == "DELETE" && p.size() == 3) {
    bool gone = false;
    {
      std::lock_guard<std::mutex> g(mu_);
      size_t n = dry_.size();
      dry_.erase(std::remove_if(dry_.begin(), dry_.end(), [&](const DryEvent& e) { return e.id == p[2]; }), dry_.end());
      gone = dry_.size() != n;
    }
    if (!gone) return error(404, "no such event");
    save_state();
    c_.touch();
    return {200, "application/json", "{\"ok\":true}"};
  }
  return error(405, "GET, POST (or POST /api/dry/preview), or DELETE /api/dry/ID");
}

// Every second: a scheduled run on a protected zone inside an open window gets skipped.
void Api::dry_tick() {
  int64_t now = clock_ ? clock_() : int64_t(time(nullptr));
  Status s = c_.status();
  if (!s.connected || s.queue.empty() || s.active.empty()) return;
  const QueueEntry& cur = s.queue.front();
  if (cur.program == 0) return;   // manual: someone meant it
  DryEvent hit;
  bool any = false;
  std::vector<DryEvent> open;
  {
    std::lock_guard<std::mutex> g(mu_);
    for (const DryEvent& e : dry_) if (e.active(now)) open.push_back(e);
    if (dry_acted_zone_ == cur.zone && now - dry_acted_ < 10) return;   // just did; the controller is catching up
  }
  for (const DryEvent& e : open) if (e.covers(cur.zone)) { hit = e; any = true; break; }
  if (!any) return;
  // Is anything left in this run that may water? The rest of the queue, and the rest of the program by its
  // run times (in case the controller lists only the zone in progress).
  bool rest_ok = false;
  auto protected_now = [&](int z) { for (const DryEvent& e : open) if (e.covers(z)) return true; return false; };
  for (size_t i = 1; i < s.queue.size(); i++) if (!protected_now(s.queue[i].zone)) rest_ok = true;
  for (const Program& prog : s.programs)
    if (prog.index == cur.program - 1)
      for (int z = cur.zone; z < kZoneSlots; z++) if (prog.run_s[z] && !protected_now(z + 1)) rest_ok = true;
  auto cmd = std::make_shared<Command>();
  cmd->type = rest_ok ? CmdType::Advance : CmdType::Stop;
  bool ok = c_.submit(cmd, 8000);
  if (!ok && rest_ok) {   // Advance refused: dry matters more than the other zones' watering, so stop the run
    cmd = std::make_shared<Command>();
    cmd->type = CmdType::Stop;
    ok = c_.submit(cmd, 8000);
    rest_ok = false;
  }
  std::string title;
  {
    std::lock_guard<std::mutex> g(mu_);
    int i = cur.program - 1;
    title = i >= 0 && i < 4 && !pnames_[i].empty() ? pnames_[i] : "Program " + std::string(1, char('A' + std::max(0, i)));
  }
  std::string what = zone_name(cur.zone) + " (" + title + ")";
  {
    std::lock_guard<std::mutex> g(mu_);
    dry_acted_ = now;
    dry_acted_zone_ = cur.zone;
    if (ok) {
      history_.push_back({now, cur.zone, 0, "skip", "dry", hit.label});
      if (history_.size() > 4000) history_.pop_front();
    }
  }
  if (ok && history_append_) history_append_(std::to_string(now) + "\t" + std::to_string(cur.zone) + "\t0\tskip\tdry\t" + hit.label + "\n");
  log("Keep dry", ok ? "Kept dry for " + hit.label + ": skipped " + what + (rest_ok ? "" : ", the rest of the run too")
                     : "Couldn't skip " + what + " for " + hit.label + ": " + cmd->error);
  if (ok) mqtt_event("skipped", "\"reason\":" + json::str("keep dry: " + hit.label) + ",\"zone\":" + std::to_string(cur.zone));
}

}  // namespace rb
