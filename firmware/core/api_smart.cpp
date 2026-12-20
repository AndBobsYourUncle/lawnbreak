// Smart watering on the module (docs/smart-watering.md, logic in core/smart.cpp). Each night at 20:00 it updates
// every managed zone's water balance (the last day's ET0 and rain from the forecast, minus what actually ran,
// less what the wind took), plans tomorrow, and writes the plan into the one program it manages: the start time
// with the least wind in the owner's window, and each zone's minutes. The controller then runs it by itself; if
// the module goes away, the controller keeps the last program it was given.
//
//   GET  /api/smart            settings, each zone's balance, the last plan
//   PUT  /api/smart            {"enabled", "program": "D", "win_from", "win_to", "zones": [{"zone", "on",
//                               "rate_in_hr", "plant", "soil", "sun", "adjust", "deficit_in"}]}  (any subset)
//   POST /api/smart/preview    tomorrow's plan from now, changing nothing
//   POST /api/smart/run        the nightly run, now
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
  if (fetch_("api.open-meteo.com", open_meteo_path(c), body, err) && parse_open_meteo(body, f)) return true;
  if (err.empty()) err = "Open-Meteo sent something unexpected";
  body.clear();
  if (fetch_("api.met.no", met_no_path(c), body, err2) && parse_met_no(body, f)) return true;
  err += "; MET Norway: " + (err2.empty() ? std::string("sent something unexpected") : err2);
  return false;
}

