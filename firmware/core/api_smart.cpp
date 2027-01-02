// Smart watering on the module (docs/smart-watering.md, logic in core/smart.cpp). It's a setting on a program: a smart
// program waters some lawns (groups, a zone setting) within its start window. Each night at 20:00 it updates every
// watered zone's balance (the last day's ET0 and rain from the forecast, minus what actually ran, less what wind and
// evaporation took), plans the days ahead for each smart program, and writes each plan into its program: the start
// time with the least loss (wind, evaporation) and the shortest wet spell before sunrise in that program's window,
// and each zone's minutes. The controller then runs it by itself; if the module goes away, the controller keeps
// the last programs it was given.
//
//   GET  /api/smart            shared settings, each zone's balance, each smart program's last plan
//   PUT  /api/smart            {"check_ins", "cool", "zones": [{"zone", "rate_in_hr", "heads", "plant", "soil", "sun",
//                               "adjust", "deficit_in", "group", "new_days", ...}]}  (any subset)
//   POST /api/smart/preview    each smart program's plan from now, changing nothing
//   POST /api/smart/run        the nightly run, now
//   POST /api/smart/report     {"zone": 3, "looks": "dry" | "fine" | "soggy"}: the owner looked; the zone learns
//   PUT  /api/programs/D/meta  {"smart": {"on", "win_from", "win_to", "groups": ["Back lawn"]}}: a program's own (api.cpp)
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <sstream>

#include "api.hpp"
#include "limits.hpp"
#include "json.hpp"
#include "jsonv.hpp"

