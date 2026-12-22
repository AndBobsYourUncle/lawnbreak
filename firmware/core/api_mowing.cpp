// Mowing on the Api (docs/mowing.md, docs/api.md): each zone group's height and mowing log. GET/PUT /api/mowing,
// POST /api/mowing/mowed and /unmowed. The yard's climate is feeding's (api_feeding.cpp).
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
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

std::string date_json(int ymd) {
  if (!ymd) return "null";
  char b[16];
  snprintf(b, sizeof b, "\"%04d-%02d-%02d\"", ymd / 10000, ymd / 100 % 100, ymd % 100);
  return b;
}

constexpr size_t kLogMax = 40;
constexpr double kHotC = 35;   // a fresh cut on a day over 95 °F adds stress (our line)
}  // namespace

// Whether a smart program waters the group (with mu_ held).
bool Api::group_watered(const std::string& group) const {
  for (const SmartProg& p : sprogs_)
    if (p.on && std::find(p.groups.begin(), p.groups.end(), group) != p.groups.end()) return true;
  return false;
}

std::string Api::mowing_json() {
  int64_t now = clock_ ? clock_() : int64_t(time(nullptr));
  int today = local_ymd(now);
  time_t tt = time_t(now);
  struct tm lt;
  localtime_r(&tt, &lt);
  lt.tm_hour = lt.tm_min = lt.tm_sec = 0, lt.tm_isdst = -1;
  int64_t mid = int64_t(mktime(&lt));
  std::lock_guard<std::mutex> g(mu_);
  bool hot = fc_at_ && now - fc_at_ < 24 * 3600 && day_weather(fc_, mid, mid + 86400, now).max_c >= kHotC;
  std::ostringstream o;
  o << "{\"today\":" << date_json(today) << ",\"hot\":" << (hot ? "true" : "false") << ",\"groups\":[";
  bool first = true;
  for (const std::string& name : group_names()) {
    std::string plant, soil;
    group_ground(name, plant, soil);
    MowSettings s;
    if (auto a = mow_.find(name); a != mow_.end()) s = a->second;
    static const std::vector<Mowed> none;
    auto l = mowed_.find(name);
    const std::vector<Mowed>& log = l != mowed_.end() ? l->second : none;
    MowPlan p = plan_mowing(climate_, plant, group_watered(name), s, log, today);
    o << (first ? "" : ",") << "{\"group\":" << json::str(name) << ",\"lawn\":" << (mow_grass(plant) ? "true" : "false")
      << ",\"ok\":" << (p.ok ? "true" : "false");
    if (!p.why.empty()) o << ",\"why\":" << json::str(p.why);
    if (p.ok)
      o << ",\"own_height\":" << (s.height > 0 ? "true" : "false") << ",\"height\":" << fnum(p.height) << ",\"recommended\":" << fnum(p.recommended)
        << ",\"raised\":" << (p.raised ? "true" : "false") << ",\"low\":" << fnum(p.low) << ",\"top\":" << fnum(p.top)
        << ",\"mow_at\":" << fnum(p.mow_at) << ",\"days\":" << p.days << ",\"state\":" << json::str(p.state)
        << ",\"now_in\":" << (p.now_in > 0 ? fnum(p.now_in) : "null") << ",\"last\":" << date_json(p.last)
        << ",\"from\":" << date_json(p.from) << ",\"to\":" << date_json(p.to) << ",\"pace\":" << fnum(s.k);
    o << ",\"log\":[";
    for (size_t i = 0; i < log.size(); i++)
      o << (i ? "," : "") << "{\"at\":" << log[i].at << ",\"cut\":" << json::str(log[i].cut) << "}";
    o << "]}";
    first = false;
  }
  o << "]}";
  return o.str();
}

