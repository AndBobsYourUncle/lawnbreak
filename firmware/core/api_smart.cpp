// Smart watering on the module (docs/smart-watering.md, logic in core/smart.cpp). Each night at 20:00 it updates
// every managed zone's water balance (the last day's ET0 and rain from the forecast, minus what actually ran,
// less what wind and evaporation took), plans tomorrow, and writes the plan into the one program it manages: the start time
// with the least loss (wind, evaporation) and the shortest wet spell before sunrise in the owner's window, and each zone's minutes. The controller then runs it by itself; if
// the module goes away, the controller keeps the last program it was given.
//
//   GET  /api/smart            settings, each zone's balance, the last plan
//   PUT  /api/smart            {"enabled", "program": "D", "win_from", "win_to", "zones": [{"zone", "on",
//                               "rate_in_hr", "plant", "soil", "sun", "adjust", "deficit_in"}]}  (any subset)
//   POST /api/smart/preview    tomorrow's plan from now, changing nothing
//   POST /api/smart/run        the nightly run, now
//   POST /api/smart/report     {"zone": 3, "looks": "dry" | "fine" | "soggy"}: the owner looked; the zone learns
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <sstream>

#include "api.hpp"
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
}  // namespace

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

// Update the balance to `now` and plan tomorrow. With write = false nothing is kept or sent (the preview).
bool Api::run_smart(int64_t now, bool write, Plan& plan, std::string& err) {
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
  SmartConfig c;
  Rules rules;
  WeatherConfig wc;
  int64_t from;
  std::vector<RunEntry> runs;
  {
    std::lock_guard<std::mutex> g(mu_);
    c = smart_;
    rules = rules_;
    wc = weather_;
    from = smart_from_;
    for (const RunEntry& e : history_) if (e.seconds > 0 && e.t >= from) runs.push_back(e);
  }
  // 1. The balance, from where it was left to now (a day at most: the forecast reaches back 24 hours). Any check
  // brings it up to date, so one after a morning's watering counts that watering.
  bool updated = from > 0 && now - from >= 10 * 60 && smart_advance(now, f, c, from);
  mark("balance");
  // 2. Tomorrow, under the watering rules.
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
  mark("days");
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
  (void)d1, (void)d2, (void)days_to_next;
  std::vector<Plan> ahead = plan_ahead(c, f, wc.lat, wc.lon, days, to_next, rules.no_from, rules.no_to);
  if (ahead.empty()) plan = make_plan(c, f, wc.lat, wc.lon, d1, d2, days_to_next, rules.no_from, rules.no_to);   // its "why not"
  else plan = ahead[0];
  const Plan* next = nullptr;   // the first watering ahead: its times and minutes go in the program
  for (size_t k = 0; k < ahead.size(); k++) {
    if (!ahead[k].water) continue;
    if (!next) next = &ahead[k];
    if (k) plan.ahead.push_back(ahead[k].start);
  }
  mark("plan");
  if (!write) return true;
  {
    Weather24 w1 = sum_weather(f, d1.midnight, d1.midnight + 86400, wc.lat, wc.lon);
    std::lock_guard<std::mutex> g(mu_);
    for (const SmartZone& z : c.zones) smart_use_[z.zone] = w1.et0_in * zone_kc(z, t1.tm_mon + 1, sun_k(z, w1));
  }

  // 3. Into the controller's program.
  std::string action = plan.summary;
  if (plan.ok) {
    Status s = c_.status();
    if (c.program >= int(s.programs.size())) {
      plan.ok = false;
      action = "Couldn't write the plan: programs not read from the controller yet";
    } else {
      Program p = s.programs[size_t(c.program)];
      p.mode = 0;   // custom days; the cycle length stays as read (our ME3 refuses 1, 2026-12-20)
      p.seasonal_pct = 100;
      // Only the days it expects to water: the controller (and the app) then show the real next waterings, not one
      // every day that the evening plan takes back. Weekdays, not dates: 6 days ahead are 6 different weekdays. If the
      // module goes away, the controller repeats that weekly pattern with the last minutes.
      // A check after midnight, before the window ends, leaves this morning's watering as it was.
      struct tm t0;
      time_t tt0 = time_t(now);
      localtime_r(&tt0, &t0);
      bool today = p.days[t0.tm_wday] && t0.tm_hour * 60 + t0.tm_min < c.win_to;
      const Program& was = s.programs[size_t(c.program)];
      for (int i = 0; i < 7; i++) p.days[i] = false;
      p.days[t0.tm_wday] = today;
      // The expected watering days on, with the first one's times and minutes (one set for all its days; each
      // evening's plan refines them). None expected: no day on, the minutes stay, unused.
      for (size_t k = 0; k < ahead.size(); k++) if (ahead[k].water) p.days[wday[k]] = true;
      if (next) {
        for (int i = 0; i < kStarts; i++) p.starts[i] = i < int(next->starts_min.size()) ? next->starts_min[size_t(i)] : kNoStart;
        for (int i = 0; i < kZoneSlots; i++) p.run_s[i] = 0;
        for (const ZonePlan& z : next->zones) if (z.zone >= 1 && z.zone <= kZoneSlots) p.run_s[z.zone - 1] = uint32_t(z.cycle_seconds);
      }
      bool same = was.mode == p.mode && was.seasonal_pct == p.seasonal_pct;
      for (int i = 0; i < 7; i++) same &= was.days[i] == p.days[i];
      for (int i = 0; i < kStarts; i++) same &= was.starts[i] == p.starts[i];
      for (int i = 0; i < kZoneSlots; i++) same &= was.run_s[i] == p.run_s[i];
      auto cmd = std::make_shared<Command>();
      cmd->type = CmdType::WriteProgram;
      cmd->prog = p;
      if (same) {
        // the controller already has it: no write
      } else if (!c_.submit(cmd, 8000)) {
        plan.ok = false;
        action = "Couldn't write the plan to program " + letter(c.program) + ": " + cmd->error;
      }
    }
  }
  {
    std::lock_guard<std::mutex> g(mu_);
    if (updated) {
      for (const SmartZone& z : c.zones)
        for (SmartZone& live : smart_.zones) if (live.zone == z.zone) live.deficit_in = z.deficit_in;
      smart_from_ = now;
    } else if (smart_from_ == 0) {
      smart_from_ = now;   // the first night: the balance starts here
    }
    smart_plan_ = plan;
    smart_plan_at_ = now;
    smart_error_ = plan.ok ? "" : action;
  }
  save_state();
  log("Smart watering", action);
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
      if (e.zone == z.zone && e.t >= a) given += e.seconds / 3600.0 * z.rate_in_hr * (1 - loss_over(f, e.t, e.seconds));
    update_deficit(z, w.et0_in, w.rain_in, given, lt.tm_mon + 1, sun_k(z, w));
  }
  return true;
}

