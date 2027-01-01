// Valve boxes on the Api (docs/api.md): where each one is buried, and which zones' valves are in it, so the next
// person can find it under the grass. GET/POST /api/valves, PUT/DELETE /api/valves/{id}, GET/PUT/DELETE /api/valves/{id}/photo.
// The controller's own place goes with them: PUT/DELETE /api/valves/controller.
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

// Metres: a survey is good to a centimetre or two, a phone to a few metres.
std::string metres(double v) { return num(v, v < 1 ? "%.3f" : "%.1f"); }

void one_line(std::string& s) {   // the store is tab/newline separated
  for (char& ch : s)
    if (ch == '\t' || ch == '\n' || ch == '\r') ch = ' ';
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
    if (b.placed && b.accuracy_m > 0) o << ",\"accuracy_m\":" << metres(b.accuracy_m);
    if (b.placed && !b.source.empty()) o << ",\"source\":" << json::str(b.source);
    if (!b.point.empty()) o << ",\"point\":" << json::str(b.point);
    if (b.photo) o << ",\"photo\":" << b.photo;
    o << ",\"note\":" << json::str(b.note) << ",\"at\":" << b.at << "}";
    first = false;
  }
  o << "]";
  if (spot_.placed && only.empty()) {   // not for someone with only some zones
    o << ",\"controller\":{\"lat\":" << num(spot_.lat, "%.7f") << ",\"lon\":" << num(spot_.lon, "%.7f");
    if (spot_.accuracy_m > 0) o << ",\"accuracy_m\":" << metres(spot_.accuracy_m);
    if (!spot_.source.empty()) o << ",\"source\":" << json::str(spot_.source);
    o << ",\"note\":" << json::str(spot_.note) << ",\"at\":" << spot_.at << "}";
  }
  o << "}";
  return o.str();
}

// A place from a request, for a box or the controller: lat and lon, accuracy_m, note and source, each left out or right.
// Empty, or what's wrong.
std::string Api::read_place(const json::Value& v, ValveBox& b) {
  auto given = [&](const char* k) { const json::Value* x = v.get(k); return x && x->type != json::Value::Null ? x : nullptr; };
  const json::Value *lat = given("lat"), *lon = given("lon"), *acc = given("accuracy_m"), *note = given("note"), *source = given("source");
  if (lat || lon) {
    if (!in_range(lat, 90) || !in_range(lon, 180)) return "lat and lon: both, in degrees";
    b.placed = true, b.lat = lat->num, b.lon = lon->num;
  }
  if (acc) {
    if (acc->type != json::Value::Number || acc->num < 0 || acc->num > 10000) return "accuracy_m: 0 to 10000 metres";
    b.accuracy_m = acc->num;
  }
  if (note) {
    if (note->type != json::Value::String || note->str.size() > 120) return "note: 120 chars max";
    one_line(b.note = note->str);
  }
  if (source) {
    if (source->type != json::Value::String || (source->str != "phone" && source->str != "map" && source->str != "survey"))
      return "source: phone, map or survey";
    b.source = source->str;
  }
  return "";
}

// PUT or DELETE /api/valves/controller: where the controller itself is.
Response Api::controller_place(const std::string& method, const std::string& body, const std::vector<int>& only) {
  ValveBox b;
  if (method == "PUT") {
    json::Value v;
    if (!json::parse(body, v) || v.type != json::Value::Object) return error(400, "a JSON object");
    if (std::string e = read_place(v, b); !e.empty()) return error(400, e);
    if (!b.placed) return error(400, "lat and lon: both, in degrees");
    b.at = clock_ ? clock_() : int64_t(time(nullptr));
  } else if (method != "DELETE") {
    return error(405, "PUT or DELETE /api/valves/controller");
  }
  {
    std::lock_guard<std::mutex> g(mu_);
    spot_ = b;
  }
  save_state();
  return {200, "application/json", valves_json(only)};
}

