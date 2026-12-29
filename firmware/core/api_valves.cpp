// Valve boxes on the Api (docs/api.md): where each one is buried, and which zones' valves are in it, so the next
// person can find it under the grass. GET/POST /api/valves, PUT/DELETE /api/valves/{id}.
// The spot is exact, so it's kept apart from the status: it never goes to Home Assistant, and someone whose access is
// limited to some zones only gets those zones' boxes.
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

std::string num(double v, const char* fmt) {
  char b[40];
  snprintf(b, sizeof b, fmt, v);
  return b;
}

bool in_range(const json::Value* v, double max) { return v && v->type == json::Value::Number && std::fabs(v->num) <= max; }
}  // namespace

std::string Api::valves_json(const std::vector<int>& only) {
  std::lock_guard<std::mutex> g(mu_);
  std::ostringstream o;
  o << "{\"valves\":[";
  bool first = true;
  for (const ValveBox& b : valves_) {
    std::string zones;
    for (int z : b.zones)
      if (only.empty() || std::find(only.begin(), only.end(), z) != only.end()) zones += (zones.empty() ? "" : ",") + std::to_string(z);
    if (zones.empty()) continue;
    o << (first ? "" : ",") << "{\"id\":" << b.id << ",\"zones\":[" << zones << "]";
    if (b.placed) o << ",\"lat\":" << num(b.lat, "%.7f") << ",\"lon\":" << num(b.lon, "%.7f");
    if (b.placed && b.accuracy_m > 0) o << ",\"accuracy_m\":" << num(b.accuracy_m, "%.1f");
    o << ",\"note\":" << json::str(b.note) << ",\"at\":" << b.at << "}";
    first = false;
  }
  o << "]}";
  return o.str();
}

// `only`: the zones this person's access covers (empty: all).
Response Api::valves_route(const std::string& method, const std::vector<std::string>& p, const std::string& body, const std::vector<int>& only) {
  if (method == "GET" && p.size() == 2) return {200, "application/json", valves_json(only)};
  bool add = method == "POST" && p.size() == 2, put = method == "PUT" && p.size() == 3, del = method == "DELETE" && p.size() == 3;
  if (!add && !put && !del) return error(405, "GET or POST /api/valves, PUT or DELETE /api/valves/{id}");
  int id = 0;
  if (!add) {
    char* end = nullptr;
    long n = std::strtol(p[2].c_str(), &end, 10);
    if (p[2].empty() || *end || n < 1 || n > 1000000000) return error(404, "no valve box with that id");
    id = int(n);
  }

  ValveBox b;
  if (!del) {
    json::Value v;
    if (!json::parse(body, v) || v.type != json::Value::Object) return error(400, "a JSON object");
    const json::Value* zs = v.get("zones");
    if (!zs || zs->type != json::Value::Array || zs->arr.empty()) return error(400, "zones: the zones whose valves are in this box");
    std::vector<int> have = c_.status().zones;
    for (const json::Value& z : zs->arr) {
      if (!z.is_int() || std::find(have.begin(), have.end(), int(z.num)) == have.end()) return error(400, "zones: only this controller's zones");
      b.zones.push_back(int(z.num));
    }
    std::sort(b.zones.begin(), b.zones.end());
    b.zones.erase(std::unique(b.zones.begin(), b.zones.end()), b.zones.end());
    auto given = [&](const char* k) { const json::Value* x = v.get(k); return x && x->type != json::Value::Null ? x : nullptr; };
    const json::Value *lat = given("lat"), *lon = given("lon"), *acc = given("accuracy_m"), *note = given("note");
    if (lat || lon) {
      if (!in_range(lat, 90) || !in_range(lon, 180)) return error(400, "lat and lon: both, in degrees");
      b.placed = true, b.lat = lat->num, b.lon = lon->num;
    }
    if (acc) {
      if (acc->type != json::Value::Number || acc->num < 0 || acc->num > 10000) return error(400, "accuracy_m: 0 to 10000 metres");
      b.accuracy_m = acc->num;
    }
    if (note) {
      if (note->type != json::Value::String || note->str.size() > 120) return error(400, "note: 120 chars max");
      b.note = note->str;
      for (char& ch : b.note)
        if (ch == '\t' || ch == '\n' || ch == '\r') ch = ' ';   // the store is tab/newline separated
    }
    if (!b.placed && b.note.empty()) return error(400, "a place (lat and lon), a note, or both");
    b.at = clock_ ? clock_() : int64_t(time(nullptr));
  }
  {
    std::lock_guard<std::mutex> g(mu_);
    auto it = std::find_if(valves_.begin(), valves_.end(), [&](const ValveBox& x) { return x.id == id; });
    if (!add && it == valves_.end()) return error(404, "no valve box with that id");
    if (del) {
      valves_.erase(it);
    } else {
      if (add) {
        for (const ValveBox& x : valves_) id = std::max(id, x.id);
        id++;
      }
      b.id = id;
      if (add) valves_.push_back(b); else *it = b;
      // a zone's valve is in one box: it leaves the one it was in, and a box with none left goes
      for (ValveBox& x : valves_)
        if (x.id != id)
          x.zones.erase(std::remove_if(x.zones.begin(), x.zones.end(), [&](int z) { return std::count(b.zones.begin(), b.zones.end(), z) > 0; }), x.zones.end());
      valves_.erase(std::remove_if(valves_.begin(), valves_.end(), [](const ValveBox& x) { return x.zones.empty(); }), valves_.end());
    }
  }
  save_state();
  return {200, "application/json", valves_json(only)};
}

// valve \t id \t zones \t lat \t lon \t accuracy \t at \t note   (lat and lon empty: only a note)
std::string Api::valves_line() {   // with mu_ held
  std::string o;
  for (const ValveBox& b : valves_)
    o += "valve\t" + std::to_string(b.id) + "\t" + zones_csv(b.zones) + "\t" + (b.placed ? num(b.lat, "%.7f") : "") + "\t" +
         (b.placed ? num(b.lon, "%.7f") : "") + "\t" + num(b.accuracy_m, "%.1f") + "\t" + std::to_string(b.at) + "\t" + b.note + "\n";
  return o;
}

void Api::valves_load(const std::string& line) {   // with mu_ held, at start-up
  std::vector<std::string> f;
  size_t a = 0;
  while (f.size() < 7) {
    size_t t = line.find('\t', a);
    if (t == std::string::npos) return;
    f.push_back(line.substr(a, t - a));
    a = t + 1;
  }
  ValveBox b;
  b.id = std::atoi(f[1].c_str());
  b.zones = parse_zones(f[2]);
  b.placed = !f[3].empty() && !f[4].empty();
  b.lat = std::atof(f[3].c_str()), b.lon = std::atof(f[4].c_str());
  b.accuracy_m = std::atof(f[5].c_str());
  b.at = std::atoll(f[6].c_str());
  b.note = line.substr(a);
  if (b.id > 0 && !b.zones.empty()) valves_.push_back(b);
}

}  // namespace rb
