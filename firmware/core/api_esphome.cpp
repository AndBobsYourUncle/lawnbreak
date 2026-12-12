// Home Assistant through the ESPHome native API (docs/home-assistant.md): the settings (on or off, and the key), and
// what Home Assistant sees. The entities are the MQTT discovery's (core/api_mqtt.cpp), read back into ESPHome's
// messages, so the two always offer the same things under the same access; commands go through the same
// Api::mqtt_command, so they're checked and logged the same way ("Home Assistant" in the activity log).
#include <thread>

#include "api.hpp"
#include "crypto.hpp"
#include "esphome.hpp"
#include "json.hpp"
#include "jsonv.hpp"

namespace rb {
namespace {
int level(const std::string& role) { return role == "manager" ? 2 : role == "operator" ? 1 : 0; }
Response err(int code, const std::string& msg) { return {code, "application/json", "{\"ok\":false,\"error\":" + json::str(msg) + "}"}; }

struct Ent {
  std::string component, object;
  json::Value cfg;
};
// Sensors whose MQTT value is text rather than a number: ESPHome text sensors.
bool texty(const std::string& object) {
  return object == "watering" || object == "next_watering" || object == "weather" || object.compare(0, 5, "last_") == 0;
}
std::string sval(const json::Value& v, const char* k) {
  const json::Value* x = v.get(k);
  return x && x->type == json::Value::String ? x->str : "";
}
double nval(const json::Value& v, const char* k, double dflt = 0) {
  const json::Value* x = v.get(k);
  return x && x->type == json::Value::Number ? x->num : dflt;
}
bool in_list(const json::Value& state, const char* k, const std::string& item, bool number) {
  const json::Value* a = state.get(k);
  if (!a || a->type != json::Value::Array) return false;
  for (auto& x : a->arr)
    if (number ? x.type == json::Value::Number && std::to_string(long(x.num)) == item : x.type == json::Value::String && x.str == item) return true;
  return false;
}
}  // namespace

Api::EsphomeConfig Api::esphome_config() {
  std::lock_guard<std::mutex> g(mu_);
  return esphome_;
}

void Api::set_esphome_clients(int n) {
  std::lock_guard<std::mutex> g(mu_);
  esphome_clients_ = n;
}

std::string Api::friendly_name() {
  std::string n = module_name();
  return n.empty() ? "Lawnbreak" : n;
}

// GET /api/esphome (owner): on or off, the key, and how many Home Assistants are connected. PUT {"enabled": bool}
// or {"new_key": true} (the old key stops working; connected Home Assistants are dropped).
Response Api::esphome_route(const std::string& method, const std::string& body) {
  auto view = [&] {
    std::lock_guard<std::mutex> g(mu_);
    return "{\"enabled\":" + std::string(esphome_.enabled ? "true" : "false") + ",\"key\":" + json::str(base64(esphome_.key)) +
           ",\"port\":6053,\"connected\":" + std::to_string(esphome_clients_) + ",\"role\":" + json::str(mqtt_.role) + ",\"zones\":[" +
           zones_csv(mqtt_.zones) + "],\"run_minutes\":" + std::to_string(mqtt_.run_minutes) + "}";
  };
  if (method == "GET") return {200, "application/json", view()};
  if (method != "PUT") return err(405, "GET or PUT");
  json::Value v;
  if (!json::parse(body, v) || v.type != json::Value::Object) return err(400, "body must be a JSON object");
  EsphomeConfig e = esphome_config();
  MqttConfig c = mqtt_config();
  if (const json::Value* x = v.get("enabled")) { if (x->type != json::Value::Bool) return err(400, "enabled: true or false"); e.enabled = x->b; }
  if (const json::Value* x = v.get("new_key")) {
    if (x->type != json::Value::Bool) return err(400, "new_key: true");
    if (x->b) e.key = random_bytes(32);
  }
  // what Home Assistant may do: shared with the MQTT settings
  if (const json::Value* x = v.get("role")) {
    if (x->type != json::Value::String || (x->str != "viewer" && x->str != "operator" && x->str != "manager")) return err(400, "role: viewer, operator or manager");
    c.role = x->str;
  }
  if (const json::Value* x = v.get("zones")) {
    if (x->type != json::Value::String) return err(400, "zones: \"1,2,3\" or \"\" for all");
    c.zones = parse_zones(x->str);
  }
  if (const json::Value* x = v.get("run_minutes")) {
    if (!x->is_int() || x->num < 1 || x->num > 120) return err(400, "run_minutes: 1-120");
    c.run_minutes = int(x->num);
  }
  {
    std::lock_guard<std::mutex> g(mu_);
    esphome_ = e;
    mqtt_ = c;
  }
  save_state();
  if (esphome_changed_) esphome_changed_();
  if (mqtt_changed_) mqtt_changed_();
  return {200, "application/json", view()};
}

namespace {
std::vector<Ent> entities(const std::vector<std::pair<std::string, std::string>>& discovery) {
  std::vector<Ent> out;
  for (auto& d : discovery) {   // <prefix>/<component>/<device>/<object>/config
    std::vector<std::string> p;
    size_t a = 0;
    for (;;) { size_t b = d.first.find('/', a); p.push_back(d.first.substr(a, b == std::string::npos ? b : b - a)); if (b == std::string::npos) break; a = b + 1; }
    if (p.size() < 4) continue;
    Ent e;
    e.component = p[p.size() - 4];
    e.object = p[p.size() - 2];
    if (!json::parse(d.second, e.cfg)) continue;
    out.push_back(std::move(e));
  }
  return out;
}
}  // namespace

std::vector<std::pair<uint16_t, std::string>> Api::esphome_list() {
  using namespace esphome;
  std::vector<std::pair<uint16_t, std::string>> out;
  for (auto& e : entities(mqtt_discovery())) {
    Pb m;
    m.str(1, e.object);
    m.fixed32(2, key_for(e.component + "/" + e.object));
    m.str(3, sval(e.cfg, "name"));
    std::string icon = sval(e.cfg, "icon"), dc = sval(e.cfg, "device_class"), unit = sval(e.cfg, "unit_of_measurement");
    std::string cat_s = sval(e.cfg, "entity_category");
    int cat = cat_s == "config" ? 1 : cat_s == "diagnostic" ? 2 : 0;
    const json::Value* en = e.cfg.get("enabled_by_default");
    bool disabled = en && en->type == json::Value::Bool && !en->b;
    if (e.component == "valve") {
      m.str(5, icon); m.boolean(6, disabled); m.varint(7, uint64_t(cat)); m.str(8, dc);
      out.push_back({ListEntitiesValveResponse, m.out});
    } else if (e.component == "binary_sensor") {
      m.str(5, dc); m.boolean(7, disabled); m.str(8, icon); m.varint(9, uint64_t(cat));
      out.push_back({ListEntitiesBinarySensorResponse, m.out});
    } else if (e.component == "sensor" && texty(e.object)) {
      m.str(5, icon); m.boolean(6, disabled); m.varint(7, uint64_t(cat)); m.str(8, dc);
      out.push_back({ListEntitiesTextSensorResponse, m.out});
    } else if (e.component == "sensor") {
      std::string sc = sval(e.cfg, "state_class");
      m.str(5, icon); m.str(6, unit);
      m.varint(7, uint64_t(e.object == "water_used" ? 1 : 0));   // decimals
      m.str(9, dc);
      m.varint(10, uint64_t(sc == "total_increasing" ? 2 : sc == "measurement" ? 1 : 0));
      m.boolean(12, disabled); m.varint(13, uint64_t(cat));
      out.push_back({ListEntitiesSensorResponse, m.out});
    } else if (e.component == "switch") {
      m.str(5, icon); m.boolean(7, disabled); m.varint(8, uint64_t(cat)); m.str(9, dc);
      out.push_back({ListEntitiesSwitchResponse, m.out});
    } else if (e.component == "button") {
      m.str(5, icon); m.boolean(6, disabled); m.varint(7, uint64_t(cat)); m.str(8, dc);
      out.push_back({ListEntitiesButtonResponse, m.out});
    } else if (e.component == "number") {
      m.str(5, icon); m.flt(6, float(nval(e.cfg, "min"))); m.flt(7, float(nval(e.cfg, "max", 100))); m.flt(8, 1);
      m.boolean(9, disabled); m.varint(10, uint64_t(cat)); m.str(11, unit);
      m.varint(12, uint64_t(sval(e.cfg, "mode") == "box" ? 1 : sval(e.cfg, "mode") == "slider" ? 2 : 0));
      m.str(13, dc);
      out.push_back({ListEntitiesNumberResponse, m.out});
    } else if (e.component == "event") {
      m.str(5, icon); m.boolean(6, disabled); m.varint(7, uint64_t(cat)); m.str(8, dc);
      if (const json::Value* t = e.cfg.get("event_types"))
        for (auto& x : t->arr) if (x.type == json::Value::String) m.str(9, x.str);
      out.push_back({ListEntitiesEventResponse, m.out});
    }
  }
  if (updater_ && download_ && level(mqtt_config().role) >= 1) {   // updates from published releases (core/api_release.cpp)
    Pb m;
    m.str(1, "firmware");
    m.fixed32(2, key_for("update/firmware"));
    m.str(3, "Firmware");
    m.varint(7, 1);   // config
    m.str(8, "firmware");
    out.push_back({ListEntitiesUpdateResponse, m.out});
  }
  return out;
}

std::map<uint32_t, std::pair<uint16_t, std::string>> Api::esphome_states() {
  using namespace esphome;
  std::map<uint32_t, std::pair<uint16_t, std::string>> out;
  json::Value st;
  if (!json::parse(mqtt_state(), st)) return out;
  for (auto& e : entities(mqtt_discovery())) {
    uint32_t key = key_for(e.component + "/" + e.object);
    Pb m;
    m.fixed32(1, key);
    const std::string& o = e.object;
    if (e.component == "valve" && o.compare(0, 5, "zone_") == 0) {
      std::string z = o.substr(5);
      bool on = in_list(st, "active", z, true);
      m.flt(2, on ? 1.0f : 0.0f);
      m.varint(3, uint64_t(in_list(st, "opening", z, true) ? 1 : in_list(st, "closing", z, true) ? 2 : 0));
      out[key] = {ValveStateResponse, m.out};
    } else if (e.component == "binary_sensor") {
      bool on = o == "dial_auto" ? sval(st, "dial") == "auto"
                : o == "controller" ? st.get("connected") && st.get("connected")->b
                : o.compare(0, 5, "zone_") == 0 && in_list(st, "active", o.substr(5), true);
      m.boolean(2, on);
      out[key] = {BinarySensorStateResponse, m.out};
    } else if (e.component == "sensor" && texty(o)) {
      std::string text;
      bool missing = false;
      if (o == "watering") text = nval(st, "current") ? sval(st, "current_name") : "Idle";
      else if (o == "weather") text = sval(st, "weather").empty() ? "Off" : sval(st, "weather");
      else if (o == "next_watering") { text = sval(st, "next"); missing = text.empty(); }
      else if (const json::Value* last = st.get("last")) { text = sval(*last, o.substr(5).c_str()); missing = text.empty(); }
      else missing = true;
      m.str(2, text);
      m.boolean(3, missing);
      out[key] = {TextSensorStateResponse, m.out};
    } else if (e.component == "sensor") {
      double v = o == "time_left" ? nval(st, "remaining") : o == "water_used" ? nval(st, "water_total")
                 : o == "problems" && st.get("problems") ? double(st.get("problems")->arr.size()) : 0;
      m.flt(2, float(v));
      out[key] = {SensorStateResponse, m.out};
    } else if (e.component == "number") {
      m.flt(2, float(nval(st, o == "rain_delay" ? "rain_delay" : "run_minutes")));
      out[key] = {NumberStateResponse, m.out};
    } else if (e.component == "switch") {
      bool on = o == "weather_skip" ? st.get("weather_on") && st.get("weather_on")->b
                : o.compare(0, 6, "pause_") == 0 && in_list(st, "paused", o.substr(6), false);
      m.boolean(2, on);
      out[key] = {SwitchStateResponse, m.out};
    }
  }
  if (updater_ && download_ && level(mqtt_config().role) >= 1) {
    Release r = latest_release();
    Pb m;
    m.fixed32(1, key_for("update/firmware"));
    m.boolean(3, update_busy_);
    m.str(6, version_);
    m.str(7, update_available() ? r.version : version_);   // an older or equal release isn't an update
    m.str(8, "Lawnbreak module");
    m.str(9, r.notes.substr(0, 250));
    m.str(10, r.page);
    out[key_for("update/firmware")] = {UpdateStateResponse, m.out};
  }
  return out;
}

void Api::esphome_command(uint16_t type, const std::string& pb, const std::function<void()>& pending) {
  using namespace esphome;
  std::vector<PbField> f;
  if (!pb_parse(pb, f)) return;
  const PbField* k = pb_get(f, 1);
  if (!k) return;
  if (type == UpdateCommandRequest && k->v == key_for("update/firmware")) {
    const PbField* cmd = pb_get(f, 2);
    if (!updater_ || !download_ || level(mqtt_config().role) < 1 || !cmd) return;
    bool install = cmd->v == 1;
    std::thread([this, install] {   // a download takes a while: not on Home Assistant's connection
      std::string err;
      if (install) install_release("Home Assistant", err);
      else check_release(err);
    }).detach();
    return;
  }
  std::string object;
  for (auto& e : entities(mqtt_discovery()))
    if (key_for(e.component + "/" + e.object) == uint32_t(k->v)) object = e.object;
  if (object.empty()) return;   // not one Home Assistant may use
  std::string t = mqtt_topic() + "/", topic, payload;
  if (type == ValveCommandRequest && object.compare(0, 5, "zone_") == 0) {
    const PbField *has = pb_get(f, 2), *pos = pb_get(f, 3), *stop = pb_get(f, 4);
    bool open = has && has->v && pos && pos->f() >= 0.5f && !(stop && stop->v);
    topic = t + "zone/" + object.substr(5) + "/set";
    payload = open ? "OPEN" : "CLOSE";
    mqtt_valve_pending(topic, payload);   // "opening" until the controller confirms (a few seconds)
    if (pending) pending();
  } else if (type == ButtonCommandRequest && object == "stop") {
    topic = t + "stop/set"; payload = "PRESS";
  } else if (type == ButtonCommandRequest && object.compare(0, 8, "program_") == 0) {
    topic = t + "program/" + object.substr(8) + "/run"; payload = "PRESS";
  } else if (type == NumberCommandRequest && (object == "rain_delay" || object == "run_minutes")) {
    const PbField* v = pb_get(f, 2);
    topic = t + object + "/set";
    payload = std::to_string(v ? int(v->f() + 0.5f) : 0);
  } else if (type == SwitchCommandRequest && (object == "weather_skip" || object.compare(0, 6, "pause_") == 0)) {
    const PbField* v = pb_get(f, 2);
    topic = object == "weather_skip" ? t + "weather/set" : t + "program/" + object.substr(6) + "/pause";
    payload = v && v->v ? "ON" : "OFF";
  } else {
    return;
  }
  mqtt_command(topic, payload);
  c_.touch();   // the new state goes out at once
}

std::vector<std::string> Api::esphome_events(uint64_t& seq) {
  std::lock_guard<std::mutex> g(mu_);
  std::vector<std::string> out;
  for (auto& e : esphome_events_)
    if (e.first > seq) out.push_back(e.second);
  seq = esphome_seq_;
  return out;
}

}  // namespace rb