// `only`: the zones this person's access covers (empty: all).
Response Api::valves_route(const std::string& method, const std::vector<std::string>& p, const std::string& body, const std::vector<int>& only) {
  if (method == "GET" && p.size() == 2) return {200, "application/json", valves_json(only)};
  if (p.size() == 3 && p[2] == "controller") return controller_place(method, body, only);
  bool add = method == "POST" && p.size() == 2, put = method == "PUT" && p.size() == 3, del = method == "DELETE" && p.size() == 3;
  bool photo = p.size() == 4 && p[3] == "photo" && (method == "GET" || method == "PUT" || method == "DELETE");
  if (!add && !put && !del && !photo) return error(405, "GET or POST /api/valves, PUT or DELETE /api/valves/{id}, GET, PUT or DELETE /api/valves/{id}/photo");
  int id = 0;
  if (!add) {
    char* end = nullptr;
    long n = std::strtol(p[2].c_str(), &end, 10);
    if (p[2].empty() || *end || n < 1 || n > 1000000000) return error(404, "no valve box with that id");
    id = int(n);
  }
  if (photo) return valve_photo(method, id, body, only);

  ValveBox b;
  bool said_source = false, said_point = false;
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
    if (std::string e = read_place(v, b); !e.empty()) return error(400, e);
    said_source = !b.source.empty();
    const json::Value* point = v.get("point");
    if (point && point->type != json::Value::Null) {
      if (point->type != json::Value::String || point->str.size() > 40) return error(400, "point: 40 chars max");
      one_line(b.point = point->str);
      said_point = true;
    }
    if (!b.placed && b.note.empty()) return error(400, "a place (lat and lon), a note, or both");
    b.at = clock_ ? clock_() : int64_t(time(nullptr));
  }
  std::vector<int> gone;   // boxes that went, for their photos
  {
    std::lock_guard<std::mutex> g(mu_);
    auto it = std::find_if(valves_.begin(), valves_.end(), [&](const ValveBox& x) { return x.id == id; });
    if (!add && it == valves_.end()) return error(404, "no valve box with that id");
    if (del) {
      if (it->photo) gone.push_back(id);
      valves_.erase(it);
    } else {
      if (add) {
        for (const ValveBox& x : valves_) id = std::max(id, x.id);
        id++;
      }
      b.id = id;
      if (put) {   // what an older app doesn't know about stays
        b.photo = it->photo;
        if (!said_point) b.point = it->point;
        if (!said_source && b.placed && it->placed && std::fabs(b.lat - it->lat) < 1e-7 && std::fabs(b.lon - it->lon) < 1e-7) b.source = it->source;
      }
      if (add) valves_.push_back(b); else *it = b;
      // a zone's valve is in one box: it leaves the one it was in, and a box with none left goes
      for (ValveBox& x : valves_)
        if (x.id != id)
          x.zones.erase(std::remove_if(x.zones.begin(), x.zones.end(), [&](int z) { return std::count(b.zones.begin(), b.zones.end(), z) > 0; }), x.zones.end());
      for (const ValveBox& x : valves_)
        if (x.zones.empty() && x.photo) gone.push_back(x.id);
      valves_.erase(std::remove_if(valves_.begin(), valves_.end(), [](const ValveBox& x) { return x.zones.empty(); }), valves_.end());
    }
  }
  save_state();
  for (int g : gone)
    if (photos_.remove) photos_.remove(g);
  return {200, "application/json", valves_json(only)};
}

