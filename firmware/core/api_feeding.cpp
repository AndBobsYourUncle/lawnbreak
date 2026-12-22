// Feeding on the Api (docs/feeding.md, docs/api.md): each zone group's settings and feedings log, the yard's
// climate (learned once from Open-Meteo's archive), and GET/PUT /api/feeding, POST /api/feeding/fed and /unfed.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <set>
#include <sstream>

#include "api.hpp"
#include "json.hpp"
#include "jsonv.hpp"

namespace rb {

namespace {
Response error(int code, const std::string& msg) { return {code, "application/json", "{\"error\":" + json::str(msg) + "}"}; }

std::string fnum(double v, const char* fmt = "%.2f") {
  char b[32];
  snprintf(b, sizeof b, fmt, v);
  return b;
}

std::string date_str(int ymd) {
  char b[16];
  snprintf(b, sizeof b, "%04d-%02d-%02d", ymd / 10000, ymd / 100 % 100, ymd % 100);
  return b;
}

std::string bag_name(const FeedSettings& s) {
  if (s.bag_n <= 0) return "";
  return fnum(s.bag_n, "%g") + "-" + fnum(s.bag_p, "%g") + "-" + fnum(s.bag_k, "%g");
}

std::vector<std::string> split_tabs(const std::string& line) {
  std::vector<std::string> f;
  size_t a = 0;
  for (;;) {
    size_t b = line.find('\t', a);
    f.push_back(line.substr(a, b == std::string::npos ? std::string::npos : b - a));
    if (b == std::string::npos) break;
    a = b + 1;
  }
  return f;
}

constexpr int64_t kClimateAge = 365LL * 86400;
constexpr size_t kLogMax = 40;
}  // namespace

// A group's plant and soil: its first zone that smart watering knows (with mu_ held).
bool Api::group_ground(const std::string& group, std::string& plant, std::string& soil) const {
  for (const SmartZone& z : smart_.zones) {
    auto g = groups_.find(z.zone);
    if (g != groups_.end() && g->second == group) { plant = z.plant, soil = z.soil; return true; }
  }
  return false;
}

std::set<std::string> Api::group_names() const {
  std::set<std::string> out;
  for (auto& kv : groups_) out.insert(kv.second);
  return out;
}

// Every 30 s on the weather thread: learn the yard's year when it's wanted and not known (or a year old, or the
// location moved). Ten requests of a year each, one after another; a failure waits ten minutes.
void Api::feeding_tick() {
  int64_t now = clock_ ? clock_() : int64_t(time(nullptr));
  double lat, lon;
  int year;
  {
    std::lock_guard<std::mutex> g(mu_);
    if (!fetch_ || !weather_.configured()) return;
    lat = std::round(weather_.lat * 100) / 100, lon = std::round(weather_.lon * 100) / 100;
    bool stale = !climate_.ok() || std::fabs(climate_.lat - lat) > 0.05 || std::fabs(climate_.lon - lon) > 0.05 ||
                 now - climate_.at > kClimateAge;
    if (!stale || (!climate_want_ && feed_.empty() && mow_.empty())) return;
    if (climate_try_ && now - climate_try_ < 600) return;
    climate_try_ = now;
    time_t tt = time_t(now);
    struct tm lt;
    localtime_r(&tt, &lt);
    year = lt.tm_year + 1900;
  }
  ClimateBuild b;
  for (int y = year - 10; y < year; y++) {
    std::string body, err;
    if (!fetch_("archive-api.open-meteo.com", archive_path(lat, lon, y), body, err) || !add_archive_year(body, b)) {
      std::lock_guard<std::mutex> g(mu_);
      climate_error_ = err.empty() ? "couldn't read the weather history" : err;
      return;
    }
  }
  Climate c = finish_climate(b, year - 10, lat, lon, now);
  {
    std::lock_guard<std::mutex> g(mu_);
    if (!c.ok()) { climate_error_ = "the weather history had gaps"; return; }
    climate_ = c;
    climate_error_.clear();
    climate_try_ = 0;
  }
  save_state();
  log("Feeding", "Learned this yard's year from " + std::to_string(year - 10) + " to " + std::to_string(year - 1));
  c_.touch();
}

std::string Api::feeding_json() {
  int64_t now = clock_ ? clock_() : int64_t(time(nullptr));
  time_t tt = time_t(now);
  struct tm lt;
  localtime_r(&tt, &lt);
  int today = (lt.tm_year + 1900) * 10000 + (lt.tm_mon + 1) * 100 + lt.tm_mday;
  std::lock_guard<std::mutex> g(mu_);
  std::ostringstream o;
  bool loading = !climate_.ok() && weather_.configured() && climate_error_.empty();
  o << "{\"today\":" << json::str(date_str(today)) << ",\"climate\":{\"ok\":" << (climate_.ok() ? "true" : "false")
    << ",\"loading\":" << (loading ? "true" : "false") << ",\"located\":" << (weather_.configured() ? "true" : "false");
  if (climate_.ok()) {
    o << ",\"years\":" << climate_.years << ",\"from\":" << climate_.from_year << ",\"month_c\":[";
    for (int m = 0; m < 12; m++) o << (m ? "," : "") << fnum(climate_.month_c[m], "%.1f");
    o << "],\"first_frost\":" << climate_.first_frost << ",\"last_frost\":" << climate_.last_frost;
  }
  if (!climate_error_.empty()) o << ",\"error\":" << json::str(climate_error_);
  o << "},\"groups\":[";
  bool first = true;
  for (const std::string& name : group_names()) {
    std::string plant, soil;
    group_ground(name, plant, soil);
    FeedSettings s;
    auto fs = feed_.find(name);
    if (fs != feed_.end()) s = fs->second;
    static const std::vector<Fed> none;
    auto fl = fed_.find(name);
    const std::vector<Fed>& log = fl != fed_.end() ? fl->second : none;
    FeedPlan p = plan_feeding(climate_, plant, soil, s, log, today, now);
    o << (first ? "" : ",") << "{\"group\":" << json::str(name) << ",\"plant\":" << json::str(plant) << ",\"soil\":" << json::str(soil)
      << ",\"lawn\":" << (species(plant) ? "true" : "false") << ",\"warm\":" << (p.warm ? "true" : "false")
      << ",\"settings\":{\"area_sqft\":" << s.area_sqft << ",\"clippings\":" << (s.clippings ? "true" : "false")
      << ",\"budget\":" << s.budget << ",\"bag\":";
    if (s.bag_n > 0)
      o << "{\"n\":" << fnum(s.bag_n, "%g") << ",\"p\":" << fnum(s.bag_p, "%g") << ",\"k\":" << fnum(s.bag_k, "%g")
        << ",\"slow\":" << (s.bag_slow >= 0 ? std::to_string(s.bag_slow) : "null") << "}";
    else o << "null";
    o << "},\"ok\":" << (p.ok ? "true" : "false");
    if (!p.why.empty()) o << ",\"why\":" << json::str(p.why);
    if (p.ok) {
      o << ",\"gp\":[";
      for (int m = 0; m < 12; m++) o << (m ? "," : "") << fnum(p.gp[m], "%.3f");
      o << "],\"year_n\":" << fnum(p.year_n) << ",\"dose_cap\":" << fnum(p.dose_cap) << ",\"resting\":" << (p.resting ? "true" : "false")
        << ",\"given_this_year\":" << fnum(p.given_this_year) << ",\"plan\":[";
      for (size_t i = 0; i < p.plan.size(); i++) {
        const Feeding& f = p.plan[i];
        o << (i ? "," : "") << "{\"date\":" << json::str(date_str(f.date)) << ",\"n\":" << fnum(f.n) << ",\"lb\":" << fnum(f.lb, "%.1f")
          << ",\"done\":" << (f.done ? "true" : "false") << "}";
      }
      o << "],\"next\":" << p.next;
    }
    o << ",\"log\":[";
    for (size_t i = 0; i < log.size(); i++)
      o << (i ? "," : "") << "{\"at\":" << log[i].at << ",\"n\":" << fnum(log[i].n) << ",\"lb\":" << fnum(log[i].lb, "%.1f")
        << ",\"what\":" << json::str(log[i].what) << "}";
    o << "]}";
    first = false;
  }
  o << "]}";
  return o.str();
}

Response Api::feeding_route(const std::string& method, const std::vector<std::string>& p, const std::string& body) {
  if (method == "GET" && p.size() == 2) {
    {
      std::lock_guard<std::mutex> g(mu_);
      climate_want_ = true;
    }
    return {200, "application/json", feeding_json()};
  }
  json::Value v;
  if (method != "GET" && (!json::parse(body, v) || v.type != json::Value::Object)) return error(400, "a JSON object");
  const json::Value* gv = v.get("group");
  std::string group = gv && gv->type == json::Value::String ? gv->str : "";
  auto number = [&](const json::Value* o, const char* k, double lo, double hi, double& out) -> int {   // 1 set, 0 absent, -1 bad
    const json::Value* x = o ? o->get(k) : nullptr;
    if (!x || x->type == json::Value::Null) return 0;
    if (x->type != json::Value::Number || x->num < lo || x->num > hi) return -1;
    out = x->num;
    return 1;
  };
  if (method == "PUT" && p.size() == 2) {
    {
      std::lock_guard<std::mutex> g(mu_);
      if (!group_names().count(group)) return error(400, "group: one of your zone groups");
      const json::Value* from = v.get("from");   // renamed: its feeding moves with it
      if (from && from->type == json::Value::String && from->str != group) {
        auto a = feed_.find(from->str);
        if (a != feed_.end()) { feed_[group] = a->second; feed_.erase(a); }
        auto b = fed_.find(from->str);
        if (b != fed_.end()) { fed_[group] = b->second; fed_.erase(b); }
      }
      FeedSettings s = feed_.count(group) ? feed_[group] : FeedSettings();
      double x = 0;
      int r = number(&v, "area_sqft", 0, 1000000, x);
      if (r < 0) return error(400, "area_sqft: 0 to 1,000,000");
      if (r > 0) s.area_sqft = int(std::lround(x));
      const json::Value* c = v.get("clippings");
      if (c && c->type == json::Value::Bool) s.clippings = c->b;
      if ((r = number(&v, "budget", -1, 1, x)) < 0) return error(400, "budget: -1, 0 or 1");
      if (r > 0) s.budget = int(std::lround(x));
      const json::Value* bag = v.get("bag");
      if (bag && bag->type == json::Value::Null) s.bag_n = s.bag_p = s.bag_k = 0, s.bag_slow = -1;
      else if (bag && bag->type == json::Value::Object) {
        double n = 0, ph = 0, k = 0, slow = -1;
        if (number(bag, "n", 1, 100, n) != 1 || number(bag, "p", 0, 100, ph) < 0 || number(bag, "k", 0, 100, k) < 0 ||
            number(bag, "slow", 0, 100, slow) < 0 || n + ph + k > 100)
          return error(400, "bag: {n, p, k} as on the label (n at least 1), and slow (% slow-release) or null");
        s.bag_n = n, s.bag_p = ph, s.bag_k = k, s.bag_slow = slow < 0 ? -1 : int(std::lround(slow));
      }
      feed_[group] = s;
    }
    save_state();
    c_.touch();
    return {200, "application/json", feeding_json()};
  }
  if (method == "POST" && p.size() == 3 && (p[2] == "fed" || p[2] == "unfed")) {
    int64_t now = clock_ ? clock_() : int64_t(time(nullptr));
    {
      std::lock_guard<std::mutex> g(mu_);
      if (!group_names().count(group)) return error(400, "group: one of your zone groups");
      std::vector<Fed>& log = fed_[group];
      double at = double(now);
      if (number(&v, "at", 0, 4e9, at) < 0) return error(400, "at: unix seconds");
      if (p[2] == "unfed") {
        size_t n = log.size();
        log.erase(std::remove_if(log.begin(), log.end(), [&](const Fed& f) { return f.at == int64_t(at); }), log.end());
        if (log.size() == n) return error(404, "no feeding at that time");
      } else {
        if (int64_t(at) > now + 3600) return error(400, "that's in the future");
        FeedSettings s = feed_.count(group) ? feed_[group] : FeedSettings();
        Fed f;
        f.at = int64_t(at);
        const json::Value* w = v.get("what");
        f.what = w && w->type == json::Value::String ? w->str.substr(0, 24) : bag_name(s);
        double lb = 0, n = -1;
        if (number(&v, "lb", 0, 10000, lb) < 0 || number(&v, "n", 0, 5, n) < 0) return error(400, "lb: pounds weighed out; n: lb N per 1,000 sq ft");
        f.lb = lb;
        if (f.what == "iron") f.n = 0;
        else if (n >= 0) f.n = n;
        else if (lb > 0 && s.bag_n > 0 && s.area_sqft > 0) f.n = lb * s.bag_n / 100 / (s.area_sqft / 1000.0);
        else {   // the planned dose
          std::string plant, soil;
          group_ground(group, plant, soil);
          time_t tt = time_t(now);
          struct tm lt;
          localtime_r(&tt, &lt);
          FeedPlan fp = plan_feeding(climate_, plant, soil, s, log, (lt.tm_year + 1900) * 10000 + (lt.tm_mon + 1) * 100 + lt.tm_mday, now);
          f.n = fp.ok && fp.next >= 0 ? fp.plan[size_t(fp.next)].n : fp.ok ? fp.dose_cap : 0.5;
        }
        f.n = std::round(f.n * 100) / 100;
        log.push_back(f);
        std::sort(log.begin(), log.end(), [](const Fed& a, const Fed& b) { return a.at < b.at; });
        if (log.size() > kLogMax) log.erase(log.begin(), log.begin() + long(log.size() - kLogMax));
      }
    }
    save_state();
    c_.touch();
    return {200, "application/json", feeding_json()};
  }
  return error(405, "GET or PUT /api/feeding, POST /api/feeding/fed or /api/feeding/unfed");
}

// climate \t years \t from \t at \t lat \t lon \t 12 monthly means \t first frost \t last frost
// gfeed \t group \t area \t clippings \t budget \t n \t p \t k \t slow
// gfed \t group \t at \t n \t lb \t what
std::string Api::feeding_line() {   // with mu_ held
  std::string b;
  if (climate_.ok()) {
    b += "climate\t" + std::to_string(climate_.years) + "\t" + std::to_string(climate_.from_year) + "\t" + std::to_string(climate_.at) +
         "\t" + fnum(climate_.lat) + "\t" + fnum(climate_.lon);
    for (double t : climate_.month_c) b += "\t" + fnum(t, "%.2f");
    b += "\t" + std::to_string(climate_.first_frost) + "\t" + std::to_string(climate_.last_frost) + "\n";
  }
  for (auto& [g, s] : feed_)
    b += "gfeed\t" + g + "\t" + std::to_string(s.area_sqft) + "\t" + (s.clippings ? "1" : "0") + "\t" + std::to_string(s.budget) + "\t" +
         fnum(s.bag_n, "%g") + "\t" + fnum(s.bag_p, "%g") + "\t" + fnum(s.bag_k, "%g") + "\t" + std::to_string(s.bag_slow) + "\n";
  for (auto& [g, log] : fed_)
    for (const Fed& f : log)
      b += "gfed\t" + g + "\t" + std::to_string(f.at) + "\t" + fnum(f.n) + "\t" + fnum(f.lb, "%.1f") + "\t" + f.what + "\n";
  return b;
}

void Api::feeding_load(const std::string& line) {   // with mu_ held, at start-up
  std::vector<std::string> f = split_tabs(line);
  if (f[0] == "climate" && f.size() == 20) {
    Climate c;
    c.years = atoi(f[1].c_str()), c.from_year = atoi(f[2].c_str()), c.at = atoll(f[3].c_str());
    c.lat = atof(f[4].c_str()), c.lon = atof(f[5].c_str());
    for (int m = 0; m < 12; m++) c.month_c[m] = atof(f[size_t(6 + m)].c_str());
    c.first_frost = atoi(f[18].c_str()), c.last_frost = atoi(f[19].c_str());
    climate_ = c;
  } else if (f[0] == "gfeed" && f.size() == 9) {
    FeedSettings s;
    s.area_sqft = atoi(f[2].c_str()), s.clippings = f[3] == "1", s.budget = atoi(f[4].c_str());
    s.bag_n = atof(f[5].c_str()), s.bag_p = atof(f[6].c_str()), s.bag_k = atof(f[7].c_str()), s.bag_slow = atoi(f[8].c_str());
    feed_[f[1]] = s;
  } else if (f[0] == "gfed" && f.size() == 6) {
    Fed d;
    d.at = atoll(f[2].c_str()), d.n = atof(f[3].c_str()), d.lb = atof(f[4].c_str()), d.what = f[5];
    fed_[f[1]].push_back(d);
  }
}

}  // namespace rb