// Update the balance to `now` and plan tomorrow. With write = false nothing is kept or sent (the preview).
bool Api::run_smart(int64_t now, bool write, Plan& plan, std::string& err) {
  Forecast f;
  if (!fetch_forecast(f, err)) return false;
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
  // 1. The balance, from where it was left to now (a day at most: the forecast reaches back 24 hours).
  bool updated = false;
  if (from > 0 && now - from >= 18 * 3600) {
    int64_t a = std::max(from, now - 24 * 3600);
    Weather24 w = sum_weather(f, a, now, wc.lat);
    if (w.et_known) {
      for (SmartZone& z : c.zones) {
        if (!z.on || z.rate_in_hr <= 0) continue;
        double given = 0;
        for (const RunEntry& e : runs) {
          if (e.zone != z.zone || e.t < a) continue;
          double wind = -1;
          for (size_t i = 0; i < f.t.size(); i++) if (e.t >= f.t[i] && e.t < f.t[i] + 3600) wind = f.wind_kmh[i] / 1.609344;
          given += e.seconds / 3600.0 * z.rate_in_hr * (1 - wind_loss(wind < 0 ? 0 : wind));
        }
        update_deficit(z, w.et0_in, w.rain_in, given);
      }
      updated = true;
    }
  }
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
  plan = make_plan(c, f, wc.lat, wc.lon, d1, d2, days_to_next, rules.no_from, rules.no_to);
  if (!write) return true;

  // 3. Into the controller's program.
  std::string action = plan.summary;
  if (plan.ok) {
    Status s = c_.status();
    if (c.program >= int(s.programs.size())) {
      plan.ok = false;
      action = "Couldn't write the plan: programs not read from the controller yet";
    } else {
      Program p = s.programs[size_t(c.program)];
      p.mode = 0;
      p.cycle_days = 1;
      p.seasonal_pct = 100;
      // The days the rules allow (odd/even can't be said in weekdays: all of them), so that if the module goes
      // away the controller carries on with the last plan on allowed days.
      for (int i = 0; i < 7; i++) p.days[i] = rules.days != "weekdays" || (rules.weekdays >> i & 1);
      if (plan.water) {
        p.days[t1.tm_wday] = true;
        for (int i = 0; i < kStarts; i++) p.starts[i] = i == 0 ? plan.start_min : kNoStart;
        for (int i = 0; i < kZoneSlots; i++) p.run_s[i] = 0;
        for (const ZonePlan& z : plan.zones) if (z.zone >= 1 && z.zone <= kZoneSlots) p.run_s[z.zone - 1] = uint32_t(z.seconds);
      } else {
        p.days[t1.tm_wday] = false;   // keep the last minutes for the fallback; just not tomorrow
      }
      auto cmd = std::make_shared<Command>();
      cmd->type = CmdType::WriteProgram;
      cmd->prog = p;
      if (!c_.submit(cmd, 8000)) {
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
  std::lock_guard<std::mutex> g(mu_);
  const Plan& p = preview ? *preview : smart_plan_;
  int64_t plan_at = preview ? preview_at : smart_plan_at_;
  std::ostringstream o;
  o << "{\"enabled\":" << (smart_.enabled ? "true" : "false") << ",\"program\":" << json::str(letter(smart_.program))
    << ",\"win_from\":" << smart_.win_from << ",\"win_to\":" << smart_.win_to << ",\"plan_at\":" << kPlanAt << ",\"zones\":[";
  bool first = true;
  for (const SmartZone& z : smart_.zones) {
    o << (first ? "" : ",") << "{\"zone\":" << z.zone << ",\"on\":" << (z.on ? "true" : "false") << ",\"rate_in_hr\":" << num(z.rate_in_hr)
      << ",\"plant\":" << json::str(z.plant) << ",\"soil\":" << json::str(z.soil) << ",\"sun\":" << json::str(z.sun)
      << ",\"adjust\":" << num(z.adjust) << ",\"deficit_in\":" << num(z.deficit_in) << ",\"bucket_in\":" << num(bucket_in(z))
      << ",\"kc\":" << num(plant_kc(z.plant) * sun_factor(z.sun) * z.adjust) << "}";
    first = false;
  }
  o << "],\"error\":" << json::str(smart_error_) << ",\"plan\":";
  if (!plan_at) {
    o << "null}";
    return o.str();
  }
  o << "{\"at\":" << plan_at << ",\"ok\":" << (p.ok ? "true" : "false") << ",\"water\":" << (p.water ? "true" : "false")
    << ",\"deferred\":" << (p.deferred ? "true" : "false") << ",\"start\":" << p.start << ",\"start_min\":" << p.start_min
    << ",\"loss\":" << num(p.loss) << ",\"sunrise\":" << p.sunrise << ",\"summary\":" << json::str(p.summary) << ",\"zones\":[";
  first = true;
  for (const ZonePlan& z : p.zones) {
    o << (first ? "" : ",") << "{\"zone\":" << z.zone << ",\"need_in\":" << num(z.need_in) << ",\"seconds\":" << z.seconds
      << ",\"wind_mph\":" << num(z.wind_mph, "%.1f") << ",\"loss\":" << num(z.loss) << ",\"why\":" << json::str(z.why) << "}";
    first = false;
  }
  o << "]}}";
  return o.str();
}

Response Api::smart_route(const std::string& method, const std::vector<std::string>& p, const std::string& body) {
  if (method == "GET" && p.size() == 2) return {200, "application/json", smart_json()};
  int64_t now = clock_ ? clock_() : int64_t(time(nullptr));
  if (method == "POST" && p.size() == 3 && (p[2] == "preview" || p[2] == "run")) {
    Plan plan;
    std::string err;
    if (p[2] == "preview") {
      if (!run_smart(now, false, plan, err)) return error(503, err);
      return {200, "application/json", smart_json(&plan, now)};
    }
    {
      std::lock_guard<std::mutex> g(mu_);
      if (!smart_.enabled) return error(409, "smart watering is off");
    }
    if (!run_smart(now, true, plan, err)) return error(503, err);
    return {200, "application/json", smart_json()};
  }
  if (method != "PUT" || p.size() != 2) return error(405, "GET or PUT /api/smart, POST /api/smart/preview or /api/smart/run");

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
      if (const json::Value* x = zv.get("adjust")) {
        if (x->type != json::Value::Number || x->num < 0.5 || x->num > 1.5) return error(400, "adjust: 0.5 to 1.5");
        z->adjust = x->num;
      }
      if (const json::Value* x = zv.get("deficit_in")) {
        if (x->type != json::Value::Number || x->num < 0 || x->num > 5) return error(400, "deficit_in: 0 to 5");
        z->deficit_in = std::min(x->num, bucket_in(*z));
      }
      if (z->on && z->rate_in_hr <= 0) return error(400, "zone " + std::to_string(z->zone) + " needs its rate (inches per hour) first");
    }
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
    smart_ = c;
  }
  save_state();
  c_.touch();
  return {200, "application/json", smart_json()};
}

// smart \t on \t program \t win_from \t win_to \t balance up to (unix) \t last night (yyyymmdd)
// szone \t zone \t on \t rate \t plant \t soil \t sun \t adjust \t deficit
std::string Api::smart_line() {   // called with mu_ held
  if (smart_.zones.empty() && !smart_.enabled) return "";
  std::string b = "smart\t" + std::string(smart_.enabled ? "1" : "0") + "\t" + std::to_string(smart_.program) + "\t" +
                  std::to_string(smart_.win_from) + "\t" + std::to_string(smart_.win_to) + "\t" + std::to_string(smart_from_) + "\t" +
                  std::to_string(smart_day_) + "\n";
  for (const SmartZone& z : smart_.zones)
    b += "szone\t" + std::to_string(z.zone) + "\t" + (z.on ? "1" : "0") + "\t" + num(z.rate_in_hr, "%.3f") + "\t" + z.plant + "\t" + z.soil +
         "\t" + z.sun + "\t" + num(z.adjust) + "\t" + num(z.deficit_in, "%.3f") + "\n";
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
    if (z.zone >= 1 && z.zone <= kZoneSlots) smart_.zones.push_back(z);
  }
}

}  // namespace rb