namespace rb {

namespace {
Response error(int code, const std::string& msg) {
  return {code, "application/json", "{\"ok\":false,\"error\":" + json::str(msg) + "}"};
}
std::string letter(int index) { return std::string(1, char('A' + index)); }   // program 0 = A
constexpr int kPlanAt = 20 * 60;   // the nightly run, local time

int yyyymmdd(const struct tm& t) { return (t.tm_year + 1900) * 10000 + (t.tm_mon + 1) * 100 + t.tm_mday; }

// Local midnight `days` after the day containing `now`.
int64_t local_midnight(int64_t now, int days, struct tm* out) {
  time_t tt = time_t(now);
  struct tm t;
  localtime_r(&tt, &t);
  t.tm_mday += days;
  t.tm_hour = t.tm_min = t.tm_sec = 0;
  t.tm_isdst = -1;
  int64_t m = int64_t(mktime(&t));
  if (out) *out = t;
  return m;
}

std::string num(double v, const char* fmt = "%.2f") {
  char b[32];
  snprintf(b, sizeof b, fmt, v);
  return b;
}

bool sane_name(const std::string& v, std::initializer_list<const char*> ok) {
  for (const char* o : ok) if (v == o) return true;
  return false;
}

bool has(const std::vector<std::string>& v, const std::string& x) { return std::find(v.begin(), v.end(), x) != v.end(); }

bool group_name_ok(const std::string& a) {
  bool ok = a.size() <= 40;
  for (unsigned char ch : a) ok &= ch >= 0x20 && ch != 0x7f;
  return ok;
}
}  // namespace

SmartConfig Api::smart_view(int prog) const {
  SmartConfig c = smart_;
  c.enabled = false;
  for (int i = 0; i < 4; i++) c.enabled |= (prog < 0 || prog == i) && sprogs_[i].on;
  if (prog >= 0 && prog < 4) c.program = prog, c.win_from = sprogs_[prog].win_from, c.win_to = sprogs_[prog].win_to;
  for (const DryEvent& e : dry_) {   // Keep dry: water around it
    DryWindow d;
    d.from = e.from(), d.to = e.until(), d.zones = e.zones, d.label = e.label;
    c.dry.push_back(d);
  }
  for (SmartZone& z : c.zones) {
    auto a = groups_.find(z.zone);
    z.group = a != groups_.end() ? a->second : "";
    z.on = false;
    if (!z.group.empty())
      for (int i = 0; i < 4; i++) z.on |= (prog < 0 || prog == i) && sprogs_[i].on && has(sprogs_[i].groups, z.group);
  }
  return c;
}

bool Api::smart_on() const {
  for (const SmartProg& p : sprogs_) if (p.on) return true;
  return false;
}

void Api::group_kinds() {
  for (auto& [zone, group] : groups_) {
    if (kinds_.count(zone)) continue;
    for (auto& [o, og] : groups_)
      if (o != zone && og == group && kinds_.count(o)) { kinds_[zone] = kinds_[o]; break; }
  }
}

void Api::set_group(int zone, const std::string& group) {
  if (group.empty()) { groups_.erase(zone); return; }
  auto was = groups_.find(zone);
  if (was != groups_.end() && was->second == group) return;
  groups_[zone] = group;
  group_kinds();
  // joining a lawn: it takes the lawn's ground and what's been learned (not its sprinklers or sun)
  const SmartZone* src = nullptr;
  for (const SmartZone& o : smart_.zones) {
    auto a = groups_.find(o.zone);
    if (o.zone != zone && a != groups_.end() && a->second == group) { src = &o; break; }
  }
  if (!src) return;
  SmartZone s = *src;
  for (SmartZone& z : smart_.zones)
    if (z.zone == zone)
      z.plant = s.plant, z.soil = s.soil, z.adjust = s.adjust, z.use_k = s.use_k, z.hold_k = s.hold_k, z.looks = s.looks,
      z.new_until = s.new_until;
}

std::string Api::sprog_json(int i) const {
  const SmartProg& p = sprogs_[i];
  std::string o = "{\"on\":" + std::string(p.on ? "true" : "false") + ",\"win_from\":" + std::to_string(p.win_from) +
                  ",\"win_to\":" + std::to_string(p.win_to) + ",\"groups\":[";
  for (size_t k = 0; k < p.groups.size(); k++) o += (k ? "," : "") + json::str(p.groups[k]);
  return o + "]}";
}

// PUT /api/programs/{A-D}/meta {"smart": {"on": true, "win_from": 180, "win_to": 540, "groups": ["Back lawn"]}}, any subset.
// A lawn is in one smart program at most: adding it here takes it out of another (which turns off if none are left).
Response Api::put_program_smart(int index, const std::string& body) {
  json::Value v;
  if (!json::parse(body, v) || v.type != json::Value::Object) return error(400, "body must be a JSON object");
  const json::Value* sv = v.get("smart");
  if (!sv || sv->type != json::Value::Object) return error(400, "smart is an object: {\"on\", \"win_from\", \"win_to\", \"groups\"}");
  Status st = c_.status();
  std::lock_guard<std::mutex> g(mu_);
  SmartProg p = sprogs_[index];
  bool was_on = p.on;
  if (const json::Value* x = sv->get("on")) {
    if (x->type != json::Value::Bool) return error(400, "on is true or false");
    p.on = x->b;
  }
  for (auto [k, out] : {std::pair<const char*, int*>{"win_from", &p.win_from}, {"win_to", &p.win_to}})
    if (const json::Value* x = sv->get(k)) {
      if (!x->is_int() || x->num < 0 || x->num > 1439) return error(400, "win_from / win_to: minutes after midnight");
      *out = int(x->num);
    }
  if (p.win_from > p.win_to) return error(400, "the window starts before it ends (it can't cross midnight)");
  if (const json::Value* x = sv->get("groups")) {
    if (x->type != json::Value::Array) return error(400, "groups is a list of lawn names");
    p.groups.clear();
    for (const json::Value& a : x->arr) {
      if (a.type != json::Value::String || a.str.empty() || !group_name_ok(a.str)) return error(400, "groups: lawn names");
      bool any = false;
      for (auto& kv : groups_) any |= kv.second == a.str;
      if (!any) return error(400, "no zone is in " + a.str);
      if (!has(p.groups, a.str)) p.groups.push_back(a.str);
    }
  }
  if (p.on) {
    if (p.groups.empty()) return error(400, "add a lawn first");
    for (const std::string& a : p.groups) {
      bool ready = false;
      for (const SmartZone& z : smart_.zones) {
        auto za = groups_.find(z.zone);
        ready |= za != groups_.end() && za->second == a && z.rate_in_hr > 0;
      }
      if (!ready) return error(400, a + " needs its sprinklers' rate first");
    }
    if (!weather_.configured()) return error(400, "set the location first (weather settings)");
    if (order_.size() > 1)
      for (int i : order_)
        if (i == index) return error(400, "program " + letter(index) + " runs back to back with others; take it out of the order first");
    if (index >= int(st.programs.size())) return error(400, "the controller has no program " + letter(index));
  }
  for (int i = 0; i < 4; i++) {
    if (i == index) continue;
    auto& o = sprogs_[i].groups;
    size_t before = o.size();
    o.erase(std::remove_if(o.begin(), o.end(), [&](const std::string& a) { return has(p.groups, a); }), o.end());
    if (o.empty() && before > 0) sprogs_[i].on = false;
  }
  sprogs_[index] = p;
  if (p.on && !was_on) smart_day_ = 0;   // turned on: plan tonight
  if (!smart_on()) extra_queue_.clear();
  return {200, "application/json", "{\"ok\":true}"};
}

bool Api::fetch_forecast(Forecast& f, std::string& err) {
  WeatherConfig c;
  {
    std::lock_guard<std::mutex> g(mu_);
    c = weather_;
  }
  if (!c.configured()) { err = "no location set (weather settings)"; return false; }
  if (!fetch_) { err = "this module can't reach the internet for weather"; return false; }
  std::string body, err2;
  auto keep = [&] {
    std::lock_guard<std::mutex> g(mu_);
    fc_ = f;
    fc_at_ = clock_ ? clock_() : int64_t(time(nullptr));
    return true;
  };
  if (fetch_("api.open-meteo.com", open_meteo_path(c), body, err) && parse_open_meteo(body, f)) return keep();
  if (err.empty()) err = "Open-Meteo sent something unexpected";
  body.clear();
  if (fetch_("api.met.no", met_no_path(c), body, err2) && parse_met_no(body, f)) return keep();
  err += "; MET Norway: " + (err2.empty() ? std::string("sent something unexpected") : err2);
  return false;
}

// Update the balance to `now` and plan the days ahead for each smart program. With write = false nothing is kept or
// sent (the preview).
bool Api::run_smart(int64_t now, bool write, std::vector<std::pair<int, Plan>>& plans, std::string& err) {
  auto t0 = std::chrono::steady_clock::now();
  auto mark = [&](const char* step) {
    long ms = long(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count());
    std::lock_guard<std::mutex> g(mu_);
    smart_trace_ += std::string(smart_trace_.empty() ? "" : ", ") + step + " " + std::to_string(ms);
    if (crumb_) crumb_(smart_trace_);
  };
  {
    std::lock_guard<std::mutex> g(mu_);
    smart_trace_.clear();
  }
  mark(write ? "run" : "preview");
  mark("fetching");
  Forecast f;
  bool fetched = fetch_forecast(f, err);
  mark(fetched ? "forecast" : "forecast failed");
  if (!fetched) return false;
  SmartConfig all;
  Rules rules;
  WeatherConfig wc;
  int64_t from;
  std::vector<int> progs;
  std::string title[4];
  bool paused[4];
  {
    std::lock_guard<std::mutex> g(mu_);
    all = smart_view(-1);
    rules = rules_;
    wc = weather_;
    from = smart_from_;
    for (int i = 0; i < 4; i++) {
      if (sprogs_[i].on) progs.push_back(i);
      title[i] = pnames_[i].empty() ? "Program " + letter(i) : pnames_[i];
      paused[i] = pauses_[i].on;
    }
  }
  // 1. The balance, from where it was left to now (a day at most: the forecast reaches back 24 hours). Any check
  // brings it up to date, so one after a morning's watering counts that watering.
  bool updated = from > 0 && now - from >= 10 * 60 && smart_advance(now, f, all, from);
  mark("balance");
  // 2. The days ahead, under the watering rules.
  auto allowed = [&](const struct tm& t) {
    if (rules.days == "weekdays") return (rules.weekdays >> t.tm_wday & 1) != 0;
    if (rules.days == "odd") return t.tm_mday % 2 == 1 && t.tm_mday != 31;
    if (rules.days == "even") return t.tm_mday % 2 == 0;
    return true;
  };
  struct tm t1, t2, tn;
  PlanDay d1, d2;
  d1.midnight = local_midnight(now, 1, &t1);
  d1.allowed = allowed(t1);
  d2.midnight = local_midnight(now, 2, &t2);
  d2.allowed = allowed(t2);
  int days_to_next = 1;
  while (days_to_next < 7) {
    local_midnight(now, 1 + days_to_next, &tn);
    if (allowed(tn)) break;
    days_to_next++;
  }
  // Tomorrow and the days after it, as far as the forecast goes (6 days: each a different weekday from today's)
  std::vector<PlanDay> days;
  std::vector<int> to_next;
  std::vector<int> wday;
  for (int k = 1; k <= 7; k++) {
    struct tm tk;
    PlanDay d;
    d.midnight = local_midnight(now, k, &tk);
    d.allowed = allowed(tk);
    days.push_back(d);
    wday.push_back(tk.tm_wday);
    int n = 1;
    while (n < 7) {
      local_midnight(now, k + n, &tn);
      if (allowed(tn)) break;
      n++;
    }
    to_next.push_back(n);
  }
  mark("days");
  struct tm lt0;
  time_t tt0 = time_t(now);
  localtime_r(&tt0, &lt0);
  Status s = c_.status();
  std::vector<std::pair<int, int>> busy;   // what the programs planned so far water: the next one fits around it
  std::vector<std::string> actions, errors;
  std::map<int, std::map<int, int>> gave;   // smart_gave_, brought up to today
  std::set<int> held;                       // zones a limit holds back, and why
  std::map<int, std::string> held_why;
  for (int i : progs) {
    SmartConfig c;
    {
      std::lock_guard<std::mutex> g(mu_);
      c = smart_view(i);
    }
    for (SmartZone& z : c.zones)
      for (const SmartZone& u : all.zones) if (u.zone == z.zone) z.deficit_in = u.deficit_in;   // brought up to now
    c.busy = busy;
    std::vector<Plan> ahead = plan_ahead(c, f, wc.lat, wc.lon, days, to_next, rules.no_from, rules.no_to);
    Plan plan = ahead.empty() ? make_plan(c, f, wc.lat, wc.lon, d1, d2, days_to_next, rules.no_from, rules.no_to)   // its "why not"
                              : ahead[0];
    const Plan* next = nullptr;   // the first watering ahead: its times and minutes go in the program
    for (size_t k = 0; k < ahead.size(); k++) {
      if (!ahead[k].water) continue;
      if (!next) next = &ahead[k];
      if (k) plan.ahead.push_back(ahead[k].start);
    }
    if (next) {
      int run = 0;
      for (const ZonePlan& z : next->zones) run += z.cycle_seconds;
      for (int st : next->starts_min) busy.push_back({st, st + (run + 59) / 60});
    }
    // 3. Into the controller's program.
    const bool have = i < int(s.programs.size());
    Program was;
    if (have) was = s.programs[size_t(i)];
    Program p = was;
    if (plan.ok) {
      p.mode = 0;   // custom days; the cycle length stays as read (our ME3 refuses 1, 2026-12-20)
      p.seasonal_pct = 100;
      // Only the days it expects to water: the controller (and the app) then show the real next waterings, not one
      // every day that the evening plan takes back. Weekdays, not dates: 6 days ahead are 6 different weekdays. If the
      // module goes away, the controller repeats that weekly pattern with the last minutes.
      // A check after midnight, before the window ends, leaves this morning's watering as it was.
      bool today = p.days[lt0.tm_wday] && lt0.tm_hour * 60 + lt0.tm_min < c.win_to;
      for (int d = 0; d < 7; d++) p.days[d] = false;
      p.days[lt0.tm_wday] = today;
      // The expected watering days on, with the first one's times and minutes (one set for all its days; each
      // evening's plan refines them). None expected: no day on, the minutes stay, unused.
      for (size_t k = 0; k < ahead.size(); k++) if (ahead[k].water) p.days[wday[k]] = true;
      if (next) {
        for (int k = 0; k < kStarts; k++) p.starts[k] = k < int(next->starts_min.size()) ? next->starts_min[size_t(k)] : kNoStart;
        for (int k = 0; k < kZoneSlots; k++) p.run_s[k] = 0;
        for (const ZonePlan& z : next->zones) if (z.zone >= 1 && z.zone <= kZoneSlots) p.run_s[z.zone - 1] = uint32_t(z.cycle_seconds);
      }
    }
    // 4. The limits, on the program as it would go out (or, with no plan, on the one that would stay).
    std::map<int, int> before;
    int gave_day;
    {
      std::lock_guard<std::mutex> g(mu_);
      gave_day = smart_gave_day_;
      for (auto& d : smart_gave_) for (auto& z : d.second) gave[d.first][z.first] = std::max(gave[d.first][z.first], z.second);
    }
    for (int k = -5; k <= 0; k++) {   // the days since the last one written down ran whatever the controller had
      struct tm tk;
      local_midnight(now, k, &tk);
      int day = yyyymmdd(tk);
      if (gave_day && day >= gave_day && was.days[tk.tm_wday])
        for (int n = 1; n <= kZoneSlots; n++) if (int v = day_seconds(was, n)) gave[day][n] = std::max(gave[day][n], v);
      // today's is in the days ahead too while it's still on (a check before the morning's watering): count it once
      if (gave.count(day) && !(k == 0 && p.days[tk.tm_wday] && !p.days[wday[0]])) for (auto& z : gave[day]) before[z.first] += z.second;
    }
    std::vector<int> order{lt0.tm_wday};
    order.insert(order.end(), wday.begin(), wday.begin() + 6);
    std::vector<Held> over;
    if (!paused[i]) over = limit_program(p, c.zones, order, before);
    std::string left_out;
    if (have && p.days[lt0.tm_wday])
      for (int n = 1; n <= kZoneSlots; n++) if (int v = day_seconds(p, n)) gave[yyyymmdd(lt0)][n] = std::max(gave[yyyymmdd(lt0)][n], v);
    for (const Held& h : over) {
      for (ZonePlan& z : plan.zones) if (z.zone == h.zone) z.seconds = z.cycle_seconds = 0, z.why = "left out: " + h.why;
      std::string t = zone_name(h.zone) + " left out: " + h.why;
      held.insert(h.zone);
      held_why[h.zone] = h.why;
      left_out += (left_out.empty() ? "" : ". ") + t;
      if (plan.ok) errors.push_back(t);
    }
    if (!over.empty()) {
      bool was_water = plan.water;
      int left = 0;
      for (const ZonePlan& z : plan.zones) left += z.seconds > 0;
      plan.water = left > 0;
      if (was_water) {   // the planner's own summary counts the zones left out
        char b[80];
        snprintf(b, sizeof b, "Watering %d zone%s at %d:%02d", left, left == 1 ? "" : "s", plan.start_min / 60, plan.start_min % 60);
        plan.summary = left ? b : "No watering tomorrow";
      }
      plan.summary += ". " + left_out;
    }
    std::string action = plan.summary;
    if (write && paused[i]) {
      if (plan.ok) action = "Paused, so the program is unchanged";
    } else if (write && (plan.ok || !over.empty())) {
      if (!have) {
        plan.ok = false;
        action = "Couldn't write the plan: programs not read from the controller yet";
      } else {
        bool same = was.mode == p.mode && was.seasonal_pct == p.seasonal_pct;
        for (int d = 0; d < 7; d++) same &= was.days[d] == p.days[d];
        for (int k = 0; k < kStarts; k++) same &= was.starts[k] == p.starts[k];
        for (int k = 0; k < kZoneSlots; k++) same &= was.run_s[k] == p.run_s[k];
        auto cmd = std::make_shared<Command>();
        cmd->type = CmdType::WriteProgram;
        cmd->prog = p;
        if (same) {
          // the controller already has it: no write
        } else if (!c_.submit(cmd, 8000)) {
          plan.ok = false;
          action = "Couldn't write the plan to program " + letter(i) + ": " + cmd->error;
        }
      }
    }
    std::string who = progs.size() > 1 ? title[i] + ": " : "";
    actions.push_back(who + action);
    if (!plan.ok) errors.push_back(who + action);
    plans.push_back({i, plan});
  }
  mark("plan");
  if (!write) return true;
  {
    Weather24 w1 = sum_weather(f, d1.midnight, d1.midnight + 86400, wc.lat, wc.lon);
    std::lock_guard<std::mutex> g(mu_);
    for (const SmartZone& z : all.zones) if (z.on) smart_use_[z.zone] = w1.et0_in * zone_kc(z, t1.tm_mon + 1, sun_k(z, w1));
  }
  {
    std::lock_guard<std::mutex> g(mu_);
    if (updated) {
      for (const SmartZone& z : all.zones)
        for (SmartZone& live : smart_.zones) if (live.zone == z.zone) live.deficit_in = z.deficit_in;
      smart_from_ = now;
    } else if (smart_from_ == 0) {
      smart_from_ = now;   // the first night: the balance starts here
    }
    for (auto& pp : plans) smart_plans_[pp.first] = pp.second;
    smart_plan_at_ = now;
    smart_error_.clear();
    int oldest = 0;
    struct tm told;
    local_midnight(now, -6, &told);
    oldest = yyyymmdd(told);
    for (auto d = gave.begin(); d != gave.end();) d = d->first < oldest ? gave.erase(d) : std::next(d);
    smart_gave_ = gave;
    smart_gave_day_ = yyyymmdd(lt0);
    for (int n : smart_held_) held_why.erase(n);   // told already
    smart_held_ = held;
    for (const std::string& e : errors) smart_error_ += (smart_error_.empty() ? "" : "; ") + e;
  }
  save_state();
  for (const std::string& a : actions) log("Smart watering", a);
  for (auto& h : held_why) alert("held", zone_name(h.first) + " won't be watered", h.second, 0, {{"zone", std::to_string(h.first)}});
  c_.touch();
  return true;
}

bool Api::smart_advance(int64_t now, const Forecast& f, SmartConfig& c, int64_t from) {
  WeatherConfig wc;
  std::vector<RunEntry> runs;
  {
    std::lock_guard<std::mutex> g(mu_);
    wc = weather_;
    for (const RunEntry& e : history_) if (e.seconds > 0 && e.t >= from) runs.push_back(e);
  }
  int64_t a = std::max(from, now - 24 * 3600);
  Weather24 w = sum_weather(f, a, now, wc.lat, wc.lon);
  if (!w.et_known) return false;
  time_t tt = time_t(now);
  struct tm lt;
  localtime_r(&tt, &lt);
  for (SmartZone& z : c.zones) {
    if (!z.on || z.rate_in_hr <= 0) continue;
    double given = 0;
    for (const RunEntry& e : runs)
      if (e.zone == z.zone && e.t >= a) given += e.seconds / 3600.0 * z.rate_in_hr * (1 - (at_roots(z.heads) ? 0 : loss_over(f, e.t, e.seconds)));
    update_deficit(z, w.et0_in, w.rain_in, given, lt.tm_mon + 1, sun_k(z, w));
  }
  return true;
}

// The owner looked at a lawn, or part of one. Bring the balance up to now, let each zone looked at learn from its
// own waterings, and keep both. "zone": that zone and the rest of its group; "zones": only those.
Response Api::smart_report(const std::string& body) {
  json::Value v;
  if (!json::parse(body, v) || v.type != json::Value::Object) return error(400, "body must be a JSON object");
  const json::Value* zn = v.get("zone");
  const json::Value* zs = v.get("zones");
  const json::Value* lk = v.get("looks");
  bool ok = lk && lk->type == json::Value::String && sane_name(lk->str, {"dry", "fine", "soggy"}) && !zn != !zs;
  std::set<int> picked;
  if (ok && zn) ok = zn->is_int(), picked.insert(int(zn->num));
  if (ok && zs) {
    ok = zs->type == json::Value::Array && !zs->arr.empty();
    if (ok) for (const json::Value& x : zs->arr) ok &= x.is_int(), picked.insert(int(x.num));
  }
  if (!ok) return error(400, "{\"zone\": 3 (its whole lawn) or \"zones\": [3] (just those), \"looks\": \"dry\" | \"fine\" | \"soggy\"}");
  int64_t now = clock_ ? clock_() : int64_t(time(nullptr));
  SmartConfig c;
  int64_t from;
  {
    std::lock_guard<std::mutex> g(mu_);
    c = smart_view(-1);
    from = smart_from_;
  }
  for (int n : picked) {
    bool on = false;
    for (const SmartZone& z : c.zones) on |= z.zone == n && z.on && z.rate_in_hr > 0;
    if (!on) return error(400, "zone " + std::to_string(n) + " isn't set up for smart watering");
  }
  std::string group;   // the whole lawn's name, when that's what was looked at
  if (zn)
    for (const SmartZone& z : c.zones) if (z.zone == *picked.begin()) group = z.group;
  int first = *picked.begin();
  if (!group.empty())
    for (const SmartZone& z : c.zones) if (z.group == group && z.on && z.rate_in_hr > 0) picked.insert(z.zone);
  Forecast f;
  std::string err;
  if (!fetch_forecast(f, err)) return error(503, err);
  bool advanced = from > 0 && now > from && smart_advance(now, f, c, from);
  std::string what;
  for (SmartZone& z : c.zones) {
    if (!picked.count(z.zone)) continue;
    // the last watering of this zone, and what it gave
    double hours_since = -1, last_given = 0;
    {
      std::lock_guard<std::mutex> g(mu_);
      for (auto it = history_.rbegin(); it != history_.rend(); ++it)
        if (it->zone == z.zone && it->seconds > 0) {
          hours_since = (now - it->t - it->seconds) / 3600.0;
          last_given = it->seconds / 3600.0 * z.rate_in_hr * (1 - (at_roots(z.heads) ? 0 : loss_over(f, it->t, it->seconds)));
          break;
        }
    }
    std::string w = learn(z, lk->str, hours_since, last_given);
    z.looks++;
    if (z.zone == first) what = w;
  }
  std::string name = group;
  {
    std::lock_guard<std::mutex> g(mu_);
    for (const SmartZone& z : c.zones)
      for (SmartZone& live : smart_.zones)
        if (live.zone == z.zone) {
          if (advanced || picked.count(z.zone)) live.deficit_in = z.deficit_in;
          if (picked.count(z.zone)) live.use_k = z.use_k, live.hold_k = z.hold_k, live.looks = z.looks;
        }
    if (advanced) smart_from_ = now;
    if (picked.count(smart_ask_.zone)) smart_ask_ = {};
  }
  if (name.empty())
    for (int n : picked) name += (name.empty() ? "" : ", ") + zone_name(n);   // takes the lock itself
  save_state();
  log("Smart watering", name + (zs && picked.size() > 1 ? " look " : " looks ") + lk->str + ". " + what);
  c_.touch();
  std::string out = smart_json();
  return {200, "application/json", "{\"learned\":" + json::str(what) + ",\"smart\":" + out + "}"};
}

// Check-ins: a look at a zone teaches the most when the model says it's about due (dry or fine tells which way
// it's off) or the day after a good watering (soggy or fine). Late afternoon, when a thirsty lawn shows it; one
// question a day at most, and a zone is asked less often as it learns (3 days apart at first, up to 2 weeks).
void Api::smart_ask_tick(int64_t now) {
  time_t tt = time_t(now);
  struct tm lt;
  localtime_r(&tt, &lt);
  int m = lt.tm_hour * 60 + lt.tm_min;
  int day = yyyymmdd(lt);
  int64_t midnight = local_midnight(now, 0, nullptr);
  SmartConfig c;
  std::vector<RunEntry> runs;
  {
    std::lock_guard<std::mutex> g(mu_);
    if (smart_ask_.zone && now - smart_ask_.at > 36 * 3600) smart_ask_ = {};   // unanswered: let it go
    if (!smart_on() || !smart_.check_ins || m < 17 * 60 || m >= 19 * 60 || smart_ask_day_ == day) return;
    smart_ask_day_ = day;
    c = smart_view(-1);
    for (const RunEntry& e : history_) if (e.seconds > 0 && e.t >= now - 40 * 3600) runs.push_back(e);
  }
  int best = 0;
  double best_score = 1e9;
  std::string reason;
  for (const SmartZone& z : c.zones) {
    if (!z.on || z.rate_in_hr <= 0) continue;
    int gap_days = std::min(3 + 2 * z.looks, 14);
    bool recent = false;   // a group is asked as one: any of its zones asked lately counts
    {
      std::lock_guard<std::mutex> g(mu_);
      for (const SmartZone& o : c.zones) {
        if (o.zone != z.zone && (z.group.empty() || o.group != z.group)) continue;
        auto a = smart_asked_.find(o.zone);
        recent |= a != smart_asked_.end() && now - a->second < int64_t(gap_days) * 86400 - 3600;
      }
    }
    if (recent) continue;
    double use = 0, given_today = 0, given_yday = 0;
    {
      std::lock_guard<std::mutex> g(mu_);
      auto u = smart_use_.find(z.zone);
      if (u != smart_use_.end()) use = u->second;
    }
    for (const RunEntry& e : runs) {
      if (e.zone != z.zone) continue;
      double in = e.seconds / 3600.0 * z.rate_in_hr * 0.95;
      if (e.t >= midnight) given_today += in;
      else if (e.t >= midnight - 86400) given_yday += in;
    }
    double b = bucket_in(z), f = b > 0 ? std::max(0.0, z.deficit_in + 0.75 * use - given_today) / b : 0;
    if (std::fabs(f - 0.5) <= 0.12 && std::fabs(f - 0.5) < best_score) best = z.zone, best_score = std::fabs(f - 0.5), reason = "due";
    else if (!best && (given_today >= 0.4 || given_yday >= 0.4) && best_score > 1) best = z.zone, best_score = 1, reason = "watered";
  }
  if (!best) return;
  std::string name;
  for (const SmartZone& z : c.zones) if (z.zone == best) name = z.group;
  {
    std::lock_guard<std::mutex> g(mu_);
    auto n = names_.find(best);
    if (name.empty()) name = n != names_.end() ? n->second : "Zone " + std::to_string(best);
    smart_ask_ = {best, now, reason};
    smart_asked_[best] = now;
  }
  alert("look", "How's the " + name + " looking?",
        reason == "due" ? "It should be due for water soon. Dry, fine or soggy? Your answer tunes its watering."
                        : "It was watered recently. Dry, fine or soggy? Your answer tunes its watering.",
        0, {{"zone", std::to_string(best)}});
}

// The extras (smart.hpp): a new lawn's short waterings and the hot-afternoon cooling, started zone by zone by the
// module (they can't share the program's one run time per zone with the morning watering). Every 30 s.
void Api::smart_extras_tick(int64_t now, const struct tm& lt) {
  int m = lt.tm_hour * 60 + lt.tm_min, day = yyyymmdd(lt);
  // 1. Zones waiting their turn: the next one when the controller is idle
  {
    std::pair<int, int> next{0, 0};
    {
      std::lock_guard<std::mutex> g(mu_);
      if (!smart_on()) extra_queue_.clear();
      if (!extra_queue_.empty()) next = extra_queue_.front();
    }
    if (next.first) {
      Status s = c_.status();
      if (s.connected && s.queue.empty() && s.active.empty()) {
        auto cmd = std::make_shared<Command>();
        cmd->type = CmdType::RunZone;
        cmd->a = next.first;
        cmd->b = next.second;
        c_.submit(cmd, 5000);
        std::lock_guard<std::mutex> g(mu_);
        if (!extra_queue_.empty()) extra_queue_.erase(extra_queue_.begin());
      }
      return;   // one thing at a time
    }
  }
  SmartConfig c;
  Rules rules;
  {
    std::lock_guard<std::mutex> g(mu_);
    c = smart_view(-1);
    rules = rules_;
  }
  if (!c.enabled) return;
  // 2. New lawns whose time is up: back to the usual watering, full
  std::set<std::string> grown;
  {
    std::lock_guard<std::mutex> g(mu_);
    for (SmartZone& z : smart_.zones)
      if (z.new_until > 0 && now >= z.new_until) {
        z.new_until = 0, z.deficit_in = 0;
        auto a = groups_.find(z.zone);
        auto n = names_.find(z.zone);   // not zone_name(): the lock is held
        grown.insert(a != groups_.end() ? a->second : n != names_.end() ? n->second : "Zone " + std::to_string(z.zone));
      }
  }
  if (!grown.empty()) {
    save_state();
    for (const std::string& n : grown) log("Smart watering", n + " is established: back to its usual watering");
  }
  // 3. What's due now?
  int slot = -1;
  for (int i = 0; i < 3; i++)
    if (m >= kNewLawnSlots[i] && m < kNewLawnSlots[i] + 90) slot = i;
  std::vector<const SmartZone*> fresh, cool;
  for (const SmartZone& z : c.zones) {
    if (!z.on || z.rate_in_hr <= 0) continue;
    if (z.new_until > now) fresh.push_back(&z);
    else if (c.cool && cool_season(z.plant) && !at_roots(z.heads)) cool.push_back(&z);   // drip can't cool the blades
  }
  bool want_new, want_cool;
  {
    std::lock_guard<std::mutex> g(mu_);
    want_new = slot >= 0 && !fresh.empty() && smart_new_slot_ != day * 10 + slot;
    want_cool = !cool.empty() && m >= 13 * 60 && m < 15 * 60 && smart_cool_day_ != day;
  }
  if (!want_new && !want_cool) return;
  Status s = c_.status();
  if (!s.connected || !s.queue.empty() || !s.active.empty()) return;   // something's watering: try again in 30 s
  bool paused = s.rain_delay_days > 0 || !s.dial_auto;
  auto done = [&] {
    std::lock_guard<std::mutex> g(mu_);
    if (want_new) smart_new_slot_ = day * 10 + slot;
    if (want_cool) smart_cool_day_ = day;
  };
  bool allowed = rules.days == "weekdays" ? (rules.weekdays >> lt.tm_wday & 1) != 0
               : rules.days == "odd"      ? lt.tm_mday % 2 == 1 && lt.tm_mday != 31
               : rules.days == "even"     ? lt.tm_mday % 2 == 0
                                          : true;
  if (paused || !allowed || no_watering_at(m, rules.no_from, rules.no_to)) { done(); return; }   // a pause and the rules come first   // the watering rules come first
  Forecast f;
  {
    std::lock_guard<std::mutex> g(mu_);
    if (fc_at_ && now - fc_at_ < 6 * 3600) f = fc_;
  }
  std::string err;
  if (f.t.empty() && !fetch_forecast(f, err)) { done(); return; }
  int64_t mid = local_midnight(now, 0, nullptr);
  DayWeather w = day_weather(f, mid, mid + 86400, now);
  DayWeather here = day_weather(f, now - 3600, now + 3600, now);
  auto names = [&](const std::vector<const SmartZone*>& zs) {
    std::set<std::string> n;
    for (const SmartZone* z : zs) n.insert(z->group.empty() ? zone_name(z->zone) : z->group);
    std::string out;
    for (const std::string& x : n) out += (out.empty() ? "" : ", ") + x;
    return out;
  };
  done();
  if (want_new) {
    std::string why = w.rain_in >= 0.1 ? "rain today" : here.min_c < 2 ? "near freezing" : (slot == 1 && w.max_c < 21) ? "a cool day" : "";
    if (!why.empty()) {
      log("Smart watering", "Skipped keeping " + names(fresh) + " damp: " + why);
    } else {
      std::lock_guard<std::mutex> g(mu_);
      for (const SmartZone* z : fresh) {
        extra_queue_.push_back({z->zone, extra_minutes(kNewLawnIn, z->rate_in_hr, 2, 10)});
        for (SmartZone& live : smart_.zones) if (live.zone == z->zone) live.deficit_in = 0;
      }
    }
    if (why.empty()) log("Smart watering", "Keeping " + names(fresh) + " damp (a new lawn)");
  }
  if (want_cool && w.max_c >= kCoolAtC && (here.wind_now_mph < 0 || here.wind_now_mph <= 12) && w.rain_in < 0.05) {
    {
      std::lock_guard<std::mutex> g(mu_);
      for (const SmartZone* z : cool) extra_queue_.push_back({z->zone, extra_minutes(kCoolIn, z->rate_in_hr, 2, 5)});
    }
    log("Smart watering", "Cooling " + names(cool) + " for a " + std::to_string(int(std::lround(w.max_c * 9 / 5 + 32))) + " °F afternoon");
  }
}

void Api::smart_tick() {
  {
    std::lock_guard<std::mutex> g(mu_);
    if (!smart_on()) return;
  }
  int64_t now = clock_ ? clock_() : int64_t(time(nullptr));
  time_t tt = time_t(now);
  struct tm lt;
  localtime_r(&tt, &lt);
  int m = lt.tm_hour * 60 + lt.tm_min;
  smart_ask_tick(now);
  smart_extras_tick(now, lt);
  if (m < kPlanAt) return;
  int day = yyyymmdd(lt);
  {
    std::lock_guard<std::mutex> g(mu_);
    if (smart_day_ == day) return;
    if (smart_try_ && now - smart_try_ < 10 * 60) return;   // a failed try: again in 10 minutes
    smart_try_ = now;
  }
  std::vector<std::pair<int, Plan>> plans;
  std::string err;
  bool ok = run_smart(now, true, plans, err);
  if (!ok && m < 23 * 60) {
    std::lock_guard<std::mutex> g(mu_);
    smart_error_ = err;
    return;   // retry until 23:00; after that, the program stays as it is
  }
  {
    std::lock_guard<std::mutex> g(mu_);
    smart_day_ = day;
    smart_try_ = 0;
    if (!ok) smart_error_ = err;
  }
  if (!ok) log("Smart watering", "Couldn't get the forecast (" + err + "), so the programs stay as they are");
}

namespace {
std::string plan_json(const Plan& p, int64_t at) {
  std::ostringstream o;
  o << "{\"at\":" << at << ",\"ok\":" << (p.ok ? "true" : "false") << ",\"water\":" << (p.water ? "true" : "false")
    << ",\"deferred\":" << (p.deferred ? "true" : "false") << ",\"start\":" << p.start << ",\"start_min\":" << p.start_min
    << ",\"starts_min\":[";
  for (size_t i = 0; i < p.starts_min.size(); i++) o << (i ? "," : "") << p.starts_min[i];
  o << "],\"ahead\":[";
  for (size_t i = 0; i < p.ahead.size(); i++) o << (i ? "," : "") << p.ahead[i];
  o << "]"
    << ",\"loss\":" << num(p.loss) << ",\"sunrise\":" << p.sunrise << ",\"summary\":" << json::str(p.summary) << ",\"zones\":[";
  bool first = true;
  for (const ZonePlan& z : p.zones) {
    o << (first ? "" : ",") << "{\"zone\":" << z.zone << ",\"need_in\":" << num(z.need_in) << ",\"seconds\":" << z.seconds
      << ",\"cycle_seconds\":" << z.cycle_seconds
      << ",\"wind_mph\":" << num(z.wind_mph, "%.1f") << ",\"loss\":" << num(z.loss) << ",\"why\":" << json::str(z.why) << "}";
    first = false;
  }
  o << "]}";
  return o.str();
}
}  // namespace

std::string Api::smart_json(const std::vector<std::pair<int, Plan>>* preview, int64_t preview_at) {
  Status st = c_.status();   // for zones that another program waters too (they'd get it twice)
  int month;
  {
    time_t tt = time_t(clock_ ? clock_() : int64_t(time(nullptr)));
    struct tm lt;
    localtime_r(&tt, &lt);
    month = lt.tm_mon + 1;
  }
  std::lock_guard<std::mutex> g(mu_);
  SmartConfig c = smart_view(-1);
  std::ostringstream o;
  o << "{\"check_ins\":" << (smart_.check_ins ? "true" : "false") << ",\"cool\":" << (smart_.cool ? "true" : "false")
    << ",\"plan_at\":" << kPlanAt << ",\"programs\":[";
  bool first = true;
  for (int i = 0; i < 4; i++) {   // the smart programs, each with its last plan
    if (!sprogs_[i].on) continue;
    o << (first ? "" : ",") << "{\"program\":" << json::str(letter(i)) << ",\"smart\":" << sprog_json(i) << ",\"plan\":";
    first = false;
    const Plan* p = nullptr;
    if (preview) {
      for (const auto& pp : *preview) if (pp.first == i) p = &pp.second;
    } else if (smart_plan_at_) {
      p = &smart_plans_[i];
    }
    o << (p ? plan_json(*p, preview ? preview_at : smart_plan_at_) : "null") << "}";
  }
  o << "],\"zones\":[";
  first = true;
  for (const SmartZone& z : c.zones) {
    std::string prog;
    for (int i = 0; i < 4; i++) if (sprogs_[i].on && !z.group.empty() && has(sprogs_[i].groups, z.group)) prog = letter(i);
    o << (first ? "" : ",") << "{\"zone\":" << z.zone << ",\"on\":" << (z.on ? "true" : "false") << ",\"program\":" << json::str(prog)
      << ",\"rate_in_hr\":" << num(z.rate_in_hr) << ",\"heads\":" << json::str(z.heads)
      << ",\"plant\":" << json::str(z.plant) << ",\"soil\":" << json::str(z.soil) << ",\"sun\":" << json::str(z.sun) << ",\"sun_from\":" << z.sun_from << ",\"sun_to\":" << z.sun_to << ",\"sun_at\":" << z.sun_at << ",\"new_until\":" << z.new_until
      << ",\"adjust\":" << num(z.adjust) << ",\"deficit_in\":" << num(z.deficit_in) << ",\"bucket_in\":" << num(bucket_in(z)) << ",\"slope\":" << z.slope;
    auto u = smart_use_.find(z.zone);   // what it's expected to use the day planned for (inches)
    if (u != smart_use_.end()) o << ",\"use_in\":" << num(u->second, "%.3f");
    o << ",\"kc\":" << num(zone_kc(z, month)) << ",\"use_k\":" << num(z.use_k) << ",\"hold_k\":" << num(z.hold_k)
      << ",\"looks\":" << z.looks << ",\"group\":" << json::str(z.group) << "}";
    first = false;
  }
  o << "],\"also_in\":[";
  first = true;
  for (const Program& pr : st.programs) {
    if (pr.index >= 0 && pr.index < 4 && sprogs_[pr.index].on) continue;
    bool starts = false;
    for (int t : pr.starts) starts |= t < kNoStart;
    if (!starts) continue;
    for (const SmartZone& z : c.zones)
      if (z.on && z.zone >= 1 && z.zone <= kZoneSlots && pr.run_s[z.zone - 1] > 0) {
        o << (first ? "" : ",") << "{\"zone\":" << z.zone << ",\"program\":" << json::str(letter(pr.index))
          << ",\"seconds\":" << pr.run_s[z.zone - 1] << "}";
        first = false;
      }
  }
  o << "],\"error\":" << json::str(smart_error_) << ",\"trace\":" << json::str(smart_trace_) << ",\"ask\":";
  if (smart_ask_.zone) o << "{\"zone\":" << smart_ask_.zone << ",\"at\":" << smart_ask_.at << ",\"reason\":" << json::str(smart_ask_.reason) << "}";
  else o << "null";
  o << "}";
  return o.str();
}

Response Api::smart_route(const std::string& method, const std::vector<std::string>& p, const std::string& body) {
  if (method == "GET" && p.size() == 2) return {200, "application/json", smart_json()};
  int64_t now = clock_ ? clock_() : int64_t(time(nullptr));
  if (method == "POST" && p.size() == 3 && p[2] == "report") return smart_report(body);
  if (method == "POST" && p.size() == 3 && (p[2] == "preview" || p[2] == "run")) {
    std::vector<std::pair<int, Plan>> plans;
    std::string err;
    if (p[2] == "preview") {
      if (!run_smart(now, false, plans, err)) return error(503, err);
      std::string out = smart_json(&plans, now);
      {
        std::lock_guard<std::mutex> g(mu_);
        smart_trace_ += ", reply built";
        if (crumb_) crumb_(smart_trace_);
      }
      return {200, "application/json", out};
    }
    {
      std::lock_guard<std::mutex> g(mu_);
      if (!smart_on()) return error(409, "no program has smart watering on");
    }
    if (!run_smart(now, true, plans, err)) return error(503, err);
    return {200, "application/json", smart_json()};
  }
  if (method != "PUT" || p.size() != 2) return error(405, "GET or PUT /api/smart, POST /api/smart/preview, /run or /report");

  json::Value v;
  if (!json::parse(body, v) || v.type != json::Value::Object) return error(400, "body must be a JSON object");
  for (const char* k : {"enabled", "program", "win_from", "win_to"})
    if (v.get(k)) return error(400, std::string(k) + ": smart watering is set on a program now (PUT /api/programs/{A-D}/meta {\"smart\": {...}})");
  SmartConfig c;
  std::map<int, std::string> groups;
  {
    std::lock_guard<std::mutex> g(mu_);
    c = smart_view(-1);
    groups = groups_;
  }
  std::vector<int> shared_from;   // zones whose shared settings this request set: their group takes them
  if (const json::Value* zs = v.get("zones")) {
    if (zs->type != json::Value::Array) return error(400, "zones is a list");
    for (const json::Value& zv : zs->arr) {
      const json::Value* zn = zv.get("zone");
      if (!zn || !zn->is_int() || zn->num < 1 || zn->num > kZoneSlots) return error(400, "each zone needs \"zone\": its number");
      if (zv.get("on")) return error(400, "on: add the zone's lawn to a smart program instead");
      SmartZone* z = nullptr;
      for (SmartZone& e : c.zones) if (e.zone == int(zn->num)) z = &e;
      if (!z) {
        c.zones.push_back({});
        z = &c.zones.back();
        z->zone = int(zn->num);
        auto a = groups.find(z->zone);
        if (a != groups.end()) z->group = a->second;
        for (const SmartZone& o : c.zones)   // already in a lawn: it takes the lawn's settings
          if (o.zone != z->zone && !z->group.empty() && o.group == z->group) {
            z->plant = o.plant, z->soil = o.soil, z->adjust = o.adjust, z->use_k = o.use_k, z->hold_k = o.hold_k, z->looks = o.looks, z->new_until = o.new_until;
            break;
          }
      }
      if (const json::Value* x = zv.get("rate_in_hr")) {
        if (x->type != json::Value::Number || x->num < 0.05 || x->num > 5) return error(400, "rate_in_hr: 0.05 to 5 inches per hour");
        z->rate_in_hr = x->num;
      }
      if (const json::Value* x = zv.get("group")) {
        if (x->type != json::Value::String || !group_name_ok(x->str)) return error(400, "group: a name, up to 40 characters (\"\": on its own)");
        if (x->str != z->group) {   // joining a group: it takes the group's settings, unless this request sets them
          z->group = x->str;
          for (const SmartZone& o : c.zones)
            if (o.zone != z->zone && !o.group.empty() && o.group == z->group) {
              z->plant = o.plant, z->soil = o.soil, z->sun = o.sun, z->adjust = o.adjust;
              if (!z->looks) z->use_k = o.use_k, z->hold_k = o.hold_k, z->looks = o.looks;   // a starting point; its own from here
              break;
            }
        }
        if (z->group.empty()) groups.erase(z->zone); else groups[z->zone] = z->group;
      }
      if (zv.get("plant") || zv.get("soil") || zv.get("adjust")) shared_from.push_back(z->zone);   // sun stays per zone
      if (const json::Value* x = zv.get("heads")) {
        if (x->type != json::Value::String || !sane_name(x->str, {"", "spray", "rotor", "rotary", "drip", "bubbler", "measured"}))
          return error(400, "heads: spray, rotor, rotary, drip, bubbler or measured");
        z->heads = x->str;
      }
      if (const json::Value* x = zv.get("plant")) {
        if (x->type != json::Value::String || !known_plant(x->str)) return error(400, "plant: a grass (tall_fescue, kentucky_bluegrass, perennial_ryegrass, fine_fescue, cool_grass, bermuda, st_augustine, zoysia, buffalograss, warm_grass) or shrubs, trees, natives, vegetables");
        z->plant = x->str;
      }
      if (const json::Value* x = zv.get("soil")) {
        if (x->type != json::Value::String || !sane_name(x->str, {"sand", "loam", "clay"})) return error(400, "soil: sand, loam or clay");
        z->soil = x->str;
      }
      if (const json::Value* x = zv.get("sun")) {
        if (x->type != json::Value::String || !sane_name(x->str, {"full", "part", "shade"})) return error(400, "sun: full, part or shade");
        z->sun = x->str;
      }
      for (auto [k, out] : {std::pair<const char*, int*>{"sun_from", &z->sun_from}, {"sun_to", &z->sun_to}})
        if (const json::Value* x = zv.get(k)) {
          if (!x->is_int() || x->num < -1 || x->num > 1440) return error(400, "sun_from / sun_to: minutes after midnight, or -1 for none");
          *out = int(x->num);
        }
      if (z->sun_from >= 0 && z->sun_to >= 0 && z->sun_to <= z->sun_from) return error(400, "the sun hours end before they start");
      if (zv.get("sun_from") || zv.get("sun_to")) z->sun_at = clock_ ? clock_() : int64_t(time(nullptr));   // their day sets the angles
      if (const json::Value* x = zv.get("slope")) {   // stays per zone, like sun
        if (!x->is_int() || x->num < 0 || x->num > 100) return error(400, "slope: 0 to 100 percent");
        z->slope = int(x->num);
      }
      if (const json::Value* x = zv.get("adjust")) {
        if (x->type != json::Value::Number || x->num < 0.5 || x->num > 1.5) return error(400, "adjust: 0.5 to 1.5");
        z->adjust = x->num;
      }
      if (const json::Value* x = zv.get("deficit_in")) {
        if (x->type != json::Value::Number || x->num < 0 || x->num > 5) return error(400, "deficit_in: 0 to 5");
        z->deficit_in = std::min(x->num, bucket_in(*z));
      }
      if (const json::Value* x = zv.get("new_days")) {   // a new lawn for that many days (0: established now)
        if (!x->is_int() || x->num < 0 || x->num > 60) return error(400, "new_days: 0 to 60");
        z->new_until = x->num > 0 ? (clock_ ? clock_() : int64_t(time(nullptr))) + int64_t(x->num) * 86400 : 0;
        z->deficit_in = 0;
        shared_from.push_back(z->zone);
      }
    }
  }
  for (int zn : shared_from) share_group(c, zn);
  if (const json::Value* x = v.get("check_ins")) {
    if (x->type != json::Value::Bool) return error(400, "check_ins is true or false");
    c.check_ins = x->b;
  }
  if (const json::Value* x = v.get("cool")) {
    if (x->type != json::Value::Bool) return error(400, "cool is true or false");
    c.cool = x->b;
  }
  {
    std::lock_guard<std::mutex> g(mu_);
    // a zone a smart program waters needs its rate
    for (const SmartZone& z : c.zones) {
      if (z.rate_in_hr > 0) continue;
      auto a = groups.find(z.zone);
      for (const SmartProg& sp : sprogs_)
        if (sp.on && a != groups.end() && has(sp.groups, a->second))
          return error(400, "zone " + std::to_string(z.zone) + " needs its rate (inches per hour) first");
    }
    if (!c.check_ins) smart_ask_ = {};   // no more questions, and none waiting
    smart_.check_ins = c.check_ins;
    smart_.cool = c.cool;
    smart_.zones = c.zones;
    groups_ = groups;
    group_kinds();
  }
  save_state();
  c_.touch();
  return {200, "application/json", smart_json()};
}

// smart \t balance up to (unix) \t last night (yyyymmdd) \t check-ins \t cool
// sprog \t D \t on \t win_from \t win_to \t lawn \t lawn ...
// szone \t zone \t rate \t plant \t soil \t sun \t adjust \t deficit \t use_k \t hold_k \t looks \t heads \t sun_from \t sun_to \t sun_at \t new_until \t slope
// (Each zone's lawn is a zone setting: "zgroup" in api.cpp.)
std::string Api::smart_line() {   // called with mu_ held
  std::string b;
  if (!smart_.zones.empty() || smart_on())
    b = "smart\t" + std::to_string(smart_from_) + "\t" + std::to_string(smart_day_) + "\t" + (smart_.check_ins ? "1" : "0") + "\t" +
        (smart_.cool ? "1" : "0") + "\n";
  for (int i = 0; i < 4; i++) {
    const SmartProg& sp = sprogs_[i];
    if (!sp.on && sp.groups.empty() && sp.win_from == 3 * 60 && sp.win_to == 9 * 60) continue;
    b += "sprog\t" + letter(i) + "\t" + (sp.on ? "1" : "0") + "\t" + std::to_string(sp.win_from) + "\t" + std::to_string(sp.win_to);
    for (const std::string& a : sp.groups) b += "\t" + a;
    b += "\n";
  }
  if (smart_gave_day_) {   // sgave \t last day written down \t day:zone:seconds ...
    b += "sgave\t" + std::to_string(smart_gave_day_);
    for (auto& d : smart_gave_)
      for (auto& z : d.second) b += "\t" + std::to_string(d.first) + ":" + std::to_string(z.first) + ":" + std::to_string(z.second);
    b += "\n";
  }
  for (const SmartZone& z : smart_.zones)
    b += "szone\t" + std::to_string(z.zone) + "\t" + num(z.rate_in_hr, "%.3f") + "\t" + z.plant + "\t" + z.soil + "\t" + z.sun + "\t" +
         num(z.adjust) + "\t" + num(z.deficit_in, "%.3f") + "\t" + num(z.use_k, "%.3f") + "\t" + num(z.hold_k, "%.3f") + "\t" +
         std::to_string(z.looks) + "\t" + z.heads + "\t" + std::to_string(z.sun_from) + "\t" + std::to_string(z.sun_to) + "\t" +
         std::to_string(z.sun_at) + "\t" + std::to_string(z.new_until) + "\t" + std::to_string(z.slope) + "\n";
  return b;
}

void Api::smart_load(const std::string& line) {   // called with mu_ held, at start-up
  std::vector<std::string> f;
  size_t a = 0;
  for (;;) {
    size_t b = line.find('\t', a);
    f.push_back(line.substr(a, b == std::string::npos ? b : b - a));
    if (b == std::string::npos) break;
    a = b + 1;
  }
  if (f[0] == "smart" && f.size() == 5) {
    smart_from_ = std::strtoll(f[1].c_str(), nullptr, 10);
    smart_day_ = std::atoi(f[2].c_str());
    smart_.check_ins = f[3] != "0";
    smart_.cool = f[4] == "1";
  } else if (f[0] == "sprog" && f.size() >= 5 && f[1].size() == 1 && f[1][0] >= 'A' && f[1][0] <= 'D') {
    SmartProg& sp = sprogs_[f[1][0] - 'A'];
    sp.on = f[2] == "1";
    sp.win_from = std::atoi(f[3].c_str());
    sp.win_to = std::atoi(f[4].c_str());
    for (size_t k = 5; k < f.size(); k++) if (!f[k].empty()) sp.groups.push_back(f[k]);
  } else if (f[0] == "sgave" && f.size() >= 2) {
    smart_gave_day_ = std::atoi(f[1].c_str());
    for (size_t k = 2; k < f.size(); k++) {
      int d = 0, n = 0, v = 0;
      if (sscanf(f[k].c_str(), "%d:%d:%d", &d, &n, &v) == 3) smart_gave_[d][n] = v;
    }
  } else if (f[0] == "szone" && f.size() >= 16) {
    if (f.size() >= 18) {   // saved by a test build before smart watering moved onto programs: on and the group were here
      if (!f[13].empty()) groups_[std::atoi(f[1].c_str())] = f[13];
      f.erase(f.begin() + 13);
      f.erase(f.begin() + 2);
    }
    SmartZone z;
    z.zone = std::atoi(f[1].c_str());
    z.rate_in_hr = std::atof(f[2].c_str());
    z.plant = f[3];
    z.soil = f[4];
    z.sun = f[5];
    z.adjust = std::atof(f[6].c_str());
    z.deficit_in = std::atof(f[7].c_str());
    z.use_k = std::atof(f[8].c_str());
    z.hold_k = std::atof(f[9].c_str());
    z.looks = std::atoi(f[10].c_str());
    z.heads = f[11];
    z.sun_from = std::atoi(f[12].c_str());
    z.sun_to = std::atoi(f[13].c_str());
    z.sun_at = std::strtoll(f[14].c_str(), nullptr, 10);
    z.new_until = std::strtoll(f[15].c_str(), nullptr, 10);
    if (f.size() >= 17) z.slope = std::min(100, std::max(0, std::atoi(f[16].c_str())));   // 0.1.5 on
    if (z.zone >= 1 && z.zone <= kZoneSlots) smart_.zones.push_back(z);
  }
}

}  // namespace rb
