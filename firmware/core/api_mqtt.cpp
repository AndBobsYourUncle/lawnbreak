// Home Assistant over MQTT (docs/home-assistant.md): settings, the discovery configs that make a Lawnbreak device
// appear in Home Assistant with its entities, the state they all read, and the commands they send. Home Assistant
// gets its own access level (role and zones), like a person with a grant, and shows up as "Home Assistant" in the
// activity log and the history.
#include <algorithm>
#include <ctime>

#include "api.hpp"
#include "auth.hpp"
#include "json.hpp"
#include "jsonv.hpp"

namespace rb {
namespace {
Response err(int code, const std::string& msg) { return {code, "application/json", "{\"ok\":false,\"error\":" + json::str(msg) + "}"}; }
std::string prog_name(int p) { return p == 0 ? "manual" : p >= 1 && p <= 4 ? std::string(1, char('A' + p - 1)) : std::to_string(p); }
int level(const std::string& role) { return role == "manager" ? 2 : role == "operator" ? 1 : 0; }
}  // namespace

Api::MqttConfig Api::mqtt_config() {
  std::lock_guard<std::mutex> g(mu_);
  return mqtt_;
}

std::string Api::mqtt_topic() {
  std::lock_guard<std::mutex> g(mu_);
  return mqtt_.base + "/" + id_;
}

void Api::set_mqtt_state(bool connected, const std::string& error) {
  std::lock_guard<std::mutex> g(mu_);
  mqtt_connected_ = connected;
  mqtt_error_ = error;
}

// GET /api/mqtt: the settings (never the password) and whether it's connected. PUT: change them (owner).
Response Api::mqtt_route(const std::string& method, const std::string& body) {
  auto view = [&] {
    std::lock_guard<std::mutex> g(mu_);
    return "{\"enabled\":" + std::string(mqtt_.enabled ? "true" : "false") + ",\"host\":" + json::str(mqtt_.host) +
           ",\"port\":" + std::to_string(mqtt_.port) + ",\"tls\":" + (mqtt_.tls ? "true" : "false") + ",\"user\":" + json::str(mqtt_.user) +
           ",\"has_password\":" + (mqtt_.pass.empty() ? "false" : "true") + ",\"base\":" + json::str(mqtt_.base) +
           ",\"discovery\":" + json::str(mqtt_.discovery) + ",\"role\":" + json::str(mqtt_.role) + ",\"zones\":[" + zones_csv(mqtt_.zones) +
           "],\"run_minutes\":" + std::to_string(mqtt_.run_minutes) + ",\"connected\":" + (mqtt_connected_ ? "true" : "false") +
           ",\"error\":" + json::str(mqtt_error_) + ",\"topic\":" + json::str(mqtt_.base + "/" + id_) + "}";
  };
  if (method == "GET") return {200, "application/json", view()};
  if (method != "PUT") return err(405, "GET or PUT");
  json::Value v;
  if (!json::parse(body, v) || v.type != json::Value::Object) return err(400, "body must be a JSON object");
  MqttConfig c = mqtt_config();
  auto text = [&](const char* k, std::string& out, size_t max) -> bool {
    const json::Value* x = v.get(k);
    if (!x) return true;
    if (x->type != json::Value::String || x->str.size() > max || x->str.find_first_of("\t\n\r") != std::string::npos) return false;
    out = x->str;
    return true;
  };
  if (!text("host", c.host, 120) || !text("user", c.user, 120) || !text("pass", c.pass, 200) || !text("base", c.base, 60) ||
      !text("discovery", c.discovery, 60) || !text("role", c.role, 10))
    return err(400, "host, user, pass, base, discovery and role are text (no tabs or new lines)");
  if (c.role != "viewer" && c.role != "operator" && c.role != "manager") return err(400, "role: viewer, operator or manager");
  if (c.base.empty() || c.base.find_first_of("+#") != std::string::npos || c.discovery.empty() || c.discovery.find_first_of("+#") != std::string::npos)
    return err(400, "base and discovery are MQTT topic prefixes, without + or #");
  if (const json::Value* x = v.get("port")) {
    if (!x->is_int() || x->num < 1 || x->num > 65535) return err(400, "port: 1-65535");
    c.port = int(x->num);
  }
  if (const json::Value* x = v.get("run_minutes")) {
    if (!x->is_int() || x->num < 1 || x->num > 120) return err(400, "run_minutes: 1-120");
    c.run_minutes = int(x->num);
  }
  if (const json::Value* x = v.get("debug")) {   // diagnostics only: changes nothing else, isn't saved
    if (x->type == json::Value::Bool) mqtt_debug_ = x->b;
    if (v.obj.size() == 1) return {200, "application/json", view()};
  }
  if (const json::Value* x = v.get("tls")) { if (x->type != json::Value::Bool) return err(400, "tls: true or false"); c.tls = x->b; }
  if (const json::Value* x = v.get("enabled")) { if (x->type != json::Value::Bool) return err(400, "enabled: true or false"); c.enabled = x->b; }
  if (const json::Value* x = v.get("zones")) {
    if (x->type != json::Value::String) return err(400, "zones: \"1,2,3\" or \"\" for all");
    c.zones = parse_zones(x->str);
  }
  if (c.enabled && c.host.empty()) return err(400, "set the broker's address (host) first");
  {
    std::lock_guard<std::mutex> g(mu_);
    mqtt_ = c;
    if (!c.enabled) { mqtt_connected_ = false; mqtt_error_.clear(); }
  }
  save_state();
  if (mqtt_changed_) mqtt_changed_();
  return {200, "application/json", view()};
}

// Home Assistant MQTT discovery: one retained config per entity, all on one device.
std::vector<std::pair<std::string, std::string>> Api::mqtt_discovery() {
  MqttConfig c = mqtt_config();
  Status s = c_.status();
  std::string t = c.base + "/" + id_, name = module_name(), uid = "lawnbreak_" + id_;
  for (char& ch : uid) if (ch == '-') ch = '_';
  std::string common = ",\"availability\":[{\"topic\":" + json::str(t + "/status") + "}]" +
                       ",\"device\":{\"identifiers\":[" + json::str(uid) + "],\"name\":" + json::str(name.empty() ? "Lawnbreak" : name) +
                       ",\"manufacturer\":\"Lawnbreak\",\"model\":\"Lawnbreak module (Rain Bird ESP-Me3)\"}}";
  std::vector<std::pair<std::string, std::string>> out;
  auto add = [&](const std::string& component, const std::string& object, const std::string& fields, const std::string& state_topic = "") {
    out.push_back({c.discovery + "/" + component + "/" + uid + "/" + object + "/config",
                   "{\"unique_id\":" + json::str(uid + "_" + object) + ",\"object_id\":" + json::str(uid + "_" + object) + "," + fields +
                       ",\"state_topic\":" + json::str(state_topic.empty() ? t + "/state" : state_topic) + common});
  };
  int lv = level(c.role);
  auto allowed = [&](int z) { return c.zones.empty() || std::find(c.zones.begin(), c.zones.end(), z) != c.zones.end(); };
  // one valve per zone it may see; viewers get read-only sensors instead
  for (int z : s.zones) {
    if (!allowed(z)) continue;
    std::string zn = zone_name(z), obj = "zone_" + std::to_string(z);
    std::string zs = std::to_string(z);
    std::string open_tpl = "{{ 'open' if " + zs + " in value_json.active else 'opening' if " + zs + " in value_json.opening else 'closing' if " + zs +
                           " in value_json.closing else 'closed' }}";
    if (lv >= 1)
      add("valve", obj, "\"name\":" + json::str(zn) + ",\"device_class\":\"water\",\"command_topic\":" + json::str(t + "/zone/" + std::to_string(z) + "/set") +
                            ",\"payload_open\":\"OPEN\",\"payload_close\":\"CLOSE\",\"state_open\":\"open\",\"state_closed\":\"closed\"," +
                            "\"reports_position\":false,\"value_template\":" + json::str(open_tpl) + ",\"icon\":\"mdi:sprinkler-variant\"");
    else
      add("binary_sensor", obj, "\"name\":" + json::str(zn) + ",\"device_class\":\"running\",\"value_template\":" +
                                    json::str("{{ 'ON' if " + std::to_string(z) + " in value_json.active else 'OFF' }}") + ",\"icon\":\"mdi:sprinkler-variant\"");
  }
  add("sensor", "watering", "\"name\":\"Watering\",\"icon\":\"mdi:sprinkler\",\"value_template\":\"{{ value_json.current_name if value_json.current else 'Idle' }}\"");
  add("sensor", "time_left", "\"name\":\"Time left\",\"device_class\":\"duration\",\"unit_of_measurement\":\"s\",\"value_template\":\"{{ value_json.remaining }}\"");
  add("binary_sensor", "dial_auto", "\"name\":\"Dial on AUTO\",\"icon\":\"mdi:knob\",\"value_template\":\"{{ 'ON' if value_json.dial == 'auto' else 'OFF' }}\"");
  // when the programs will next water, with the details as attributes
  add("sensor", "next_watering", "\"name\":\"Next watering\",\"device_class\":\"timestamp\",\"icon\":\"mdi:calendar-clock\","
                                 "\"value_template\":\"{{ value_json.next or None }}\",\"json_attributes_topic\":" + json::str(t + "/state") +
                                 ",\"json_attributes_template\":\"{{ {'program': value_json.next_title, 'ends': value_json.next_end, 'zones': value_json.next_zones} | tojson }}\"");
  // started / finished / skipped / schedule_changed, for automations and the logbook
  add("event", "watering", "\"name\":\"Watering\",\"icon\":\"mdi:sprinkler\",\"event_types\":[\"started\",\"finished\",\"skipped\",\"schedule_changed\"]",
      t + "/event");
  // a water meter, for the Energy dashboard (from each zone's flow rate, set in the app)
  bool any_flow;
  {
    std::lock_guard<std::mutex> g(mu_);
    any_flow = !flow_lpm_.empty();
  }
  if (any_flow)
    add("sensor", "water_used", "\"name\":\"Water used\",\"device_class\":\"water\",\"state_class\":\"total_increasing\",\"unit_of_measurement\":\"L\","
                                "\"value_template\":\"{{ value_json.water_total }}\"");
  // walk-test problems, and when each zone last watered (off by default: turn on the ones you want)
  add("sensor", "problems", "\"name\":\"Zone problems\",\"icon\":\"mdi:alert-circle-outline\",\"value_template\":\"{{ value_json.problems | count }}\","
                            "\"json_attributes_topic\":" + json::str(t + "/state") + ",\"json_attributes_template\":\"{{ {'zones': value_json.problems} | tojson }}\"");
  for (int z : s.zones) {
    if (!allowed(z)) continue;
    add("sensor", "last_" + std::to_string(z), "\"name\":" + json::str(zone_name(z) + " last watered") + ",\"device_class\":\"timestamp\","
                                               "\"enabled_by_default\":false,\"icon\":\"mdi:history\",\"value_template\":" +
                                               json::str("{{ value_json.last['" + std::to_string(z) + "'] or None }}"));
  }
  // what the weather says about today
  add("sensor", "weather", "\"name\":\"Weather skip\",\"icon\":\"mdi:weather-partly-rainy\",\"value_template\":\"{{ value_json.weather or 'Off' }}\"");
  add("binary_sensor", "controller", "\"name\":\"Controller connected\",\"device_class\":\"connectivity\",\"entity_category\":\"diagnostic\","
                                     "\"value_template\":\"{{ 'ON' if value_json.connected else 'OFF' }}\"");
  if (lv >= 1) {
    add("button", "stop", "\"name\":\"Stop watering\",\"icon\":\"mdi:stop-circle\",\"command_topic\":" + json::str(t + "/stop/set"));
    add("number", "rain_delay", "\"name\":\"Rain delay\",\"icon\":\"mdi:weather-rainy\",\"unit_of_measurement\":\"d\",\"min\":0,\"max\":14,\"mode\":\"box\","
                                "\"command_topic\":" + json::str(t + "/rain_delay/set") + ",\"value_template\":\"{{ value_json.rain_delay }}\"");
    add("number", "run_minutes", "\"name\":\"Valve run length\",\"icon\":\"mdi:timer-outline\",\"unit_of_measurement\":\"min\",\"min\":1,\"max\":120,"
                                 "\"mode\":\"box\",\"entity_category\":\"config\",\"command_topic\":" + json::str(t + "/run_minutes/set") +
                                 ",\"value_template\":\"{{ value_json.run_minutes }}\"");
    if (lv >= 2) {   // manager: things that change how it waters, not just watering
      add("switch", "weather_skip", "\"name\":\"Skip for the weather\",\"icon\":\"mdi:weather-pouring\",\"entity_category\":\"config\","
                                    "\"command_topic\":" + json::str(t + "/weather/set") + ",\"value_template\":\"{{ 'ON' if value_json.weather_on else 'OFF' }}\"");
    }
    if (c.zones.empty())   // whole programs only for access to every zone, like a person's grant
      for (const Program& p : s.programs) {
        bool any = false;
        for (int z = 0; z < kZoneSlots; z++) any |= p.run_s[z] > 0;
        if (!any || p.index < 0 || p.index > 3) continue;
        std::string l(1, char('A' + p.index)), title;
        {
          std::lock_guard<std::mutex> g(mu_);
          title = pnames_[p.index].empty() ? "Program " + l : pnames_[p.index];
        }
        add("button", "program_" + l, "\"name\":" + json::str("Run " + title) + ",\"icon\":\"mdi:play-circle\",\"command_topic\":" +
                                      json::str(t + "/program/" + l + "/run"));
        if (lv >= 2)
          add("switch", "pause_" + l, "\"name\":" + json::str("Pause " + title) + ",\"icon\":\"mdi:pause-circle-outline\",\"command_topic\":" +
                                      json::str(t + "/program/" + l + "/pause") + ",\"value_template\":" +
                                      json::str("{{ 'ON' if '" + l + "' in value_json.paused else 'OFF' }}"));
      }
  }
  return out;
}

std::string Api::mqtt_state() {
  Status s = c_.status();
  MqttConfig c = mqtt_config();
  std::string active;
  for (int a : s.active) active += (active.empty() ? "" : ",") + std::to_string(a);
  int cur = 0, left = 0;
  std::string prog;
  if (!s.active.empty() && !s.queue.empty()) { cur = s.queue.front().zone; left = s.queue.front().remaining_s; prog = prog_name(s.queue.front().program); }
  else if (!s.active.empty()) cur = s.active[0];
  int64_t now = clock_ ? clock_() : int64_t(time(nullptr));
  auto iso = [](int64_t t) {   // 2026-11-28T14:35:00+00:00
    time_t tt = time_t(t);
    struct tm g;
    gmtime_r(&tt, &g);
    char b[32];
    strftime(b, sizeof b, "%Y-%m-%dT%H:%M:%S+00:00", &g);
    return std::string(b);
  };
  std::string next = "null", next_title = "null", next_end = "null", next_zones = "[]";
  auto plan = planned_runs(now, 15);
  if (!plan.empty()) {
    next = json::str(iso(plan[0].start));
    next_title = json::str(plan[0].title);
    next_end = json::str(iso(plan[0].end));
    next_zones = "[" + zones_csv(plan[0].zones) + "]";
  }
  // valves Home Assistant asked to open or close that the controller hasn't confirmed yet (for up to 20 s)
  std::string opening, closing;
  {
    std::lock_guard<std::mutex> g(mu_);
    for (auto it = valve_pending_.begin(); it != valve_pending_.end();) {
      bool on = std::find(s.active.begin(), s.active.end(), it->first) != s.active.end();
      if (now - it->second.second > 20 || on == it->second.first) { it = valve_pending_.erase(it); continue; }
      std::string& list = it->second.first ? opening : closing;
      list += (list.empty() ? "" : ",") + std::to_string(it->first);
      ++it;
    }
  }
  std::string problems, last, paused;
  char wt[32];
  bool weather_on;
  std::string weather;
  {
    std::lock_guard<std::mutex> g(mu_);
    for (auto& n : notes_) problems += (problems.empty() ? "" : ",") + std::string("{\"zone\":") + std::to_string(n.first) + ",\"note\":" + json::str(n.second.text) + "}";
    std::map<int, int64_t> lastrun;
    for (auto& e : history_) if (e.zone) lastrun[e.zone] = e.t + e.seconds;
    for (auto& l : lastrun) last += (last.empty() ? "" : ",") + json::str(std::to_string(l.first)) + ":" + json::str(iso(l.second));
    for (int i = 0; i < 4; i++) if (pauses_[i].on) paused += (paused.empty() ? "" : ",") + json::str(std::string(1, char('A' + i)));
    snprintf(wt, sizeof wt, "%.1f", water_total_l_);
    weather_on = weather_.enabled;
    if (weather_.enabled && last_wx_at_) weather = !last_wx_error_.empty() ? "Couldn't check" : last_wx_.skip ? "Skip: " + last_wx_.reason : "Water";
    else if (weather_.enabled) weather = "On";
  }
  return "{\"active\":[" + active + "],\"current\":" + std::to_string(cur) + ",\"current_name\":" + json::str(cur ? zone_name(cur) : "") +
         ",\"remaining\":" + std::to_string(left) + ",\"program\":" + json::str(prog) + ",\"rain_delay\":" + std::to_string(s.rain_delay_days) +
         ",\"dial\":" + json::str(s.dial_auto ? "auto" : "off") + ",\"connected\":" + (s.connected ? "true" : "false") +
         ",\"run_minutes\":" + std::to_string(c.run_minutes) + ",\"opening\":[" + opening + "],\"closing\":[" + closing + "]" +
         ",\"next\":" + next + ",\"next_title\":" + next_title +
         ",\"next_end\":" + next_end + ",\"next_zones\":" + next_zones + ",\"water_total\":" + wt + ",\"problems\":[" + problems +
         "],\"last\":{" + last + "},\"paused\":[" + paused + "],\"weather_on\":" + (weather_on ? "true" : "false") +
         ",\"weather\":" + (weather.empty() ? "null" : json::str(weather)) + "}";
}

bool Api::mqtt_valve_pending(const std::string& topic, const std::string& payload) {
  MqttConfig c = mqtt_config();
  std::string t = c.base + "/" + id_ + "/zone/";
  if (topic.compare(0, t.size(), t) != 0 || (payload != "OPEN" && payload != "CLOSE")) return false;
  int z = std::atoi(topic.c_str() + t.size());
  if (level(c.role) < 1 || (!c.zones.empty() && std::find(c.zones.begin(), c.zones.end(), z) == c.zones.end())) return false;
  std::lock_guard<std::mutex> g(mu_);
  valve_pending_[z] = {payload == "OPEN", clock_ ? clock_() : int64_t(time(nullptr))};
  return true;
}

// A command from Home Assistant: checked against its role and zones, then done like any other, and logged.
void Api::mqtt_command(const std::string& topic, const std::string& payload) {
  MqttConfig c = mqtt_config();
  std::string t = c.base + "/" + id_ + "/";
  if (topic.compare(0, t.size(), t) != 0) return;
  std::string rest = topic.substr(t.size());
  int lv = level(c.role);
  auto zone_ok = [&](int z) { return c.zones.empty() || std::find(c.zones.begin(), c.zones.end(), z) != c.zones.end(); };
  std::string method, path, body;
  int zone = 0;
  if (rest.compare(0, 5, "zone/") == 0 && rest.size() > 9 && rest.compare(rest.size() - 4, 4, "/set") == 0) {
    zone = std::atoi(rest.c_str() + 5);
    if (lv < 1 || !zone_ok(zone)) return log("Home Assistant", "Not allowed to water zone " + std::to_string(zone));
    if (payload == "OPEN") { method = "POST"; path = "/api/zones/" + std::to_string(zone) + "/run"; body = "{\"minutes\":" + std::to_string(c.run_minutes) + "}"; }
    else if (payload == "CLOSE") {
      Status s = c_.status();
      if (std::find(s.active.begin(), s.active.end(), zone) == s.active.end()) return;   // already closed
      method = "POST"; path = "/api/stop";
    } else return;
  } else if (rest == "stop/set") {
    if (lv < 1) return;
    method = "POST"; path = "/api/stop";
  } else if (rest == "rain_delay/set") {
    int d = std::atoi(payload.c_str());
    if (lv < 1 || d < 0 || d > 14) return;
    method = "PUT"; path = "/api/rain-delay"; body = "{\"days\":" + std::to_string(d) + "}";
  } else if (rest.compare(0, 8, "program/") == 0 && rest.size() == 12 && rest.compare(9, 3, "/ru") == 0) {
    if (lv < 1 || !c.zones.empty()) return log("Home Assistant", "Not allowed to run whole programs");
    method = "POST"; path = std::string("/api/programs/") + rest[8] + "/run";
  } else if (rest.compare(0, 8, "program/") == 0 && rest.size() == 15 && rest.compare(9, 6, "/pause") == 0) {
    if (lv < 2 || !c.zones.empty()) return log("Home Assistant", "Not allowed to pause programs");
    method = "POST";
    path = std::string("/api/programs/") + rest[8] + (payload == "ON" ? "/pause" : "/resume");
    body = payload == "ON" ? "{\"note\":\"from Home Assistant\"}" : "";
  } else if (rest == "weather/set") {
    if (lv < 2) return log("Home Assistant", "Not allowed to change weather skip");
    method = "PUT"; path = "/api/weather"; body = payload == "ON" ? "{\"enabled\":true}" : "{\"enabled\":false}";
  } else if (rest == "run_minutes/set") {
    int m = std::atoi(payload.c_str());
    if (lv < 1 || m < 1 || m > 120) return;
    {
      std::lock_guard<std::mutex> g(mu_);
      mqtt_.run_minutes = m;
    }
    save_state();
    c_.touch();
    return;
  } else {
    return;
  }
  std::vector<std::string> parts;
  {
    std::string cur;
    for (char ch : path) { if (ch == '/') { if (!cur.empty()) parts.push_back(cur); cur.clear(); } else cur += ch; }
    if (!cur.empty()) parts.push_back(cur);
  }
  std::string what = describe(method, parts, body);
  // noted before asking the controller, as for the app (Api::handle): the zone can start before the reply
  bool run = path.find("/run") != std::string::npos;
  int64_t now = clock_ ? clock_() : int64_t(time(nullptr)), was_t = 0;
  std::string was_who;
  if (run) {
    std::lock_guard<std::mutex> g(mu_);
    was_t = last_cmd_t_; was_who = last_cmd_who_;
    last_cmd_t_ = now;
    last_cmd_who_ = "Home Assistant";
  }
  Response r = serve(method, path, body);
  if (r.status != 200) {
    if (run) {
      std::lock_guard<std::mutex> g(mu_);
      if (last_cmd_t_ == now) { last_cmd_t_ = was_t; last_cmd_who_ = was_who; }
    }
    return log("Home Assistant", "Couldn't do that: " + r.body.substr(0, 120));
  }
  if (!what.empty()) log("Home Assistant", what);
}

}  // namespace rb