// The photo itself, as the body: a JPEG or HEIC of up to 40 KB (the app shrinks it).
Response Api::valve_photo(const std::string& method, int id, const std::string& body, const std::vector<int>& only) {
  auto find = [&] {   // with mu_ held
    return std::find_if(valves_.begin(), valves_.end(), [&](const ValveBox& x) { return x.id == id; });
  };
  int64_t had = 0;
  {
    std::lock_guard<std::mutex> g(mu_);
    auto it = find();
    bool theirs = it != valves_.end() && (only.empty() || std::any_of(it->zones.begin(), it->zones.end(), [&](int z) {
      return std::find(only.begin(), only.end(), z) != only.end();
    }));
    if (!theirs) return error(404, "no valve box with that id");
    had = it->photo;
  }
  if (!photos_.load || !photos_.save || !photos_.remove) return error(503, "this module can't keep photos");
  auto heic = [](const std::string& s) { return s.size() > 12 && s.compare(4, 4, "ftyp") == 0; };
  if (method == "GET") {
    std::string image = had ? photos_.load(id) : "";
    if (image.empty()) return error(404, "no photo");
    return {200, heic(image) ? "image/heic" : "image/jpeg", image};
  }
  int64_t at = 0;
  if (method == "PUT") {
    if (body.size() > kMaxPhoto) return error(413, "a photo of up to 40 KB");
    if (!heic(body) && !(body.size() > 3 && body.compare(0, 3, "\xFF\xD8\xFF") == 0)) return error(400, "the body is a JPEG or HEIC photo");
    if (!photos_.save(id, body)) return error(503, "no room left for the photo");
    at = std::max(had + 1, clock_ ? clock_() : int64_t(time(nullptr)));   // always changes, so apps drop the old one
  }
  bool kept = false;
  {
    std::lock_guard<std::mutex> g(mu_);
    if (auto it = find(); it != valves_.end()) it->photo = at, kept = at != 0;
  }
  if (!kept) photos_.remove(id);
  save_state();
  return {200, "application/json", valves_json(only)};
}

// valve \t id \t zones \t lat \t lon \t accuracy \t at \t photo \t note \t source \t point   (lat and lon empty: only a note;
// lines from before source and point end at the note)
std::string Api::valves_line() {   // with mu_ held
  std::string o;
  for (const ValveBox& b : valves_)
    o += "valve\t" + std::to_string(b.id) + "\t" + zones_csv(b.zones) + "\t" + (b.placed ? num(b.lat, "%.7f") : "") + "\t" +
         (b.placed ? num(b.lon, "%.7f") : "") + "\t" + metres(b.accuracy_m) + "\t" + std::to_string(b.at) + "\t" + std::to_string(b.photo) + "\t" + b.note + "\t" + b.source + "\t" + b.point + "\n";
  if (spot_.placed)   // place \t lat \t lon \t accuracy \t at \t source \t note
    o += "place\t" + num(spot_.lat, "%.7f") + "\t" + num(spot_.lon, "%.7f") + "\t" + metres(spot_.accuracy_m) + "\t" + std::to_string(spot_.at) + "\t" + spot_.source + "\t" + spot_.note + "\n";
  return o;
}

void Api::place_load(const std::string& line) {   // with mu_ held, at start-up
  std::vector<std::string> f;
  size_t a = 0;
  for (size_t t; f.size() < 6 && (t = line.find('\t', a)) != std::string::npos; a = t + 1) f.push_back(line.substr(a, t - a));
  if (f.size() < 6) return;
  spot_.placed = true;
  spot_.lat = std::atof(f[1].c_str()), spot_.lon = std::atof(f[2].c_str());
  spot_.accuracy_m = std::atof(f[3].c_str());
  spot_.at = std::atoll(f[4].c_str());
  spot_.source = f[5];
  spot_.note = line.substr(a);
}

void Api::valves_load(const std::string& line) {   // with mu_ held, at start-up
  std::vector<std::string> f;
  size_t a = 0;
  while (f.size() < 8) {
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
  b.photo = std::atoll(f[7].c_str());
  b.note = line.substr(a);
  if (size_t t = b.note.find('\t'); t != std::string::npos) {
    std::string rest = b.note.substr(t + 1);
    b.note.resize(t);
    size_t u = rest.find('\t');
    b.source = rest.substr(0, u);
    if (u != std::string::npos) b.point = rest.substr(u + 1);
  }
  if (b.id > 0 && !b.zones.empty()) valves_.push_back(b);
}

}  // namespace rb