// The owner looked at a zone. Bring the balance up to now, let the zone learn from the look, and keep both.
Response Api::smart_report(const std::string& body) {
  json::Value v;
  if (!json::parse(body, v) || v.type != json::Value::Object) return error(400, "body must be a JSON object");
  const json::Value* zn = v.get("zone");
  const json::Value* lk = v.get("looks");
  if (!zn || !zn->is_int() || !lk || lk->type != json::Value::String || !sane_name(lk->str, {"dry", "fine", "soggy"}))
    return error(400, "{\"zone\": 3, \"looks\": \"dry\" | \"fine\" | \"soggy\"}");
  int zone = int(zn->num);
  int64_t now = clock_ ? clock_() : int64_t(time(nullptr));
  SmartConfig c;
  int64_t from;
  double rate = 0;
  {
    std::lock_guard<std::mutex> g(mu_);
    c = smart_;
    from = smart_from_;
  }
  for (const SmartZone& z : c.zones) if (z.zone == zone && z.on) rate = z.rate_in_hr;
  if (rate <= 0) return error(400, "zone " + std::to_string(zone) + " isn't set up for smart watering");
  Forecast f;
  std::string err;
  if (!fetch_forecast(f, err)) return error(503, err);
  bool advanced = from > 0 && now > from && smart_advance(now, f, c, from);
  // the last watering of this zone, and what it gave
  double hours_since = -1, last_given = 0;
  {
    std::lock_guard<std::mutex> g(mu_);
    for (auto it = history_.rbegin(); it != history_.rend(); ++it)
      if (it->zone == zone && it->seconds > 0) {
        hours_since = (now - it->t - it->seconds) / 3600.0;
        last_given = it->seconds / 3600.0 * rate * (1 - loss_over(f, it->t, it->seconds));
        break;
      }
  }
  std::string what;
  std::string area;
  for (SmartZone& z : c.zones) if (z.zone == zone) what = learn(z, lk->str, hours_since, last_given), z.looks++, area = z.area;
  share_area(c, zone);   // the whole lawn learns, and its other zones' balance follows the look
  if (!area.empty())
    for (SmartZone& z : c.zones)
      if (z.zone != zone && z.area == area) {
        if (lk->str == "dry") z.deficit_in = std::max(z.deficit_in, 0.6 * bucket_in(z));
        if (lk->str == "soggy") z.deficit_in = 0;
      }
  {
    std::lock_guard<std::mutex> g(mu_);
    for (const SmartZone& z : c.zones)
      for (SmartZone& live : smart_.zones)
        if (live.zone == z.zone) {
          if (advanced || z.zone == zone || (!area.empty() && z.area == area)) live.deficit_in = z.deficit_in;
          live.use_k = z.use_k, live.hold_k = z.hold_k, live.looks = z.looks;
        }
    if (advanced) smart_from_ = now;
    if (smart_ask_.zone == zone) smart_ask_ = {};
    for (const SmartZone& z : c.zones)
      if (!area.empty() && z.area == area && smart_ask_.zone == z.zone) smart_ask_ = {};
  }
  save_state();
  std::string name = area;
  if (name.empty()) {
    std::lock_guard<std::mutex> g(mu_);
    auto n = names_.find(zone);
    name = n != names_.end() ? n->second : "Zone " + std::to_string(zone);
  }
  log("Smart watering", name + " looks " + lk->str + ". " + what);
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
    if (!smart_.enabled || !smart_.check_ins || m < 17 * 60 || m >= 19 * 60 || smart_ask_day_ == day) return;
    smart_ask_day_ = day;
    c = smart_;
    for (const RunEntry& e : history_) if (e.seconds > 0 && e.t >= now - 40 * 3600) runs.push_back(e);
  }
  int best = 0;
  double best_score = 1e9;
  std::string reason;
  for (const SmartZone& z : c.zones) {
    if (!z.on || z.rate_in_hr <= 0) continue;
    int gap_days = std::min(3 + 2 * z.looks, 14);
    bool recent = false;   // an area is asked as one: any of its zones asked lately counts
    {
      std::lock_guard<std::mutex> g(mu_);
      for (const SmartZone& o : c.zones) {
        if (o.zone != z.zone && (z.area.empty() || o.area != z.area)) continue;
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
  for (const SmartZone& z : c.zones) if (z.zone == best) name = z.area;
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
      if (!smart_.enabled) extra_queue_.clear();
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
    c = smart_;
    rules = rules_;
  }
  if (!c.enabled) return;
  // 2. New lawns whose time is up: back to the usual watering, full
  std::set<std::string> grown;
  {
    std::lock_guard<std::mutex> g(mu_);
    for (SmartZone& z : smart_.zones)
      if (z.new_until > 0 && now >= z.new_until) z.new_until = 0, z.deficit_in = 0, grown.insert(z.area.empty() ? zone_name(z.zone) : z.area);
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
    else if (c.cool && cool_season(z.plant)) cool.push_back(&z);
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
    for (const SmartZone* z : zs) n.insert(z->area.empty() ? zone_name(z->zone) : z->area);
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
    if (!smart_.enabled) return;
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
  Plan plan;
  std::string err;
  bool ok = run_smart(now, true, plan, err);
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
  if (!ok) log("Smart watering", "Couldn't get the forecast (" + err + "), so the program stays as it is");
}

std::string Api::smart_json(const Plan* preview, int64_t preview_at) {
  Status st = c_.status();   // for zones that another program waters too (they'd get it twice)
  int month;
  {
    time_t tt = time_t(clock_ ? clock_() : int64_t(time(nullptr)));
    struct tm lt;
    localtime_r(&tt, &lt);
    month = lt.tm_mon + 1;
  }
  std::lock_guard<std::mutex> g(mu_);
  const Plan& p = preview ? *preview : smart_plan_;
  int64_t plan_at = preview ? preview_at : smart_plan_at_;
  std::ostringstream o;
  o << "{\"enabled\":" << (smart_.enabled ? "true" : "false") << ",\"program\":" << json::str(letter(smart_.program))
    << ",\"win_from\":" << smart_.win_from << ",\"win_to\":" << smart_.win_to << ",\"check_ins\":" << (smart_.check_ins ? "true" : "false") << ",\"cool\":" << (smart_.cool ? "true" : "false") << ",\"plan_at\":" << kPlanAt << ",\"zones\":[";
  bool first = true;
  for (const SmartZone& z : smart_.zones) {
    o << (first ? "" : ",") << "{\"zone\":" << z.zone << ",\"on\":" << (z.on ? "true" : "false") << ",\"rate_in_hr\":" << num(z.rate_in_hr) << ",\"heads\":" << json::str(z.heads)
      << ",\"plant\":" << json::str(z.plant) << ",\"soil\":" << json::str(z.soil) << ",\"sun\":" << json::str(z.sun) << ",\"sun_from\":" << z.sun_from << ",\"sun_to\":" << z.sun_to << ",\"sun_at\":" << z.sun_at << ",\"new_until\":" << z.new_until
      << ",\"adjust\":" << num(z.adjust) << ",\"deficit_in\":" << num(z.deficit_in) << ",\"bucket_in\":" << num(bucket_in(z))
      << ",\"kc\":" << num(zone_kc(z, month)) << ",\"use_k\":" << num(z.use_k) << ",\"hold_k\":" << num(z.hold_k)
      << ",\"looks\":" << z.looks << ",\"area\":" << json::str(z.area) << "}";
    first = false;
  }
  o << "],\"also_in\":[";
  first = true;
  for (const Program& pr : st.programs) {
    if (pr.index == smart_.program) continue;
    bool starts = false;
    for (int t : pr.starts) starts |= t < kNoStart;
    if (!starts) continue;
    for (const SmartZone& z : smart_.zones)
      if (z.on && z.zone >= 1 && z.zone <= kZoneSlots && pr.run_s[z.zone - 1] > 0) {
        o << (first ? "" : ",") << "{\"zone\":" << z.zone << ",\"program\":" << json::str(letter(pr.index))
          << ",\"seconds\":" << pr.run_s[z.zone - 1] << "}";
        first = false;
      }
  }
  o << "],\"error\":" << json::str(smart_error_) << ",\"trace\":" << json::str(smart_trace_) << ",\"ask\":";
  if (smart_ask_.zone) o << "{\"zone\":" << smart_ask_.zone << ",\"at\":" << smart_ask_.at << ",\"reason\":" << json::str(smart_ask_.reason) << "}";
  else o << "null";
  o << ",\"plan\":";
  if (!plan_at) {
    o << "null}";
    return o.str();
  }
  o << "{\"at\":" << plan_at << ",\"ok\":" << (p.ok ? "true" : "false") << ",\"water\":" << (p.water ? "true" : "false")
    << ",\"deferred\":" << (p.deferred ? "true" : "false") << ",\"start\":" << p.start << ",\"start_min\":" << p.start_min
    << ",\"starts_min\":[";
  for (size_t i = 0; i < p.starts_min.size(); i++) o << (i ? "," : "") << p.starts_min[i];
  o << "],\"ahead\":[";
  for (size_t i = 0; i < p.ahead.size(); i++) o << (i ? "," : "") << p.ahead[i];
  o << "]"
    << ",\"loss\":" << num(p.loss) << ",\"sunrise\":" << p.sunrise << ",\"summary\":" << json::str(p.summary) << ",\"zones\":[";
  first = true;
  for (const ZonePlan& z : p.zones) {
    o << (first ? "" : ",") << "{\"zone\":" << z.zone << ",\"need_in\":" << num(z.need_in) << ",\"seconds\":" << z.seconds
      << ",\"cycle_seconds\":" << z.cycle_seconds
      << ",\"wind_mph\":" << num(z.wind_mph, "%.1f") << ",\"loss\":" << num(z.loss) << ",\"why\":" << json::str(z.why) << "}";
    first = false;
  }
  o << "]}}";
  return o.str();
}

Response Api::smart_route(const std::string& method, const std::vector<std::string>& p, const std::string& body) {
  if (method == "GET" && p.size() == 2) return {200, "application/json", smart_json()};
  int64_t now = clock_ ? clock_() : int64_t(time(nullptr));
  if (method == "POST" && p.size() == 3 && p[2] == "report") return smart_report(body);
  if (method == "POST" && p.size() == 3 && (p[2] == "preview" || p[2] == "run")) {
    Plan plan;
    std::string err;
    if (p[2] == "preview") {
      if (!run_smart(now, false, plan, err)) return error(503, err);
      std::string out = smart_json(&plan, now);
      {
        std::lock_guard<std::mutex> g(mu_);
        smart_trace_ += ", reply built";
        if (crumb_) crumb_(smart_trace_);
      }
      return {200, "application/json", out};
    }
    {
      std::lock_guard<std::mutex> g(mu_);
      if (!smart_.enabled) return error(409, "smart watering is off");
    }
    if (!run_smart(now, true, plan, err)) return error(503, err);
    return {200, "application/json", smart_json()};
  }
  if (method != "PUT" || p.size() != 2) return error(405, "GET or PUT /api/smart, POST /api/smart/preview, /run or /report");

  json::Value v;
  if (!json::parse(body, v) || v.type != json::Value::Object) return error(400, "body must be a JSON object");
  SmartConfig c;
  {
    std::lock_guard<std::mutex> g(mu_);
    c = smart_;
  }
  if (const json::Value* x = v.get("program")) {
    if (x->type != json::Value::String || x->str.size() != 1 || x->str[0] < 'A' || x->str[0] > 'D') return error(400, "program: A to D");
    c.program = x->str[0] - 'A';
  }
  for (auto [k, out] : {std::pair<const char*, int*>{"win_from", &c.win_from}, {"win_to", &c.win_to}})
    if (const json::Value* x = v.get(k)) {
      if (!x->is_int() || x->num < 0 || x->num > 1439) return error(400, "win_from / win_to: minutes after midnight");
      *out = int(x->num);
    }
  if (c.win_from > c.win_to) return error(400, "the window starts before it ends (it can't cross midnight)");
  std::vector<int> shared_from;   // zones whose shared settings this request set: their area takes them
  if (const json::Value* zs = v.get("zones")) {
    if (zs->type != json::Value::Array) return error(400, "zones is a list");
    for (const json::Value& zv : zs->arr) {
      const json::Value* zn = zv.get("zone");
      if (!zn || !zn->is_int() || zn->num < 1 || zn->num > kZoneSlots) return error(400, "each zone needs \"zone\": its number");
      SmartZone* z = nullptr;
      for (SmartZone& e : c.zones) if (e.zone == int(zn->num)) z = &e;
      if (!z) {
        c.zones.push_back({});
        z = &c.zones.back();
        z->zone = int(zn->num);
      }
      if (const json::Value* x = zv.get("on")) {
        if (x->type != json::Value::Bool) return error(400, "on is true or false");
        z->on = x->b;
      }
      if (const json::Value* x = zv.get("rate_in_hr")) {
        if (x->type != json::Value::Number || x->num < 0.05 || x->num > 5) return error(400, "rate_in_hr: 0.05 to 5 inches per hour");
        z->rate_in_hr = x->num;
      }
      if (const json::Value* x = zv.get("area")) {
        bool ok = x->type == json::Value::String && x->str.size() <= 40;
        if (ok) for (unsigned char ch : x->str) ok &= ch >= 0x20 && ch != 0x7f;
        if (!ok) return error(400, "area: a name, up to 40 characters (\"\": on its own)");
        if (x->str != z->area) {   // joining an area: it takes the area's settings, unless this request sets them
          z->area = x->str;
          for (const SmartZone& o : c.zones)
            if (o.zone != z->zone && !o.area.empty() && o.area == z->area) {
              z->plant = o.plant, z->soil = o.soil, z->sun = o.sun, z->adjust = o.adjust, z->use_k = o.use_k, z->hold_k = o.hold_k, z->looks = o.looks;
              break;
            }
        }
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
      if (z->on && z->rate_in_hr <= 0) return error(400, "zone " + std::to_string(z->zone) + " needs its rate (inches per hour) first");
    }
  }
  for (int zn : shared_from) share_area(c, zn);
  if (const json::Value* x = v.get("check_ins")) {
    if (x->type != json::Value::Bool) return error(400, "check_ins is true or false");
    c.check_ins = x->b;
  }
  if (const json::Value* x = v.get("cool")) {
    if (x->type != json::Value::Bool) return error(400, "cool is true or false");
    c.cool = x->b;
  }
  if (const json::Value* x = v.get("enabled")) {
    if (x->type != json::Value::Bool) return error(400, "enabled is true or false");
    c.enabled = x->b;
  }
  if (c.enabled) {
    bool any = false;
    for (const SmartZone& z : c.zones) any |= z.on;
    if (!any) return error(400, "turn on at least one zone (with its rate) first");
    std::lock_guard<std::mutex> g(mu_);
    if (!weather_.configured()) return error(400, "set the location first (weather settings)");
    if (order_.size() > 1)
      for (int i : order_)
        if (i == c.program) return error(400, "program " + letter(c.program) + " runs back to back with others; take it out of the order first");
  }
  {
    std::lock_guard<std::mutex> g(mu_);
    if (c.enabled && !smart_.enabled) smart_day_ = 0;   // turned on: plan tonight
    if (!c.check_ins) smart_ask_ = {};                   // no more questions, and none waiting
    smart_ = c;
  }
  save_state();
  c_.touch();
  return {200, "application/json", smart_json()};
}

// smart \t on \t program \t win_from \t win_to \t balance up to (unix) \t last night (yyyymmdd) \t check-ins \t cool
// szone \t zone \t on \t rate \t plant \t soil \t sun \t adjust \t deficit \t use_k \t hold_k \t looks \t heads \t area \t sun_from \t sun_to \t sun_at \t new_until
std::string Api::smart_line() {   // called with mu_ held
  if (smart_.zones.empty() && !smart_.enabled) return "";
  std::string b = "smart\t" + std::string(smart_.enabled ? "1" : "0") + "\t" + std::to_string(smart_.program) + "\t" +
                  std::to_string(smart_.win_from) + "\t" + std::to_string(smart_.win_to) + "\t" + std::to_string(smart_from_) + "\t" +
                  std::to_string(smart_day_) + "\t" + (smart_.check_ins ? "1" : "0") + "\t" + (smart_.cool ? "1" : "0") + "\n";
  for (const SmartZone& z : smart_.zones)
    b += "szone\t" + std::to_string(z.zone) + "\t" + (z.on ? "1" : "0") + "\t" + num(z.rate_in_hr, "%.3f") + "\t" + z.plant + "\t" + z.soil +
         "\t" + z.sun + "\t" + num(z.adjust) + "\t" + num(z.deficit_in, "%.3f") + "\t" + num(z.use_k, "%.3f") + "\t" +
         num(z.hold_k, "%.3f") + "\t" + std::to_string(z.looks) + "\t" + z.heads + "\t" + z.area + "\t" + std::to_string(z.sun_from) + "\t" + std::to_string(z.sun_to) + "\t" + std::to_string(z.sun_at) + "\t" + std::to_string(z.new_until) + "\n";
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
  if (f[0] == "smart" && f.size() >= 7) {
    smart_.enabled = f[1] == "1";
    smart_.program = std::atoi(f[2].c_str());
    smart_.win_from = std::atoi(f[3].c_str());
    smart_.win_to = std::atoi(f[4].c_str());
    smart_from_ = std::strtoll(f[5].c_str(), nullptr, 10);
    smart_day_ = std::atoi(f[6].c_str());
    if (f.size() >= 8) smart_.check_ins = f[7] != "0";
    if (f.size() >= 9) smart_.cool = f[8] == "1";
  } else if (f[0] == "szone" && f.size() >= 9) {
    SmartZone z;
    z.zone = std::atoi(f[1].c_str());
    z.on = f[2] == "1";
    z.rate_in_hr = std::atof(f[3].c_str());
    z.plant = f[4];
    z.soil = f[5];
    z.sun = f[6];
    z.adjust = std::atof(f[7].c_str());
    z.deficit_in = std::atof(f[8].c_str());
    if (f.size() >= 11) z.use_k = std::atof(f[9].c_str()), z.hold_k = std::atof(f[10].c_str());
    if (f.size() >= 12) z.looks = std::atoi(f[11].c_str());
    if (f.size() >= 13) z.heads = f[12];
    if (f.size() >= 14) z.area = f[13];
    if (f.size() >= 16) z.sun_from = std::atoi(f[14].c_str()), z.sun_to = std::atoi(f[15].c_str());
    if (f.size() >= 17) z.sun_at = std::strtoll(f[16].c_str(), nullptr, 10);
    if (f.size() >= 18) z.new_until = std::strtoll(f[17].c_str(), nullptr, 10);
    if (z.zone >= 1 && z.zone <= kZoneSlots) smart_.zones.push_back(z);
  }
}

}  // namespace rb