Response Api::mowing_route(const std::string& method, const std::vector<std::string>& p, const std::string& body) {
  if (method == "GET" && p.size() == 2) {
    {
      std::lock_guard<std::mutex> g(mu_);
      climate_want_ = true;
    }
    return {200, "application/json", mowing_json()};
  }
  bool put = method == "PUT" && p.size() == 2;
  bool mowed = method == "POST" && p.size() == 3 && p[2] == "mowed", undo = method == "POST" && p.size() == 3 && p[2] == "unmowed";
  if (!put && !mowed && !undo) return error(405, "GET or PUT /api/mowing, POST /api/mowing/mowed or /api/mowing/unmowed");
  json::Value v;
  if (!json::parse(body, v) || v.type != json::Value::Object) return error(400, "a JSON object");
  const json::Value* gv = v.get("group");
  std::string group = gv && gv->type == json::Value::String ? gv->str : "";
  int64_t now = clock_ ? clock_() : int64_t(time(nullptr));
  {
    std::lock_guard<std::mutex> g(mu_);
    if (!group_names().count(group)) return error(400, "group: one of your zone groups");
    if (put) {
      const json::Value* h = v.get("height");
      if (h && h->type != json::Value::Null && (h->type != json::Value::Number || h->num < 0.5 || h->num > 6))
        return error(400, "height: 0.5 to 6 inches, or null for the recommended one");
      const json::Value* from = v.get("from");   // renamed: its mowing moves with it
      if (from && from->type == json::Value::String && from->str != group) {
        if (auto a = mow_.find(from->str); a != mow_.end()) { mow_[group] = a->second; mow_.erase(from->str); }
        if (auto a = mowed_.find(from->str); a != mowed_.end()) { mowed_[group] = a->second; mowed_.erase(from->str); }
      }
      if (h) mow_[group].height = h->type == json::Value::Null ? 0 : h->num;
    } else {
      int64_t at = now;
      if (const json::Value* a = v.get("at")) {
        if (a->type != json::Value::Number || a->num < 0 || a->num > double(now) + 3600) return error(400, "at: unix seconds, not in the future");
        at = int64_t(a->num);
      } else if (undo) return error(400, "at: the mowing to take back");
      std::vector<Mowed>& log = mowed_[group];
      if (undo) {
        auto it = std::find_if(log.begin(), log.end(), [&](const Mowed& m) { return m.at == at; });
        if (it == log.end()) return error(404, "no mowing at that time");
        if (it + 1 == log.end()) mow_[group].k = it->k_before;   // the newest: what it taught goes too
        log.erase(it);
      } else {
        Mowed m;
        m.at = at;
        if (const json::Value* c = v.get("cut")) {
          if (c->type != json::Value::String || (c->str != "tips" && c->str != "third" && c->str != "more")) return error(400, "cut: tips, third or more");
          m.cut = c->str;
        }
        MowSettings& s = mow_[group];
        m.k_before = s.k;
        std::string plant, soil;
        group_ground(group, plant, soil);
        if (!log.empty() && log.back().at < at)
          s.k = learn_mowing(climate_, plant, group_watered(group), s, local_ymd(log.back().at), local_ymd(at), m.cut);
        log.push_back(m);
        std::sort(log.begin(), log.end(), [](const Mowed& a, const Mowed& b) { return a.at < b.at; });
        if (log.size() > kLogMax) log.erase(log.begin(), log.begin() + long(log.size() - kLogMax));
      }
    }
  }
  save_state();
  c_.touch();
  return {200, "application/json", mowing_json()};
}

// gmow \t group \t height \t k
// gmowed \t group \t at \t cut \t k before
std::string Api::mowing_line() {   // with mu_ held
  std::string b;
  for (auto& [g, s] : mow_) b += "gmow\t" + g + "\t" + fnum(s.height) + "\t" + fnum(s.k, "%.3f") + "\n";
  for (auto& [g, log] : mowed_)
    for (const Mowed& m : log) b += "gmowed\t" + g + "\t" + std::to_string(m.at) + "\t" + m.cut + "\t" + fnum(m.k_before, "%.3f") + "\n";
  return b;
}

void Api::mowing_load(const std::string& line) {   // with mu_ held, at start-up
  std::vector<std::string> f;
  std::istringstream in(line);
  for (std::string x; std::getline(in, x, '\t');) f.push_back(x);
  if (f.size() == 4 && f[0] == "gmow") {
    MowSettings s;
    s.height = atof(f[2].c_str()), s.k = std::clamp(atof(f[3].c_str()), 0.4, 3.0);
    mow_[f[1]] = s;
  } else if (f.size() == 5 && f[0] == "gmowed") {
    Mowed m;
    m.at = atoll(f[2].c_str()), m.cut = f[3], m.k_before = std::clamp(atof(f[4].c_str()), 0.4, 3.0);
    mowed_[f[1]].push_back(m);
  }
}

}  // namespace rb
