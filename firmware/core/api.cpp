#include "api.hpp"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <random>
#include <thread>
#include <cstdio>
#include <sstream>
#include <vector>

#include "crypto.hpp"
#include "json.hpp"
#include "jsonv.hpp"

namespace rb {

namespace {

std::vector<std::string> split_path(const std::string& path) {
  std::vector<std::string> parts;
  std::string cur;
  for (char ch : path.substr(0, path.find('?'))) {
    if (ch == '/') {
      if (!cur.empty()) parts.push_back(cur);
      cur.clear();
    } else {
      cur += ch;
    }
  }
  if (!cur.empty()) parts.push_back(cur);
  return parts;
}

Response error(int code, const std::string& msg) {
  return {code, "application/json", "{\"ok\":false,\"error\":" + json::str(msg) + "}"};
}

const char* kModeNames[] = {"custom", "cyclic", "odd", "even"};   // 0 and 2 confirmed on our ME3

std::string hhmm(int m) {
  char t[16];
  snprintf(t, sizeof t, "%02d:%02d", m / 60, m % 60);
  return t;
}

bool parse_hhmm(const std::string& s, int& m) {
  int h, mi;
  char extra;
  if (sscanf(s.c_str(), "%d:%d%c", &h, &mi, &extra) != 2 || h < 0 || h > 23 || mi < 0 || mi > 59) return false;
  m = h * 60 + mi;
  return true;
}

std::string program_name(int p) {
  if (p == 0) return "manual";
  if (p >= 1 && p <= 4) return std::string(1, char('A' + p - 1));
  return std::to_string(p);
}

bool to_int(const std::string& s, int& out) {
  if (s.empty() || s.size() > 4) return false;
  for (char c : s)
    if (c < '0' || c > '9') return false;
  out = std::stoi(s);
  return true;
}

}  // namespace

Api::Api(Controller& c, std::function<std::string()> load, std::function<void(const std::string&)> save,
         const char* web_page, std::string id)
    : c_(c), web_(web_page), id_(std::move(id)) {
  save_ = [this, save = std::move(save)](const std::string& s) {
    std::lock_guard<std::mutex> g(store_mu_);
    if (!restored_) save(s);
  };
  // stored as lines of "<zone>\t<name>", plus "name\t<module name>"
  std::istringstream in(load());
  std::string line;
  bool saw_relayoff = false;
  while (std::getline(in, line)) {
    size_t tab = line.find('\t');
    if (tab == std::string::npos) continue;
    int z;
    if (line.compare(0, tab, "name") == 0) name_ = line.substr(tab + 1);
    else if (line.compare(0, tab, "modid") == 0) { adopted_ = true; id_ = saved_id(line + "\n", id_); }
    else if (line.compare(0, tab, "box") == 0) {   // box \t priv hex \t pub hex
      size_t t2 = line.find('\t', tab + 1);
      if (t2 != std::string::npos) { from_hex(line.substr(tab + 1, t2 - tab - 1), box_priv_); from_hex(line.substr(t2 + 1), box_pub_); }
    } else if (line.compare(0, tab, "relay") == 0) {   // relay \t url ("" when off) \t token [\t the url it was made for]
      size_t t2 = line.find('\t', tab + 1);
      if (t2 != std::string::npos) {
        size_t t3 = line.find('\t', t2 + 1);
        relay_url_ = line.substr(tab + 1, t2 - tab - 1);
        relay_token_ = line.substr(t2 + 1, t3 == std::string::npos ? std::string::npos : t3 - t2 - 1);
        relay_token_url_ = t3 == std::string::npos ? relay_url_ : line.substr(t3 + 1);
      }
    }
    else if (line.compare(0, tab, "relayoff") == 0) { relay_last_ = line.substr(tab + 1); saw_relayoff = true; }
    else if (line.compare(0, tab, "clocksync") == 0) clock_sync_ = line.substr(tab + 1) != "0";
    else if (line.compare(0, tab, "tz") == 0) tz_ = line.substr(tab + 1);
    else if ((line.compare(0, tab, "ptag") == 0 || line.compare(0, tab, "papplied") == 0) && line.size() > tab + 3 &&
             line[tab + 1] >= 'A' && line[tab + 1] <= 'D' && line[tab + 2] == '\t')
      (line[1] == 't' ? tags_ : applied_)[line[tab + 1] - 'A'] = line.substr(tab + 3);
    else if (line.compare(0, tab, "caltoken") == 0) cal_token_ = line.substr(tab + 1);
    else if (line.compare(0, tab, "webpw") == 0) web_pw_ = line.substr(tab + 1);
    else if (line.compare(0, tab, "websess") == 0) {   // websess \t sha256(token) \t expiry
      size_t t2 = line.find('\t', tab + 1);
      if (t2 != std::string::npos) web_sessions_[line.substr(tab + 1, t2 - tab - 1)] = std::atoll(line.c_str() + t2 + 1);
    }
    else if (line.compare(0, tab, "wtotal") == 0) water_total_l_ = std::atof(line.substr(tab + 1).c_str());
    else if (line.compare(0, tab, "mqtt") == 0) {   // mqtt \t on \t host \t port \t tls \t user \t pass \t base \t discovery \t role \t zones \t minutes
      std::vector<std::string> f;
      size_t a = tab + 1;
      for (;;) { size_t b = line.find('\t', a); f.push_back(line.substr(a, b == std::string::npos ? b : b - a)); if (b == std::string::npos) break; a = b + 1; }
      if (f.size() >= 11) {
        mqtt_.enabled = f[0] == "1"; mqtt_.host = f[1]; mqtt_.port = std::atoi(f[2].c_str()); mqtt_.tls = f[3] == "1";
        mqtt_.user = f[4]; mqtt_.pass = f[5]; mqtt_.base = f[6]; mqtt_.discovery = f[7]; mqtt_.role = f[8];
        mqtt_.zones = parse_zones(f[9]); mqtt_.run_minutes = std::max(1, std::atoi(f[10].c_str()));
      }
    }
    else if (line.compare(0, tab, "esphome") == 0) {   // esphome \t on \t key (base64)
      size_t t2 = line.find('\t', tab + 1);
      esphome_.enabled = line.compare(tab + 1, 1, "1") == 0;
      std::string k;
      if (t2 != std::string::npos && unbase64(line.substr(t2 + 1), k) && k.size() == 32) esphome_.key = k;
    }
    else if (line.compare(0, tab, "alertdest") == 0) {   // alertdest \t id \t started \t container \t env \t api \t web \t name \t key \t by
      std::vector<std::string> f;
      size_t a = tab + 1;
      for (;;) { size_t b = line.find('\t', a); f.push_back(line.substr(a, b == std::string::npos ? b : b - a)); if (b == std::string::npos) break; a = b + 1; }
      if (f.size() >= 8) {   // (sign-ups from before the alerts were encrypted have no key: the phone signs up again)
        AlertDest d;
        d.id = f[0]; d.started = f[1] == "1"; d.container = f[2]; d.env = f[3]; d.api_token = f[4]; d.web_token = f[5]; d.name = f[6];
        from_hex(f[7], d.key);
        if (f.size() >= 9) d.by = f[8];
        if (d.key.size() == 32) dests_.push_back(d);
      }
    }
    else if (line.compare(0, tab, "rules") == 0) {   // rules \t days \t weekday bits \t no_from \t no_to \t label
      std::vector<std::string> f;
      size_t a = tab + 1;
      for (;;) { size_t b = line.find('\t', a); f.push_back(line.substr(a, b == std::string::npos ? b : b - a)); if (b == std::string::npos) break; a = b + 1; }
      if (f.size() >= 5) rules_ = {f[4], f[0], std::atoi(f[1].c_str()), std::atoi(f[2].c_str()), std::atoi(f[3].c_str())};
    }
    else if (line.compare(0, tab, "weather") == 0) {   // weather \t on \t lat \t lon \t rain_mm \t freeze_c \t wind_kmh
      std::vector<std::string> f;
      size_t a = tab + 1;
      for (;;) { size_t b = line.find('\t', a); f.push_back(line.substr(a, b == std::string::npos ? b : b - a)); if (b == std::string::npos) break; a = b + 1; }
      if (f.size() >= 6) weather_ = {f[0] == "1", std::atof(f[1].c_str()), std::atof(f[2].c_str()), std::atof(f[3].c_str()),
                                     std::atof(f[4].c_str()), std::atof(f[5].c_str())};
    }
    else if (line.compare(0, tab, "smart") == 0 || line.compare(0, tab, "szone") == 0 || line.compare(0, tab, "sprog") == 0 || line.compare(0, tab, "standby") == 0) smart_load(line);
    else if (line.compare(0, tab, "dry") == 0) {   // dry \t id \t start \t end \t before_s \t after_s \t zones \t label
      std::vector<std::string> f;
      size_t a = tab + 1;
      for (;;) { size_t b = line.find('\t', a); f.push_back(line.substr(a, b == std::string::npos ? b : b - a)); if (b == std::string::npos) break; a = b + 1; }
      if (f.size() >= 7) {
        DryEvent e;
        e.id = f[0]; e.start = std::strtoll(f[1].c_str(), nullptr, 10); e.end = std::strtoll(f[2].c_str(), nullptr, 10);
        e.before_s = std::atoi(f[3].c_str()); e.after_s = std::atoi(f[4].c_str());
        for (size_t s = 0, t; s < f[5].size(); s = t + 1) {
          t = f[5].find(',', s);
          if (t == std::string::npos) t = f[5].size();
          if (int z = std::atoi(f[5].substr(s, t - s).c_str())) e.zones.push_back(z);
        }
        e.label = f.size() > 6 ? f[6] : "Event";
        dry_.push_back(e);
      }
    }
    else if (line.compare(0, tab, "zflow") == 0) {   // zflow \t zone \t litres per minute
      size_t t2 = line.find('\t', tab + 1);
      int zz;
      if (t2 != std::string::npos && to_int(line.substr(tab + 1, t2 - tab - 1), zz)) flow_lpm_[zz] = std::atof(line.substr(t2 + 1).c_str());
    }
    else if (line.compare(0, tab, "zhide") == 0) {   // zhide \t 3,4,5
      for (int zz : parse_zones(line.substr(tab + 1))) hidden_.insert(zz);
    }
    else if (line.compare(0, tab, "zkind") == 0) {   // zkind \t zone \t lawn
      size_t t2 = line.find('\t', tab + 1);
      int zz;
      if (t2 != std::string::npos && to_int(line.substr(tab + 1, t2 - tab - 1), zz)) kinds_[zz] = line.substr(t2 + 1);
    }
    else if (line.compare(0, tab, "climate") == 0 || line.compare(0, tab, "gfeed") == 0 || line.compare(0, tab, "gfed") == 0) feeding_load(line);
    else if (line.compare(0, tab, "gmow") == 0 || line.compare(0, tab, "gmowed") == 0) mowing_load(line);
    else if (line.compare(0, tab, "valve") == 0) valves_load(line);
    else if (line.compare(0, tab, "place") == 0) place_load(line);
    else if (line.compare(0, tab, "zgroup") == 0) {   // zgroup \t zone \t Back lawn
      size_t t2 = line.find('\t', tab + 1);
      int zz;
      if (t2 != std::string::npos && to_int(line.substr(tab + 1, t2 - tab - 1), zz)) groups_[zz] = line.substr(t2 + 1);
    }
    else if (line.compare(0, tab, "znote") == 0) {   // znote \t zone \t at \t text
      size_t t2 = line.find('\t', tab + 1), t3 = t2 == std::string::npos ? t2 : line.find('\t', t2 + 1);
      int zz;
      if (t3 != std::string::npos && to_int(line.substr(tab + 1, t2 - tab - 1), zz))
        notes_[zz] = {std::atoll(line.substr(t2 + 1, t3 - t2 - 1).c_str()), line.substr(t3 + 1)};
    }
    else if (line.compare(0, tab, "pname") == 0 && line.size() > tab + 3 && line[tab + 1] >= 'A' && line[tab + 1] <= 'D')
      pnames_[line[tab + 1] - 'A'] = line.substr(tab + 3);
    else if (line.compare(0, tab, "porder") == 0) {   // porder \t AB [\t letters that keep their own days]
      order_.clear();
      own_days_ = 0;
      size_t t2 = line.find('\t', tab + 1);
      for (char ch : line.substr(tab + 1, t2 == std::string::npos ? std::string::npos : t2 - tab - 1))
        if (ch >= 'A' && ch <= 'D') order_.push_back(ch - 'A');
      if (t2 != std::string::npos)
        for (char ch : line.substr(t2 + 1)) if (ch >= 'A' && ch <= 'D') own_days_ |= 1 << (ch - 'A');
    }
    else if (line.compare(0, tab, "ppause") == 0 && line.size() > tab + 3 && line[tab + 1] >= 'A' && line[tab + 1] <= 'D') {
      // ppause \t C \t since \t starts (minutes, comma separated) \t note
      std::vector<std::string> f;
      size_t a = tab + 1;
      for (;;) { size_t b = line.find('\t', a); f.push_back(line.substr(a, b == std::string::npos ? b : b - a)); if (b == std::string::npos) break; a = b + 1; }
      Pause& pz = pauses_[f[0][0] - 'A'];
      pz.on = true;
      pz.since = f.size() > 1 ? std::atoll(f[1].c_str()) : 0;
      if (f.size() > 2) for (int m : parse_zones(f[2])) if (m >= 0 && m < kNoStart) pz.starts.push_back(m);
      if (f.size() > 3) pz.note = f[3];
    }
    else if (auth_.load_line(line)) continue;
    else if (to_int(line.substr(0, tab), z)) names_[z] = line.substr(tab + 1);
  }
  // saved by 0.1.0+c915336, which kept the token while off but not the relay to offer: offer the token's relay
  if (!saw_relayoff && relay_url_.empty() && !relay_token_.empty()) relay_last_ = relay_token_url_;
  group_kinds();   // zones that joined a group before it shared its kind
  apply_tz();
  bool fresh = false;
  if (esphome_.key.size() != 32) { esphome_.key = random_bytes(32); fresh = true; }   // Home Assistant's key (ESPHome)
  if (box_priv_.size() != 32 || box_pub_.size() != 64) {   // first boot: this module's tunnel key
    p256_keypair(box_priv_, box_pub_);
    fresh = true;
  }
  if (fresh) {
    save_state();
  }
}

std::string Api::relay_url() { std::lock_guard<std::mutex> g(mu_); return relay_url_; }
std::string Api::relay_token() { std::lock_guard<std::mutex> g(mu_); return relay_token_; }
void Api::set_relay_state(bool connected, const std::string& error) {
  std::lock_guard<std::mutex> g(mu_);
  // to the system log (journalctl -u rbmod), so a remote-access problem leaves a trace with its time
  if (connected != relay_connected_ || (!connected && error != relay_error_))
    std::fprintf(stderr, "relay: %s\n", connected ? "connected" : ("down: " + (error.empty() ? std::string("off") : error)).c_str());
  relay_connected_ = connected;
  relay_error_ = error;
}

Response Api::relay_route(const std::string& m, const std::string& body) {
  if (m == "GET") {
    std::lock_guard<std::mutex> g(mu_);
    return {200, "application/json", "{\"url\":" + json::str(relay_url_) + ",\"connected\":" + (relay_connected_ ? "true" : "false") +
                                         ",\"error\":" + json::str(relay_error_) + ",\"last\":" + json::str(relay_last_) + "}"};
  }
  std::string url;
  if (!json::get_string(body, "url", url)) return error(400, "body needs {\"url\": \"wss://relay.example.com\"} (\"\" turns remote access off)");
  if (!url.empty() && url.rfind("wss://", 0) != 0 && url.rfind("ws://", 0) != 0) return error(400, "the relay address starts with wss://");
  {
    std::lock_guard<std::mutex> g(mu_);
    if (!auth_.claimed()) return error(409, "claim this controller first: remote access needs to know who may use it");
    // a new token only for a different relay: the same relay remembers this module's first token and refuses others
    if (!url.empty() && (relay_token_.empty() || url != relay_token_url_)) { relay_token_ = to_hex(random_bytes(16)); relay_token_url_ = url; }
    relay_last_ = url.empty() ? (relay_url_.empty() ? relay_last_ : relay_url_) : "";
    relay_url_ = url;
    relay_connected_ = false;
    relay_error_ = url.empty() ? "" : "connecting";
  }
  save_state();
  if (relay_changed_) relay_changed_();
  return relay_route("GET", "");
}

std::string Api::module_name() {
  std::lock_guard<std::mutex> g(mu_);
  return name_.empty() ? "Lawnbreak" : name_;
}

void Api::save_state() { save_(state_blob()); }

std::string Api::state_blob() {
  std::string blob;
  {
    std::lock_guard<std::mutex> g(mu_);
    if (!name_.empty()) blob += "name\t" + name_ + "\n";
    if (adopted_) blob += "modid\t" + id_ + "\n";
    if (!box_priv_.empty()) blob += "box\t" + to_hex(box_priv_) + "\t" + to_hex(box_pub_) + "\n";
    if (!relay_token_.empty()) blob += "relay\t" + relay_url_ + "\t" + relay_token_ + "\t" + relay_token_url_ + "\n";
    if (!relay_token_.empty()) blob += "relayoff\t" + relay_last_ + "\n";   // written even when "", so a load can tell
    for (auto& kv : names_) blob += std::to_string(kv.first) + "\t" + kv.second + "\n";
    if (!cal_token_.empty()) blob += "caltoken\t" + cal_token_ + "\n";
    if (!clock_sync_) blob += "clocksync\t0\n";
    if (!tz_.empty()) blob += "tz\t" + tz_ + "\n";
    if (!web_pw_.empty()) blob += "webpw\t" + web_pw_ + "\n";
    for (auto& s : web_sessions_) blob += "websess\t" + s.first + "\t" + std::to_string(s.second) + "\n";
    if (water_total_l_ > 0) {
      char wb[48];
      snprintf(wb, sizeof wb, "wtotal\t%.1f\n", water_total_l_);
      blob += wb;
    }
    if (!mqtt_.host.empty() || mqtt_.role != MqttConfig{}.role || !mqtt_.zones.empty() || mqtt_.run_minutes != MqttConfig{}.run_minutes)   // also Home Assistant's access over ESPHome
      blob += "mqtt\t" + std::string(mqtt_.enabled ? "1" : "0") + "\t" + mqtt_.host + "\t" + std::to_string(mqtt_.port) + "\t" +
              (mqtt_.tls ? "1" : "0") + "\t" + mqtt_.user + "\t" + mqtt_.pass + "\t" + mqtt_.base + "\t" + mqtt_.discovery + "\t" +
              mqtt_.role + "\t" + zones_csv(mqtt_.zones) + "\t" + std::to_string(mqtt_.run_minutes) + "\n";
    if (esphome_.key.size() == 32) blob += "esphome\t" + std::string(esphome_.enabled ? "1" : "0") + "\t" + base64(esphome_.key) + "\n";
    for (auto& d : dests_)
      blob += "alertdest\t" + d.id + "\t" + (d.started ? "1" : "0") + "\t" + d.container + "\t" + d.env + "\t" + d.api_token + "\t" +
              d.web_token + "\t" + d.name + "\t" + to_hex(d.key) + "\t" + d.by + "\n";
    if (rules_.days != "any" || rules_.no_from >= 0)
      blob += "rules\t" + rules_.days + "\t" + std::to_string(rules_.weekdays) + "\t" + std::to_string(rules_.no_from) + "\t" +
              std::to_string(rules_.no_to) + "\t" + rules_.label + "\n";
    for (const DryEvent& e : dry_) {
      std::string zs;
      for (int z : e.zones) zs += (zs.empty() ? "" : ",") + std::to_string(z);
      blob += "dry\t" + e.id + "\t" + std::to_string(e.start) + "\t" + std::to_string(e.end) + "\t" + std::to_string(e.before_s) + "\t" +
              std::to_string(e.after_s) + "\t" + zs + "\t" + e.label + "\n";
    }
    if (weather_.configured()) {
      char b[160];
      snprintf(b, sizeof b, "weather\t%d\t%.2f\t%.2f\t%.1f\t%.1f\t%.1f\n", weather_.enabled ? 1 : 0, weather_.lat, weather_.lon,
               weather_.rain_mm, weather_.freeze_c, weather_.wind_kmh);
      blob += b;
    }
    blob += smart_line();
    blob += feeding_line();
    blob += mowing_line();
    blob += valves_line();
    for (auto& kv : flow_lpm_) {
      char b[32];
      snprintf(b, sizeof b, "%.2f", kv.second);
      blob += "zflow\t" + std::to_string(kv.first) + "\t" + b + "\n";
    }
    if (!hidden_.empty()) blob += "zhide\t" + zones_csv(std::vector<int>(hidden_.begin(), hidden_.end())) + "\n";
    for (auto& kv : kinds_) blob += "zkind\t" + std::to_string(kv.first) + "\t" + kv.second + "\n";
    for (auto& kv : groups_) blob += "zgroup\t" + std::to_string(kv.first) + "\t" + kv.second + "\n";
    for (auto& kv : notes_) blob += "znote\t" + std::to_string(kv.first) + "\t" + std::to_string(kv.second.at) + "\t" + kv.second.text + "\n";
    if (order_.size() > 1) {
      blob += "porder\t";
      for (int i : order_) blob += char('A' + i);
      if (own_days_) {
        blob += "\t";
        for (int i = 0; i < 4; i++) if (own_days_ & (1 << i)) blob += char('A' + i);
      }
      blob += "\n";
    }
    for (int i = 0; i < 4; i++) {
      if (!pnames_[i].empty()) blob += std::string("pname\t") + char('A' + i) + "\t" + pnames_[i] + "\n";
      if (!tags_[i].empty()) blob += std::string("ptag\t") + char('A' + i) + "\t" + tags_[i] + "\n";
      if (!applied_[i].empty()) blob += std::string("papplied\t") + char('A' + i) + "\t" + applied_[i] + "\n";
      if (pauses_[i].on)
        blob += std::string("ppause\t") + char('A' + i) + "\t" + std::to_string(pauses_[i].since) + "\t" + zones_csv(pauses_[i].starts) + "\t" + pauses_[i].note + "\n";
    }
    blob += auth_.dump();
  }
  return blob;
}

std::string Api::info_json() {
  std::string relay = relay_url();
  bool claimed;
  {
    std::lock_guard<std::mutex> g(mu_);
    claimed = auth_.claimed();
  }
  return "{\"product\":\"lawnbreak\",\"api\":1,\"id\":" + json::str(id_) + ",\"name\":" + json::str(module_name()) +
         ",\"box\":" + json::str(to_hex(box_pub_)) + ",\"relay\":" + json::str(relay) + ",\"claimed\":" + (claimed ? "true" : "false") +
         (local_name_.empty() ? "" : ",\"local\":" + json::str(local_name_)) +
         (version_.empty() ? "" : ",\"version\":" + json::str(version_)) + ",\"updates\":" + (updater_ ? "true" : "false") +
         ",\"features\":" + features_json() + "}";
}

// What this module can do, one short name each, so an app checks features rather than version numbers (a name
// missing means not supported). Only ever add names: apps already out rely on these. docs/versions.md
std::string Api::features_json() {
  std::string f = "[";
  auto add = [&f](const char* n) { f += (f.size() > 1 ? ",\"" : "\"") + std::string(n) + "\""; };
  add("backup");     // POST /api/backup
  add("slope");      // PUT /api/smart zones take a slope
  add("place");      // PUT /api/valves/controller: where the controller is
  if (restorer_) add("restore");   // POST /api/restore
  if (updater_) {
    add("updates");   // POST /api/update with an image
    add("release");   // GET /api/update, POST /api/update/check and /install: the published release, installed by the module
  }
  return f + "]";
}

std::string Api::zone_name(int z) {
  std::lock_guard<std::mutex> g(mu_);
  auto it = names_.find(z);
  return it != names_.end() ? it->second : "Zone " + std::to_string(z);
}

std::string Api::status_json() {
  Status s = c_.status();
  std::ostringstream o;
  o << "{\"api\":1"
    << ",\"id\":" << json::str(id_)
    << ",\"name\":" << json::str(module_name())
    << ",\"connected\":" << (s.connected ? "true" : "false")
    << ",\"state\":" << json::str(s.state)
    << ",\"error\":" << json::str(s.last_error)
    << ",\"model\":" << s.model
    << ",\"protocol\":" << json::str(s.protocol)
    << ",\"firmware\":" << json::str(s.firmware)
    << ",\"time\":" << json::str(s.time)
    << ",\"date\":" << json::str(s.date)
    << ",\"dial\":" << json::str(s.dial_auto ? "auto" : "off")
    << ",\"rain_delay_days\":" << s.rain_delay_days
    << ",\"rain_sensor\":" << s.rain_sensor
    << ",\"running\":" << (s.active.empty() ? "false" : "true");
  o << ",\"zones\":[";
  for (size_t i = 0; i < s.zones.size(); i++) {
    int z = s.zones[i];
    bool on = false;
    for (int a : s.active) on |= a == z;
    ZoneNote note;
    double flow = 0;
    std::string kind, group;
    bool hide = false;
    {
      std::lock_guard<std::mutex> g(mu_);
      hide = hidden_.count(z) > 0;
      auto k = kinds_.find(z);
      if (k != kinds_.end()) kind = k->second;
      auto ar = groups_.find(z);
      if (ar != groups_.end()) group = ar->second;
      auto it = notes_.find(z);
      if (it != notes_.end()) note = it->second;
      auto f = flow_lpm_.find(z);
      if (f != flow_lpm_.end()) flow = f->second;
    }
    o << (i ? "," : "") << "{\"zone\":" << z << ",\"name\":" << json::str(zone_name(z))
      << ",\"active\":" << (on ? "true" : "false");
    if (!kind.empty()) o << ",\"kind\":" << json::str(kind);
    if (!group.empty()) o << ",\"group\":" << json::str(group);
    if (hide) o << ",\"hidden\":true";
    if (!note.text.empty()) o << ",\"note\":" << json::str(note.text) << ",\"note_at\":" << note.at;
    if (flow > 0) { char b[32]; snprintf(b, sizeof b, "%.2f", flow); o << ",\"flow_lpm\":" << b; }
    o << "}";
  }
  o << "],\"current\":";
  if (!s.queue.empty() && !s.active.empty()) {
    const QueueEntry& q = s.queue.front();
    int64_t started = 0;   // when this zone began, so a progress bar can start from there
    {
      std::lock_guard<std::mutex> g(mu_);
      if (open_run_.zone == q.zone) started = open_run_.t;
    }
    o << "{\"zone\":" << q.zone << ",\"name\":" << json::str(zone_name(q.zone))
      << ",\"program\":" << json::str(program_name(q.program)) << ",\"remaining_s\":" << q.remaining_s;
    if (started) o << ",\"started\":" << started;
    o << "}";
  } else {
    o << "null";
  }
  o << ",\"queue\":[";
  for (size_t i = 0; i < s.queue.size(); i++) {
    const QueueEntry& q = s.queue[i];
    o << (i ? "," : "") << "{\"zone\":" << q.zone << ",\"program\":" << json::str(program_name(q.program))
      << ",\"remaining_s\":" << q.remaining_s << "}";
  }
  o << "]";
  std::string dry = dry_status(clock_ ? clock_() : int64_t(time(nullptr)));
  if (!dry.empty()) o << ",\"dry\":" << dry;   // keeping dry right now (Keep dry)
  o << ",\"programs_stamp\":" << s.programs_read_ms << ",\"version\":" << s.version << "}";
  return o.str();
}

Response Api::command(CmdType t, int a, int b) {
  auto cmd = std::make_shared<Command>();
  cmd->type = t;
  cmd->a = a;
  cmd->b = b;
  if (!c_.submit(cmd, 5000)) return error(cmd->error == "not connected to the controller" ? 503 : 409, cmd->error);
  return {200, "application/json", "{\"ok\":true,\"status\":" + status_json() + "}"};
}

Response Api::serve(const std::string& method, const std::string& path, const std::string& body) {
  std::vector<std::string> p = split_path(path);
  if (method == "GET" && p.empty()) return {200, "text/html; charset=utf-8", web_ ? web_ : ""};
  if (p.empty() || p[0] != "api") return error(404, "not found");

  if (method == "GET" && p.size() == 2 && p[1] == "status") return {200, "application/json", status_json()};
  if (method == "GET" && p.size() == 2 && p[1] == "info") return {200, "application/json", info_json()};
  if (method == "GET" && (p.size() == 2 || p.size() == 3) && p[1] == "history") {   // /api/history/N or ?days=N (35; max 400)
    int days = 35;
    size_t q = path.find("days=");
    if (q != std::string::npos) days = std::max(1, std::min(400, std::atoi(path.c_str() + q + 5)));
    if (p.size() == 3) days = std::max(1, std::min(400, std::atoi(p[2].c_str())));
    return {200, "application/json", history_json(days)};
  }
  if (method == "PUT" && p.size() == 2 && p[1] == "info") {
    std::string nm;
    if (!json::get_string(body, "name", nm) || nm.size() > 40) return error(400, "body needs {\"name\": \"...\"} (40 chars max)");
    for (char& ch : nm)
      if (ch == '\t' || ch == '\n' || ch == '\r') ch = ' ';
    {
      std::lock_guard<std::mutex> g(mu_);
      name_ = nm;
    }
    save_state();
    c_.touch();   // wake event streams so every client sees the new name
    return {200, "application/json", "{\"ok\":true,\"info\":" + info_json() + "}"};
  }

  if (method == "POST" && p.size() == 2 && p[1] == "stop") return command(CmdType::Stop, 0, 0);
  if (method == "POST" && p.size() == 2 && p[1] == "advance") return command(CmdType::Advance, 0, 0);

  if (method == "PUT" && p.size() == 2 && p[1] == "rain-delay") {
    long d;
    if (!json::get_int(body, "days", d)) return error(400, "body needs {\"days\": 0-14}");
    return command(CmdType::RainDelay, int(d), 0);
  }

  int n;
  if (p.size() >= 3 && p[1] == "zones" && to_int(p[2], n)) {
    if (method == "POST" && p.size() == 4 && p[3] == "run") {
      long m;
      if (!json::get_int(body, "minutes", m)) return error(400, "body needs {\"minutes\": 1-199}");
      // a second tap (or a second phone) shouldn't stack another run of the same zone onto the controller's queue
      {
        Status s = c_.status();
        for (size_t i = 0; i < s.queue.size(); i++)
          if (s.queue[i].zone == n)
            return error(409, zone_name(n) + (i == 0 && !s.active.empty() ? " is already watering" : " is already waiting to water"));
      }
      return command(CmdType::RunZone, n, int(m));
    }
    if (method == "PUT" && p.size() == 4 && p[3] == "flow") {   // {"lpm": 7.5}; 0 clears it
      json::Value v;
      const json::Value* x = nullptr;
      if (!json::parse(body, v) || !(x = v.get("lpm")) || x->type != json::Value::Number || x->num < 0 || x->num > 500)
        return error(400, "body needs {\"lpm\": litres per minute, 0-500}");
      {
        std::lock_guard<std::mutex> g(mu_);
        if (x->num <= 0) flow_lpm_.erase(n); else flow_lpm_[n] = x->num;
      }
      save_state();
      c_.touch();
      return {200, "application/json", "{\"ok\":true,\"status\":" + status_json() + "}"};
    }
    if (method == "PUT" && p.size() == 4 && p[3] == "note") {   // {"note": "leak at the head"}; "" clears it
      std::string t;
      if (!json::get_string(body, "note", t) || t.size() > 120) return error(400, "body needs {\"note\": \"...\"} (120 chars max)");
      for (char& ch : t)
        if (ch == '\t' || ch == '\n' || ch == '\r') ch = ' ';
      {
        std::lock_guard<std::mutex> g(mu_);
        if (t.empty()) notes_.erase(n); else notes_[n] = {clock_ ? clock_() : int64_t(time(nullptr)), t};
      }
      save_state();
      c_.touch();
      return {200, "application/json", "{\"ok\":true,\"status\":" + status_json() + "}"};
    }
    if (method == "PUT" && p.size() == 3) {
      std::string nm, kind, group;
      bool hide = false;
      bool has_name = json::get_string(body, "name", nm), has_kind = json::get_string(body, "kind", kind),
           has_hide = json::get_bool(body, "hidden", hide), has_group = json::get_string(body, "group", group);
      if ((!has_name && !has_kind && !has_hide && !has_group) || nm.size() > 40 || kind.size() > 24 || group.size() > 40)
        return error(400, "body needs {\"name\": \"...\"} (40 chars max), {\"kind\": \"lawn\"} (24 max) and/or {\"group\": \"Back lawn\"} (40 max)");
      for (std::string* t : {&nm, &kind, &group})
        for (char& ch : *t)
          if (ch == '\t' || ch == '\n' || ch == '\r') ch = ' ';   // the store is tab/newline separated
      {
        std::lock_guard<std::mutex> g(mu_);
        if (has_name) { if (nm.empty()) names_.erase(n); else names_[n] = nm; }
        if (has_kind) { if (kind.empty()) kinds_.erase(n); else kinds_[n] = kind; }
        if (has_hide) { if (hide) hidden_.insert(n); else hidden_.erase(n); }
        if (has_group) set_group(n, group);   // the lawn or bed it's part of
      }
      save_state();
      c_.touch();   // the new name reaches every app and Home Assistant
      return {200, "application/json", "{\"ok\":true,\"status\":" + status_json() + "}"};
    }
  }

  if (p.size() >= 2 && p[1] == "weather") return weather_route(method, p, body);
  if (p.size() >= 2 && p[1] == "smart") return smart_route(method, p, body);
  if (p.size() >= 2 && p[1] == "feeding") return feeding_route(method, p, body);
  if (p.size() >= 2 && p[1] == "mowing") return mowing_route(method, p, body);
  if (p.size() == 2 && p[1] == "clock") return clock_route(method, body);
  if (p.size() >= 2 && p[1] == "dry") return dry_route(method, p, body);
  if (p.size() == 2 && p[1] == "rules") return rules_route(method, body);
  if (p.size() == 2 && p[1] == "mqtt") return mqtt_route(method, body);
  if (p.size() == 2 && p[1] == "esphome") return esphome_route(method, body);
  if (p.size() >= 2 && p[1] == "calendar") return calendar_route(method, p, path, {});
  if (p.size() == 2 && p[1] == "order" && method == "PUT") return put_order(body);
  if (p.size() >= 2 && p[1] == "programs") {
    if (method == "GET" && p.size() == 2) {
      if (c_.status().programs.empty()) return error(503, "programs not read from the controller yet");
      return {200, "application/json", programs_json()};
    }
    if (method == "POST" && p.size() == 3 && p[2] == "refresh") {
      uint64_t before = c_.status().programs_read_ms;
      c_.refresh_programs();
      for (int i = 0; i < 40 && c_.status().programs_read_ms == before; i++) c_.wait_change(c_.status().version, 250);
      if (c_.status().programs_read_ms == before) return error(503, "couldn't read the programs");
      return {200, "application/json", programs_json()};
    }
    if (method == "POST" && p.size() == 4 && p[2].size() == 1 && (p[3] == "pause" || p[3] == "resume")) {
      char l = char(p[2][0] & ~0x20);
      if (l < 'A' || l > 'D') return error(400, "program must be A, B, C or D");
      return p[3] == "pause" ? pause_program(l - 'A', body) : resume_program(l - 'A', body);
    }
    if (method == "PUT" && p.size() == 4 && p[2].size() == 1 && p[3] == "meta") {
      char l = char(p[2][0] & ~0x20);
      if (l < 'A' || l > 'D') return error(400, "program must be A, B, C or D");
      return put_program_meta(l - 'A', body);
    }
    if (method == "PUT" && p.size() == 3 && p[2].size() == 1) {
      char l = char(p[2][0] & ~0x20);
      if (l < 'A' || l > 'D') return error(400, "program must be A, B, C or D");
      return put_program(l - 'A', body);
    }
  }

  if (method == "POST" && p.size() == 4 && p[1] == "programs" && p[3] == "run") {
    int prog = -1;
    if (p[2].size() == 1 && p[2][0] >= 'A' && p[2][0] <= 'D') prog = p[2][0] - 'A';
    else if (p[2].size() == 1 && p[2][0] >= 'a' && p[2][0] <= 'd') prog = p[2][0] - 'a';
    if (prog < 0) return error(400, "program must be A, B, C or D");
    return command(CmdType::RunProgram, prog, 0);
  }
  return error(404, "not found");
}

std::string Api::programs_json() {
  Status s = c_.status();
  std::ostringstream o;
  bool stale_pause = false;
  o << "{\"programs\":[";
  const int64_t now = clock_ ? clock_() : int64_t(time(nullptr));
  for (size_t i = 0; i < s.programs.size(); i++) {
    const Program p = as_planned(s.programs[i], now);
    o << (i ? "," : "") << "{\"program\":" << json::str(std::string(1, char('A' + p.index)))
      << ",\"seasonal_pct\":" << p.seasonal_pct
      << ",\"mode\":" << json::str(p.mode >= 0 && p.mode < 4 ? kModeNames[p.mode] : "unknown")
      << ",\"mode_raw\":" << p.mode << ",\"days\":[";
    for (int d = 0; d < 7; d++) o << (d ? "," : "") << (p.days[d] ? "true" : "false");
    o << "],\"cycle_days\":" << p.cycle_days << ",\"days_left\":" << p.days_left << ",\"starts\":[";
    bool first = true;
    for (int st : p.starts)
      if (st < kNoStart) { o << (first ? "" : ",") << json::str(hhmm(st)); first = false; }
    o << "],\"run_times\":[";
    long total = 0;
    for (size_t k = 0; k < s.zones.size(); k++) {
      int z = s.zones[k];
      uint32_t sec = z >= 1 && z <= kZoneSlots ? p.run_s[z - 1] : 0;
      total += sec;
      o << (k ? "," : "") << "{\"zone\":" << z << ",\"name\":" << json::str(zone_name(z)) << ",\"seconds\":" << sec << "}";
    }
    std::string tag, applied, paused = "null";
    bool has_starts = false;
    for (int st : p.starts) has_starts |= st < kNoStart;
    {
      std::lock_guard<std::mutex> g(mu_);
      if (p.index >= 0 && p.index < 4) {
        tag = tags_[p.index];
        applied = applied_[p.index];
        Pause& pz = pauses_[p.index];
        if (pz.on && has_starts) { pz = {}; stale_pause = true; }   // start times were set at the controller: it's running again
        if (pz.on) {
          paused = "{\"since\":" + std::to_string(pz.since) + ",\"note\":" + json::str(pz.note) + ",\"starts\":[";
          for (size_t k = 0; k < pz.starts.size(); k++) paused += (k ? "," : "") + json::str(hhmm(pz.starts[k]));
          paused += "]}";
        }
      }
    }
    std::string follows, pname, smart = "null";
    {
      std::lock_guard<std::mutex> g(mu_);
      if (p.index >= 0 && p.index < 4) pname = pnames_[p.index], smart = sprog_json(p.index);
      for (size_t k = 1; k < order_.size(); k++)
        if (order_[k] == p.index) follows = std::string(1, char('A' + order_[k - 1]));
    }
    o << "],\"total_s\":" << total << ",\"tag\":" << json::str(tag) << ",\"applied\":" << json::str(applied) << ",\"paused\":" << paused
      << ",\"follows\":" << json::str(follows) << ",\"name\":" << json::str(pname) << ",\"smart\":" << smart << "}";
  }
  {
    std::lock_guard<std::mutex> g(mu_);
    o << "],\"order\":[";
    for (size_t k = 0; k < order_.size(); k++) o << (k ? "," : "") << json::str(std::string(1, char('A' + order_[k])));
    o << "],\"order_own_days\":[";
    bool f = true;
    for (int i = 0; i < 4; i++) if (own_days_ & (1 << i)) { o << (f ? "" : ",") << json::str(std::string(1, char('A' + i))); f = false; }
    o << "],\"order_problem\":" << json::str(order_problem_);
  }
  o << ",\"read_ms_ago\":" << (s.programs_read_ms ? long(s.updated_ms >= s.programs_read_ms ? s.updated_ms - s.programs_read_ms : 0) : -1) << "}";
  if (stale_pause) save_state();
  return o.str();
}

// Partial update: only the fields present change; everything else keeps the controller's current value.
// PUT /api/programs/{A-D}/meta {"name", "tag": "Lawn", "applied": "...", "smart": {...}}: any may be left out.
Response Api::put_program_meta(int index, const std::string& body) {
  std::string tag, applied, name;
  bool has_tag = json::get_string(body, "tag", tag), has_applied = json::get_string(body, "applied", applied),
       has_name = json::get_string(body, "name", name);
  json::Value v;
  bool has_smart = json::parse(body, v) && v.type == json::Value::Object && v.get("smart");
  if (!has_tag && !has_applied && !has_name && !has_smart) return error(400, "body needs {\"name\"}, {\"tag\"}, {\"applied\"} and/or {\"smart\"}");
  if (has_smart) {
    Response r = put_program_smart(index, body);
    if (r.status != 200) return r;
  }
  if (tag.size() > 24 || applied.size() > 200 || name.size() > 40) return error(400, "name is 40 chars max, tag 24, applied 200");
  for (std::string* s : {&tag, &applied, &name})
    for (char& ch : *s)
      if (ch == '\t' || ch == '\n' || ch == '\r') ch = ' ';
  {
    std::lock_guard<std::mutex> g(mu_);
    if (has_tag) tags_[index] = tag;
    if (has_applied) applied_[index] = applied;
    if (has_name) pnames_[index] = name;
  }
  save_state();
  c_.touch();
  return {200, "application/json", "{\"ok\":true,\"programs\":" + programs_json() + "}"};
}

Response Api::put_program(int index, const std::string& body) {
  {
    std::lock_guard<std::mutex> g(mu_);
    if (sprogs_[index].on)
      return error(409, "smart watering sets this program's days, start times and run times; turn it off for the program first");
  }
  Status s = c_.status();
  if (index >= int(s.programs.size())) return error(503, "programs not read from the controller yet");
  Program p = s.programs[size_t(index)];
  bool saved_paused = false;
  json::Value v;
  if (!json::parse(body, v) || v.type != json::Value::Object) return error(400, "body must be a JSON object");
  if (const json::Value* x = v.get("seasonal_pct")) {
    if (!x->is_int() || x->num < 0 || x->num > 300) return error(400, "seasonal_pct must be 0-300");
    p.seasonal_pct = int(x->num);
  }
  if (const json::Value* x = v.get("mode")) {
    int m = -1;
    for (int i = 0; i < 4; i++)
      if (x->type == json::Value::String && x->str == kModeNames[i]) m = i;
    if (m < 0) return error(400, "mode must be custom, cyclic, odd or even");
    p.mode = m;
  }
  if (const json::Value* x = v.get("days")) {
    if (x->type != json::Value::Array || x->arr.size() != 7) return error(400, "days must be 7 booleans, Sunday first");
    for (int d = 0; d < 7; d++) {
      if (x->arr[size_t(d)].type != json::Value::Bool) return error(400, "days must be 7 booleans, Sunday first");
      p.days[d] = x->arr[size_t(d)].b;
    }
  }
  if (const json::Value* x = v.get("cycle_days")) {
    if (!x->is_int() || x->num < 1 || x->num > 31) return error(400, "cycle_days must be 1-31");
    p.cycle_days = int(x->num);
  }
  if (const json::Value* x = v.get("starts")) {
    if (x->type != json::Value::Array || x->arr.size() > size_t(kStarts)) return error(400, "starts: up to 6 \"HH:MM\" times");
    std::vector<int> st;
    for (auto& e : x->arr) {
      int m;
      if (e.type != json::Value::String || !parse_hhmm(e.str, m)) return error(400, "start times look like \"07:00\"");
      for (int o : st)
        if (o == m) return error(400, "the same start time twice");
      st.push_back(m);
    }
    std::sort(st.begin(), st.end());
    std::lock_guard<std::mutex> g(mu_);
    if (pauses_[index].on) {   // paused: these are the times it will resume with; the controller keeps none
      pauses_[index].starts = st;
      st.clear();
      saved_paused = true;
    }
    for (int i = 0; i < kStarts; i++) p.starts[i] = i < int(st.size()) ? st[size_t(i)] : kNoStart;
  }
  if (const json::Value* x = v.get("run_times")) {
    if (x->type != json::Value::Array) return error(400, "run_times: [{\"zone\": n, \"seconds\": s}, ...]");
    for (auto& e : x->arr) {
      const json::Value* z = e.get("zone");
      const json::Value* sec = e.get("seconds");
      const json::Value* min = e.get("minutes");
      if (!z || !z->is_int()) return error(400, "each run time needs a zone");
      bool known = false;
      for (int a : s.zones) known |= a == int(z->num);
      if (!known) return error(400, "no such zone " + std::to_string(int(z->num)));
      double secs = sec && sec->type == json::Value::Number ? sec->num : min && min->type == json::Value::Number ? min->num * 60 : -1;
      if (secs < 0 || secs > 199 * 60) return error(400, "run times are 0-199 minutes");
      p.run_s[int(z->num) - 1] = uint32_t(secs);
    }
  }
  auto cmd = std::make_shared<Command>();
  cmd->type = CmdType::WriteProgram;
  cmd->prog = p;
  if (!c_.submit(cmd, 8000)) return error(cmd->error == "not connected to the controller" ? 503 : 409, cmd->error);
  if (saved_paused) save_state();
  reconcile_order();
  return {200, "application/json", "{\"ok\":true,\"programs\":" + programs_json() + "}"};
}

// PUT /api/order {"order": ["A", "B"]}: run B straight after A, from A's start times. [] or one program clears it.
Response Api::put_order(const std::string& body) {
  json::Value v;
  const json::Value* x = nullptr;
  if (!json::parse(body, v) || v.type != json::Value::Object || !(x = v.get("order")) || x->type != json::Value::Array)
    return error(400, "body needs {\"order\": [\"A\", \"B\"]}");
  std::vector<int> o;
  for (auto& e : x->arr) {
    if (e.type != json::Value::String || e.str.size() != 1) return error(400, "programs are \"A\" to \"D\"");
    int i = (e.str[0] & ~0x20) - 'A';
    if (i < 0 || i > 3) return error(400, "programs are \"A\" to \"D\"");
    if (std::find(o.begin(), o.end(), i) != o.end()) return error(400, "a program can only be in the order once");
    o.push_back(i);
  }
  if (o.size() < 2) o.clear();
  int own = 0;
  if (const json::Value* od = v.get("own_days")) {
    if (od->type != json::Value::Array) return error(400, "own_days: [\"B\"], programs in the order that keep their own days");
    for (auto& e : od->arr) {
      int i = e.type == json::Value::String && e.str.size() == 1 ? (e.str[0] & ~0x20) - 'A' : -1;
      if (i < 0 || i > 3) return error(400, "programs are \"A\" to \"D\"");
      if (std::find(o.begin() + (o.empty() ? 0 : 1), o.end(), i) != o.end()) own |= 1 << i;   // the first always keeps its own
    }
  }
  {
    std::lock_guard<std::mutex> g(mu_);
    order_ = o;
    own_days_ = own;
    order_problem_.clear();
  }
  save_state();
  reconcile_order();
  c_.touch();
  return {200, "application/json", "{\"ok\":true,\"programs\":" + programs_json() + "}"};
}

namespace {
// Minutes one program waters per start, after its seasonal adjust, rounded up.
int run_minutes(const Program& p) {
  uint64_t s = 0;
  for (int z = 0; z < kZoneSlots; z++) s += p.run_s[z];
  s = s * uint64_t(p.seasonal_pct) / 100;
  return int((s + 59) / 60);
}
}  // namespace

bool Api::reconcile_order() {
  std::lock_guard<std::mutex> rg(reconcile_mu_);
  std::vector<int> order;
  int own_days;
  Pause pz[4];
  {
    std::lock_guard<std::mutex> g(mu_);
    order = order_;
    own_days = own_days_;
    for (int i = 0; i < 4; i++) pz[i] = pauses_[i];
  }
  auto problem = [&](const std::string& why) {
    bool changed;
    {
      std::lock_guard<std::mutex> g(mu_);
      changed = order_problem_ != why;
      order_problem_ = why;
    }
    if (changed) c_.touch();
    return why.empty();
  };
  if (order.size() < 2) return problem("");
  Status s = c_.status();
  if (s.programs.size() < 4) return false;   // not read yet; the keeper tries again after the next read

  const Program& first = s.programs[size_t(order[0])];
  std::vector<int> cur;   // for each of the first program's starts: when the next program can begin
  if (pz[order[0]].on) cur = pz[order[0]].starts;
  else for (int st : first.starts) if (st < kNoStart) cur.push_back(st);
  std::sort(cur.begin(), cur.end());
  if (cur.empty()) return problem("Program " + std::string(1, char('A' + order[0])) + " has no start time, so nothing after it runs");
  if (!pz[order[0]].on) for (int& m : cur) m += run_minutes(first);   // a paused program takes no time

  bool saved = false;
  for (size_t k = 1; k < order.size(); k++) {
    int idx = order[size_t(k)];
    Program p = s.programs[size_t(idx)];
    for (int m : cur)
      if (m >= kNoStart) return problem("The run order goes past midnight, so Program " + std::string(1, char('A' + idx)) + " would start on the next day");
    // days follow the first program, unless this one keeps its own (e.g. beds twice a week after a daily lawn)
    bool same_days = true;
    if (!(own_days & (1 << idx))) {
      same_days = p.mode == first.mode && p.cycle_days == first.cycle_days;
      for (int d = 0; d < 7; d++) same_days &= p.days[d] == first.days[d];
      p.mode = first.mode;
      p.cycle_days = first.cycle_days;
      for (int d = 0; d < 7; d++) p.days[d] = first.days[d];
    }
    if (pz[idx].on) {   // paused: its times wait on the module; the controller keeps none
      if (pz[idx].starts != cur) {
        std::lock_guard<std::mutex> g(mu_);
        pauses_[idx].starts = cur;
        saved = true;
      }
      if (!same_days) {
        auto cmd = std::make_shared<Command>();
        cmd->type = CmdType::WriteProgram;
        cmd->prog = p;
        if (!c_.submit(cmd, 8000)) return problem("Couldn't update Program " + std::string(1, char('A' + idx)) + ": " + cmd->error);
      }
      continue;
    }
    std::vector<int> have;
    for (int st : p.starts) if (st < kNoStart) have.push_back(st);
    std::sort(have.begin(), have.end());
    if (have != cur || !same_days) {
      for (int i = 0; i < kStarts; i++) p.starts[i] = i < int(cur.size()) ? cur[size_t(i)] : kNoStart;
      auto cmd = std::make_shared<Command>();
      cmd->type = CmdType::WriteProgram;
      cmd->prog = p;
      if (!c_.submit(cmd, 8000)) return problem("Couldn't update Program " + std::string(1, char('A' + idx)) + ": " + cmd->error);
    }
    for (int& m : cur) m += run_minutes(p);
  }
  if (saved) save_state();
  return problem("");
}

void Api::start_order_keeper() {
  std::thread([this] {
    uint64_t seen = 0;
    for (;;) {
      std::this_thread::sleep_for(std::chrono::seconds(1));
      uint64_t r = c_.status().programs_read_ms;
      if (r == 0 || r == seen) continue;
      seen = r;
      bool any;
      {
        std::lock_guard<std::mutex> g(mu_);
        any = order_.size() > 1;
      }
      if (any) reconcile_order();
    }
  }).detach();
}

// Writes just the start times of one program, leaving everything else as the controller has it.
bool Api::write_starts(int index, const std::vector<int>& starts, std::string& err) {
  Status s = c_.status();
  if (index >= int(s.programs.size())) { err = "programs not read from the controller yet"; return false; }
  Program p = s.programs[size_t(index)];
  for (int i = 0; i < kStarts; i++) p.starts[i] = i < int(starts.size()) ? starts[size_t(i)] : kNoStart;
  auto cmd = std::make_shared<Command>();
  cmd->type = CmdType::WriteProgram;
  cmd->prog = p;
  if (!c_.submit(cmd, 8000)) { err = cmd->error; return false; }
  return true;
}

// POST /api/programs/{A-D}/pause {"note": "leak on zone 3", "starts": ["07:50"]}: both optional. Saves the
// start times here and clears them on the controller. "starts" is for a program whose times were already
// removed by hand, so it can still resume to something.
Response Api::pause_program(int index, const std::string& body) {
  Status s = c_.status();
  if (index >= int(s.programs.size())) return error(503, "programs not read from the controller yet");
  std::string note;
  json::get_string(body, "note", note);
  if (note.size() > 80) return error(400, "the note is 80 characters max");
  for (char& ch : note) if (ch == '\t' || ch == '\n' || ch == '\r') ch = ' ';
  std::vector<int> keep;
  for (int st : s.programs[size_t(index)].starts) if (st < kNoStart) keep.push_back(st);
  json::Value v;
  if (json::parse(body, v) && v.type == json::Value::Object)
    if (const json::Value* x = v.get("starts")) {
      if (x->type != json::Value::Array || x->arr.size() > size_t(kStarts)) return error(400, "starts: up to 6 \"HH:MM\" times");
      keep.clear();
      for (auto& e : x->arr) {
        int m;
        if (e.type != json::Value::String || !parse_hhmm(e.str, m)) return error(400, "start times look like \"07:00\"");
        if (std::find(keep.begin(), keep.end(), m) == keep.end()) keep.push_back(m);
      }
      std::sort(keep.begin(), keep.end());
    }
  bool was_paused;
  {
    std::lock_guard<std::mutex> g(mu_);
    was_paused = pauses_[index].on;
    if (was_paused) {   // already paused: just update the note (and times, if given)
      pauses_[index].note = note;
      if (v.type == json::Value::Object && v.get("starts")) pauses_[index].starts = keep;
    }
  }
  if (!was_paused) {
    std::string err;
    if (!write_starts(index, {}, err)) return error(err == "not connected to the controller" ? 503 : 409, err);
    std::lock_guard<std::mutex> g(mu_);
    pauses_[index] = {true, keep, clock_ ? clock_() : int64_t(time(nullptr)), note};
  }
  save_state();
  reconcile_order();
  return {200, "application/json", "{\"ok\":true,\"programs\":" + programs_json() + "}"};
}

// POST /api/programs/{A-D}/resume {"starts": ["07:50"]}: optional; puts the saved times back otherwise.
Response Api::resume_program(int index, const std::string& body) {
  std::vector<int> starts;
  {
    std::lock_guard<std::mutex> g(mu_);
    if (!pauses_[index].on) return error(409, "this program isn't paused");
    starts = pauses_[index].starts;
  }
  json::Value v;
  if (json::parse(body, v) && v.type == json::Value::Object)
    if (const json::Value* x = v.get("starts")) {
      if (x->type != json::Value::Array || x->arr.size() > size_t(kStarts)) return error(400, "starts: up to 6 \"HH:MM\" times");
      starts.clear();
      for (auto& e : x->arr) {
        int m;
        if (e.type != json::Value::String || !parse_hhmm(e.str, m)) return error(400, "start times look like \"07:00\"");
        if (std::find(starts.begin(), starts.end(), m) == starts.end()) starts.push_back(m);
      }
      std::sort(starts.begin(), starts.end());
    }
  if (starts.empty()) return error(400, "this program had no start times when it was paused; say when it should start: {\"starts\": [\"07:00\"]}");
  std::string err;
  if (!write_starts(index, starts, err)) return error(err == "not connected to the controller" ? 503 : 409, err);
  {
    std::lock_guard<std::mutex> g(mu_);
    pauses_[index] = {};
  }
  save_state();
  reconcile_order();
  return {200, "application/json", "{\"ok\":true,\"programs\":" + programs_json() + "}"};
}


// ---------------------------------------------------------------- access (keys, not accounts)

void Api::set_activity_store(std::function<std::string()> load, std::function<void(const std::string&)> append) {
  activity_append_ = [this, append = std::move(append)](const std::string& l) {
    std::lock_guard<std::mutex> g(store_mu_);
    if (!restored_) append(l);
  };
  std::istringstream in(load());
  std::string line;
  while (std::getline(in, line)) {
    size_t a = line.find('\t'), b = a == std::string::npos ? a : line.find('\t', a + 1);
    if (b == std::string::npos) continue;
    activity_.push_back({std::strtoll(line.c_str(), nullptr, 10), line.substr(a + 1, b - a - 1), line.substr(b + 1)});
    if (activity_.size() > 200) activity_.pop_front();
  }
}

void Api::set_history_store(std::function<std::string()> load, std::function<void(const std::string&)> append) {
  history_append_ = [this, append = std::move(append)](const std::string& l) {
    std::lock_guard<std::mutex> g(store_mu_);
    if (!restored_) append(l);
  };
  std::istringstream in(load());
  std::string line;
  while (std::getline(in, line)) {   // t \t seconds \t zone \t program \t source \t who
    std::vector<std::string> f;
    size_t a = 0;
    for (;;) { size_t b = line.find('\t', a); f.push_back(line.substr(a, b == std::string::npos ? b : b - a)); if (b == std::string::npos) break; a = b + 1; }
    if (f.size() < 5) continue;
    history_.push_back({std::strtoll(f[0].c_str(), nullptr, 10), std::atoi(f[1].c_str()), std::atoi(f[2].c_str()), f[3], f[4], f.size() > 5 ? f[5] : ""});
    if (history_.size() > 4000) history_.pop_front();
  }
}

// A program at one of its start times is the schedule; a manual run, or a program at any other time, was
// started at the controller. (Runs started through the API are caught before this.) Call with mu_ held.
std::string Api::run_source(const std::string& prog, int64_t started, const Status& s) {
  if (prog == "manual" || prog.empty()) return "controller";
  int p = prog[0] - 'A';
  if (p < 0 || p >= int(s.programs.size()) || (p < 4 && pauses_[p].on)) return "controller";
  time_t tt = time_t(started);
  struct tm lt;
  localtime_r(&tt, &lt);
  int m = lt.tm_hour * 60 + lt.tm_min;
  for (int st : s.programs[size_t(p)].starts)
    if (st < kNoStart && (m - st + 1440) % 1440 <= 3) return "schedule";
  // a later program in a run order starts when the one before finishes: part of the same scheduled run
  if (open_run_.zone == 0 && !history_.empty() && history_.back().source == "schedule" && started - (history_.back().t + history_.back().seconds) <= 120)
    return "schedule";
  return "controller";
}

void Api::history_tick() {
  Status s = c_.status();
  if (!s.connected) return;
  int64_t now = clock_ ? clock_() : int64_t(time(nullptr));
  // The zone comes from the active bits (3F); the program from the queue (3B), which the module reads
  // separately and can lag a poll behind. Go by the zone, and fill in the program when the queue catches up.
  int zone = s.active.empty() ? 0 : s.active[0];
  bool queue_knows = zone && !s.queue.empty() && s.queue.front().zone == zone;
  std::string prog = queue_knows ? program_name(s.queue.front().program) : "manual";
  RunEntry done;
  {
    std::lock_guard<std::mutex> g(mu_);
    if (zone == open_run_.zone) {
      if (zone && queue_knows && prog != open_run_.program) {   // the queue caught up: same run, now we know the program
        open_run_.program = prog;
        if (run_source_ != "app") run_source_ = open_run_.source = run_source(prog, open_run_.t, s);
      }
      return;
    }
    if (open_run_.zone) {
      done = open_run_;
      done.seconds = int(std::max<int64_t>(1, now - open_run_.t));
      history_.push_back(done);
      if (history_.size() > 4000) history_.pop_front();
      auto f = flow_lpm_.find(done.zone);
      if (f != flow_lpm_.end()) water_total_l_ += f->second * done.seconds / 60.0;
    }
    if (zone && !in_run_) {
      // a new run: who or what started it?
      in_run_ = true;
      run_who_.clear();
      if (last_cmd_t_ && now - last_cmd_t_ <= 60) { run_source_ = "app"; run_who_ = last_cmd_who_; }
      else run_source_ = run_source(prog, now, s);
    }
    if (!zone) in_run_ = false;
    open_run_ = zone ? RunEntry{now, 0, zone, prog, run_source_, run_who_} : RunEntry{};
  }
  // alerts: a run starting is worth a notification; every change moves the Lock Screen card
  bool run_began = zone && !done.zone;
  if (zone) {
    std::lock_guard<std::mutex> g(mu_);
    if (run_began) last_run_start_ = now;
  }
  if (run_began) {
    std::string what = prog == "manual" ? zone_name(zone) : "Program " + prog;
    int pi = prog.size() == 1 ? prog[0] - 'A' : -1;
    {
      std::lock_guard<std::mutex> g(mu_);
      if (pi >= 0 && pi < 4 && !pnames_[pi].empty()) what = pnames_[pi];
    }
    int64_t end = now;
    for (const QueueEntry& q : s.queue) end += q.remaining_s;
    time_t te = time_t(end);
    struct tm le;
    localtime_r(&te, &le);
    char hm[16];
    snprintf(hm, sizeof hm, "%d:%02d", le.tm_hour, le.tm_min);
    // the phone rewrites the time from "ends" in its own format (12 or 24 h); this text is for older apps
    alert("started", what + " started", std::string("Done about ") + hm + ".", end);
    mqtt_event("started", "\"zone\":" + std::to_string(zone) + ",\"name\":" + json::str(what) + ",\"program\":" + json::str(prog) +
                              ",\"source\":" + json::str(run_source_) + ",\"ends\":" + std::to_string(end));
  }
  if (!zone && done.zone) {
    mqtt_event("finished", "\"zone\":" + std::to_string(done.zone) + ",\"program\":" + json::str(done.program));
    // a visible "finished" too: it says the run is over, and wakes the app (when iOS lets it) to end the Lock Screen
    // card early if the run was cut short. (Cards also end themselves at the planned end: ios LiveActivities.swift.)
    std::string what = done.program == "manual" || done.program.empty() ? zone_name(done.zone) : "Program " + done.program;
    int pi = done.program.size() == 1 ? done.program[0] - 'A' : -1;
    int64_t began;
    {
      std::lock_guard<std::mutex> g(mu_);
      if (pi >= 0 && pi < 4 && !pnames_[pi].empty()) what = pnames_[pi];
      began = last_run_start_;
    }
    int mins = began > 0 && now > began ? int((now - began + 30) / 60) : 0;
    alert("finished", what + " finished", mins > 0 ? "Watered for " + std::to_string(mins) + " min." : "Done.");
  }
  if (zone || done.zone) tick_card(s, zone != 0);
  if (done.zone && history_append_) {
    std::string w = done.who;
    for (char& ch : w) if (ch == '\t' || ch == '\n') ch = ' ';
    history_append_(std::to_string(done.t) + "\t" + std::to_string(done.seconds) + "\t" + std::to_string(done.zone) + "\t" + done.program + "\t" +
                    done.source + "\t" + w + "\n");
  }
  if (done.zone) {
    save_state();   // the water meter total
    c_.touch();
  }
}

void Api::start_history() {
  std::thread([this] {
    for (;;) {
      std::this_thread::sleep_for(std::chrono::seconds(1));
      history_tick();
      alerts_tick();
      clock_tick();
      dry_tick();
    }
  }).detach();
}

std::string Api::history_json(int days) {
  int64_t now = clock_ ? clock_() : int64_t(time(nullptr));
  int64_t since = now - int64_t(days) * 86400;
  std::ostringstream o;
  o << "{\"runs\":[";
  std::lock_guard<std::mutex> g(mu_);
  bool first = true;
  auto one = [&](const RunEntry& e, bool running) {
    if (e.t < since) return;
    auto f = flow_lpm_.find(e.zone);
    int secs = running ? int(std::max<int64_t>(1, now - e.t)) : e.seconds;
    o << (first ? "" : ",") << "{\"t\":" << e.t << ",\"s\":" << secs << ",\"zone\":" << e.zone
      << ",\"program\":" << json::str(e.program) << ",\"source\":" << json::str(e.source) << ",\"who\":" << json::str(e.who);
    if (f != flow_lpm_.end()) { char b[32]; snprintf(b, sizeof b, "%.1f", f->second * secs / 60.0); o << ",\"litres\":" << b; }
    if (running) o << ",\"running\":true";
    o << "}";
    first = false;
  };
  for (const RunEntry& e : history_) one(e, false);
  if (open_run_.zone) one(open_run_, true);
  o << "],\"days\":" << days << "}";
  return o.str();
}

// ---- alerts

namespace { std::string random_hex(int bytes); }

void Api::enqueue(const AlertMsg& m) {
  int64_t now = clock_ ? clock_() : int64_t(time(nullptr));
  std::lock_guard<std::mutex> g(mu_);
  for (auto& d : dests_) {
    if (m.type == "Alert" && (m.kind == "started" || m.kind == "finished") && !d.started) continue;   // "every watering"
    outbox_.push_back({d.id, m, now, 0});
  }
  while (outbox_.size() > 200) outbox_.pop_front();
}

void Api::alert(const std::string& kind, const std::string& title, const std::string& body, int64_t ends,
                const std::map<std::string, std::string>& extra) {
  int64_t now = clock_ ? clock_() : int64_t(time(nullptr));
  AlertMsg m;
  m.type = "Alert";
  m.kind = kind;
  std::string cname = module_name();
  m.text = {{"kind", kind}, {"title", cname + ": " + title}, {"body", body}, {"controllerID", id_}, {"controllerName", cname}};
  m.num = {{"at", now}};
  if (ends) m.num["ends"] = ends;
  for (auto& kv : extra) m.text[kv.first] = kv.second;
  {
    std::lock_guard<std::mutex> g(mu_);
    recent_alerts_.push_back({now, m});
    if (recent_alerts_.size() > 30) recent_alerts_.pop_front();
  }
  if (kind != "started" && kind != "finished") log("Alert", title + (body.empty() ? "" : ": " + body));   // runs are in the history already
  enqueue(m);
}

// A silent update that moves the Lock Screen card: what's watering now and when the run ends. `skipped`:
// a scheduled run won't happen (weather), so the phone can cancel the card it scheduled for it.
void Api::tick_card(const Status& s, bool running, bool skipped) {
  AlertMsg m;
  m.type = "Tick";
  m.kind = "run";
  int64_t now = clock_ ? clock_() : int64_t(time(nullptr));
  m.text = {{"controllerID", id_}, {"controllerName", module_name()}};
  m.num = {{"at", now}, {"running", running ? 1 : 0}};
  if (skipped) m.num["skipped"] = 1;
  if (running && !s.queue.empty()) {
    int64_t t = now;
    int64_t started = 0;   // the zone watering now began then: its step starts there, not now
    {
      std::lock_guard<std::mutex> g(mu_);
      if (open_run_.zone == s.queue.front().zone) started = open_run_.t;
    }
    std::string steps;   // zone:name:start:end;... the app rebuilds the card's plan from this
    for (const QueueEntry& q : s.queue) {
      int64_t e = t + q.remaining_s;
      std::string nm = zone_name(q.zone);
      for (char& c : nm) if (c == ':' || c == ';') c = ' ';
      int64_t from = (steps.empty() && started && started < t) ? started : t;
      steps += std::to_string(q.zone) + ":" + nm + ":" + std::to_string(from) + ":" + std::to_string(e) + ";";
      t = e;
    }
    m.text["steps"] = steps;
    m.text["program"] = program_name(s.queue.front().program);
    m.num["runEnd"] = t;
  }
  enqueue(m);
}

void Api::alerts_tick() {
  Status s = c_.status();
  int64_t now = clock_ ? clock_() : int64_t(time(nullptr));
  // the controller can't be reached (the module is up; it says so after 10 minutes, and when it's back)
  if (!s.connected) {
    if (!unreachable_since_) unreachable_since_ = now;
    if (!unreachable_alerted_ && now - unreachable_since_ >= 10 * 60) {
      unreachable_alerted_ = true;
      alert("unreachable", "can't reach the controller", "The module hasn't heard from the controller for 10 minutes. Is it powered, and is the module plugged in?");
    }
    return;
  }
  if (unreachable_alerted_) alert("reachable", "the controller is back", "");
  unreachable_since_ = 0;
  unreachable_alerted_ = false;
  // the dial left on OFF: nothing scheduled will run
  if (!s.dial_auto) {
    if (!dial_off_since_) dial_off_since_ = now;
    if (!dial_alerted_ && now - dial_off_since_ >= 60 * 60) {
      dial_alerted_ = true;
      alert("dial_off", "the dial has been on OFF for an hour", "Nothing scheduled will water until it's back on AUTO.");
    }
  } else {
    dial_off_since_ = 0;
    dial_alerted_ = false;
  }
  // a scheduled watering that didn't start: 10 minutes after the day's first start, nothing ran
  int day = 0, first = first_start_today(now, day);
  time_t tt = time_t(now);
  struct tm lt;
  localtime_r(&tt, &lt);
  int m = lt.tm_hour * 60 + lt.tm_min;
  if (first >= 0 && m >= first + 10 && m < first + 60 && !(missed_checked_day_ == day && missed_checked_start_ == first)) {
    missed_checked_day_ = day;
    missed_checked_start_ = first;
    int64_t due = now - int64_t(m - first) * 60 - lt.tm_sec;
    bool ran;
    {
      std::lock_guard<std::mutex> g(mu_);
      ran = last_run_start_ >= due - 120 || open_run_.zone != 0;
    }
    if (!ran && s.rain_delay_days == 0 && s.dial_auto) {
      char hm[16];
      snprintf(hm, sizeof hm, "%d:%02d", first / 60, first % 60);
      alert("missed", std::string("watering due at ") + hm + " didn't start",
            "The controller should have started by now. Check it's on AUTO and its clock is right.");
    }
  }
}

int Api::send_alerts() {
  int64_t now = clock_ ? clock_() : int64_t(time(nullptr));
  int sent = 0;
  for (;;) {
    Pending p;
    AlertDest d;
    {
      std::lock_guard<std::mutex> g(mu_);
      if (outbox_.empty() || !post_) return sent;
      p = outbox_.front();
      outbox_.pop_front();
      auto it = std::find_if(dests_.begin(), dests_.end(), [&](const AlertDest& x) { return x.id == p.dest; });
      if (it == dests_.end()) continue;
      d = *it;
    }
    if (p.msg.type == "Tick" && now - p.at > 10 * 60) continue;   // a stale card update is no use
    int status = 0;
    std::string reply, err;
    bool ok = post_("api.apple-cloudkit.com", cloudkit_path(d), cloudkit_body(p.msg, d, random_hex(16), random_bytes(12)), status, reply, err);
    std::string why = !ok ? err : status == 200 && reply.find("\"serverErrorCode\"") == std::string::npos ? "" :
                      status == 421 || reply.find("AUTHENTICATION_REQUIRED") != std::string::npos ? "the phone's iCloud sign-in for alerts has lapsed: open Lawnbreak on it once" :
                      "iCloud said " + std::to_string(status) + ": " + reply.substr(0, 160);
    {
      std::lock_guard<std::mutex> g(mu_);
      auto it = std::find_if(dests_.begin(), dests_.end(), [&](const AlertDest& x) { return x.id == p.dest; });
      if (it != dests_.end()) {
        if (why.empty()) { it->last_ok = now; it->last_error.clear(); }
        else it->last_error = why;
      }
      // network trouble: try again later (a few times); a lapsed sign-in waits for the phone to refresh it
      if (!why.empty() && !ok && p.tries < 5) { p.tries++; outbox_.push_front(p); return sent; }
    }
    if (why.empty()) sent++;
  }
}

void Api::start_alerts() {
  std::thread([this] {
    for (;;) {
      std::this_thread::sleep_for(std::chrono::seconds(2));
      send_alerts();
    }
  }).detach();
}

// GET /api/alerts: who's signed up (never the tokens) and recent alerts. PUT /api/alerts/icloud: sign this
// phone's iCloud up (or refresh its token). DELETE /api/alerts/icloud/{id}: sign off. POST /api/alerts/test.
Response Api::alerts_route(const std::string& method, const std::vector<std::string>& p, const std::string& body, const std::string& who_id) {
  if (method == "GET" && p.size() == 2) {
    std::lock_guard<std::mutex> g(mu_);
    std::string o = "{\"destinations\":[";
    for (size_t i = 0; i < dests_.size(); i++) {
      const AlertDest& d = dests_[i];
      o += std::string(i ? "," : "") + "{\"id\":" + json::str(d.id) + ",\"name\":" + json::str(d.name) + ",\"env\":" + json::str(d.env) +
           ",\"started\":" + (d.started ? "true" : "false") + ",\"last_ok\":" + std::to_string(d.last_ok) + ",\"last_error\":" + json::str(d.last_error) + "}";
    }
    o += "],\"recent\":[";
    bool first = true;
    for (auto it = recent_alerts_.rbegin(); it != recent_alerts_.rend(); ++it) {
      o += std::string(first ? "" : ",") + "{\"at\":" + std::to_string(it->first) + ",\"kind\":" + json::str(it->second.kind) +
           ",\"title\":" + json::str(it->second.text.at("title")) + ",\"body\":" + json::str(it->second.text.at("body")) + "}";
      first = false;
    }
    return {200, "application/json", o + "]}"};
  }
  if (method == "PUT" && p.size() == 3 && p[2] == "icloud") {
    AlertDest d;
    if (!json::get_string(body, "container", d.container) || !json::get_string(body, "env", d.env) ||
        !json::get_string(body, "api_token", d.api_token) || !json::get_string(body, "web_token", d.web_token))
      return error(400, "body needs container, env, api_token and web_token (and a name)");
    json::get_string(body, "name", d.name);
    std::string pub_hex, pub;
    if (!json::get_string(body, "alert_pub", pub_hex) || !from_hex(pub_hex, pub) || pub.size() != 64)
      return error(400, "body needs alert_pub: the phone's P-256 alert key, 128 hex (X||Y)");
    {
      std::lock_guard<std::mutex> g(mu_);
      if (!alert_key(box_priv_, pub, id_, d.key)) return error(400, "alert_pub isn't a valid P-256 key");
    }
    bool started = true;
    json::get_bool(body, "started", started);
    d.started = started;
    std::string phone;
    json::get_string(body, "phone", phone);   // unclaimed controllers: the phone says who it is
    d.id = !who_id.empty() ? who_id : phone.substr(0, 16);
    if (d.id.empty()) return error(400, "body needs \"phone\": this phone's key id");
    // one sign-up per Apple ID: iCloud delivers to every device on it, so alerts sent per device arrived twice on
    // each, half of them sealed for the other device. The app sends an id derived from the Apple ID as "dest".
    std::string dest, signer = d.id;
    if (json::get_string(body, "dest", dest)) {
      if (dest.size() < 8 || dest.size() > 40 || dest.find_first_not_of("0123456789abcdef") != std::string::npos)
        return error(400, "dest is 8 to 40 lowercase hex");
      d.id = dest;
    }
    if (d.env != "development" && d.env != "production") return error(400, "env is development or production");
    if (d.container.rfind("iCloud.", 0) != 0 || d.container.size() > 80) return error(400, "container looks like iCloud.com.example.app");
    for (std::string* s : {&d.name, &d.api_token, &d.web_token, &d.container})
      for (char& ch : *s) if (ch == '\t' || ch == '\n' || ch == '\r') ch = ' ';
    if (d.name.size() > 40) d.name.resize(40);
    {
      std::lock_guard<std::mutex> g(mu_);
      auto it = std::find_if(dests_.begin(), dests_.end(), [&](const AlertDest& x) { return x.id == d.id; });
      std::string by = it != dests_.end() ? it->by : "";
      // joining someone's sign-up takes the same alert key (shared through iCloud Keychain by that person's devices
      // only): otherwise anyone with access could take over another person's alerts by naming their dest (listed
      // in GET /api/alerts). The owner may replace any.
      if (it != dests_.end() && ("," + by + ",").find("," + signer + ",") == std::string::npos && it->key != d.key) {
        bool owner = false;
        for (auto& x : auth_.grants()) if (x.id() == who_id && x.role == "owner") owner = true;
        if (!owner) return error(409, "that's another person's alert sign-up (or this device's alert key hasn't synced from your others yet: try again in a minute)");
      }
      if (("," + by + ",").find("," + signer + ",") == std::string::npos) by += (by.empty() ? "" : ",") + signer;
      d.by = by;
      if (it != dests_.end()) { d.last_ok = it->last_ok; *it = d; }
      else if (dests_.size() >= 20) return error(409, "20 phones are already signed up for alerts");
      else dests_.push_back(d);
    }
    save_state();
    return {200, "application/json", "{\"ok\":true,\"id\":" + json::str(d.id) + "}"};
  }
  if (method == "DELETE" && p.size() == 4 && p[2] == "icloud") {
    bool own = false;   // this device signed up for it (its own id, or its Apple ID's)
    {
      std::lock_guard<std::mutex> g(mu_);
      for (auto& x : dests_)
        if (x.id == p[3] && ("," + x.by + ",").find("," + who_id + ",") != std::string::npos) own = true;
    }
    if (!who_id.empty() && p[3] != who_id && !own) {   // others' sign-ups: the owner only
      std::lock_guard<std::mutex> g(mu_);
      const Grant* gr = nullptr;
      for (auto& x : auth_.grants()) if (x.id() == who_id) gr = &x;
      if (!gr || gr->role != "owner") return error(403, "you can only sign your own phone off");
    }
    {
      std::lock_guard<std::mutex> g(mu_);
      size_t n0 = dests_.size();
      dests_.erase(std::remove_if(dests_.begin(), dests_.end(), [&](const AlertDest& x) { return x.id == p[3]; }), dests_.end());
      if (dests_.size() == n0) return error(404, "not signed up");
    }
    save_state();
    return {200, "application/json", "{\"ok\":true}"};
  }
  if (method == "POST" && p.size() == 3 && p[2] == "test") {
    alert("test", "test alert", "If this reached your phone, alerts work.");
    return {200, "application/json", "{\"ok\":true}"};
  }
  return error(404, "not found");
}

// ---- local watering rules

std::string Api::rules_json() {
  std::lock_guard<std::mutex> g(mu_);
  return "{\"label\":" + json::str(rules_.label) + ",\"days\":" + json::str(rules_.days) + ",\"weekdays\":" + std::to_string(rules_.weekdays) +
         ",\"no_from\":" + std::to_string(rules_.no_from) + ",\"no_to\":" + std::to_string(rules_.no_to) + "}";
}

// PUT /api/rules {"label","days":"any|weekdays|odd|even","weekdays":bits,"no_from":min,"no_to":min}: any may be left out.
Response Api::rules_route(const std::string& method, const std::string& body) {
  if (method == "GET") return {200, "application/json", rules_json()};
  if (method != "PUT") return error(405, "GET or PUT");
  json::Value v;
  if (!json::parse(body, v) || v.type != json::Value::Object) return error(400, "body must be a JSON object");
  Rules r;
  {
    std::lock_guard<std::mutex> g(mu_);
    r = rules_;
  }
  if (const json::Value* x = v.get("label")) {
    if (x->type != json::Value::String || x->str.size() > 60) return error(400, "label: up to 60 characters");
    r.label = x->str;
    for (char& ch : r.label) if (ch == '\t' || ch == '\n' || ch == '\r') ch = ' ';
  }
  if (const json::Value* x = v.get("days")) {
    if (x->type != json::Value::String || (x->str != "any" && x->str != "weekdays" && x->str != "odd" && x->str != "even"))
      return error(400, "days: any, weekdays, odd or even");
    r.days = x->str;
  }
  if (const json::Value* x = v.get("weekdays")) {
    if (!x->is_int() || x->num < 0 || x->num > 127) return error(400, "weekdays: bits, Sunday = 1");
    r.weekdays = int(x->num);
  }
  for (auto [k, out] : {std::pair<const char*, int*>{"no_from", &r.no_from}, {"no_to", &r.no_to}})
    if (const json::Value* x = v.get(k)) {
      if (!x->is_int() || x->num < -1 || x->num > 1439) return error(400, "no_from / no_to: minutes after midnight, or -1");
      *out = int(x->num);
    }
  if (r.days == "weekdays" && r.weekdays == 0) return error(400, "pick at least one allowed weekday");
  if ((r.no_from < 0) != (r.no_to < 0) || (r.no_from >= 0 && r.no_from == r.no_to)) return error(400, "a no-watering window needs a start and a different end");
  {
    std::lock_guard<std::mutex> g(mu_);
    rules_ = r;
  }
  save_state();
  c_.touch();
  return {200, "application/json", rules_json()};
}

// ---- weather skip

Response Api::weather_route(const std::string& method, const std::vector<std::string>& p, const std::string& body) {
  if (method == "GET" && p.size() == 2) return {200, "application/json", weather_json()};
  if (method == "POST" && p.size() == 3 && p[2] == "check") {   // what would it decide right now? (changes nothing)
    WeatherDecision d;
    std::string err;
    if (!check_weather(d, err)) return error(503, err);
    return {200, "application/json", weather_json()};
  }
  if (method == "PUT" && p.size() == 2) {
    json::Value v;
    if (!json::parse(body, v) || v.type != json::Value::Object) return error(400, "body must be a JSON object");
    WeatherConfig c;
    {
      std::lock_guard<std::mutex> g(mu_);
      c = weather_;
    }
    auto num = [&](const char* k, double lo, double hi, double& out) -> bool {
      const json::Value* x = v.get(k);
      if (!x) return true;
      if (x->type != json::Value::Number || x->num < lo || x->num > hi) return false;
      out = x->num;
      return true;
    };
    if (!num("lat", -90, 90, c.lat) || !num("lon", -180, 180, c.lon) || !num("rain_mm", 0, 100, c.rain_mm) ||
        !num("freeze_c", -20, 15, c.freeze_c) || !num("wind_kmh", 0, 150, c.wind_kmh))
      return error(400, "lat -90..90, lon -180..180, rain_mm 0..100, freeze_c -20..15, wind_kmh 0..150");
    c.lat = std::round(c.lat * 100) / 100;   // about 1 km: all the weather needs, and all we send
    c.lon = std::round(c.lon * 100) / 100;
    if (const json::Value* x = v.get("enabled")) {
      if (x->type != json::Value::Bool) return error(400, "enabled is true or false");
      c.enabled = x->b;
    }
    if (c.enabled && !c.configured()) return error(400, "set a location first (lat, lon)");
    {
      std::lock_guard<std::mutex> g(mu_);
      weather_ = c;
    }
    save_state();
    return {200, "application/json", weather_json()};
  }
  return error(405, "GET, PUT, or POST /api/weather/check");
}

bool Api::check_weather(WeatherDecision& d, std::string& err) {
  WeatherConfig c;
  {
    std::lock_guard<std::mutex> g(mu_);
    c = weather_;
  }
  if (!c.configured()) { err = "no location set"; return false; }
  if (!fetch_) { err = "this module can't reach the internet for weather"; return false; }
  std::string body, err2;
  Forecast f;
  int64_t now = clock_ ? clock_() : int64_t(time(nullptr));
  bool ok = fetch_("api.open-meteo.com", open_meteo_path(c), body, err) && parse_open_meteo(body, f);
  if (!ok) {   // Open-Meteo didn't answer (or made no sense): MET Norway has the forecast, if not the rain already fallen
    if (err.empty()) err = "Open-Meteo sent something unexpected";
    body.clear();
    ok = fetch_("api.met.no", met_no_path(c), body, err2) && parse_met_no(body, f);
    if (!ok) err = err + "; MET Norway: " + (err2.empty() ? "sent something unexpected" : err2);
  }
  if (ok) {
    d = decide(c, f, now);
    if (!d.ok) { ok = false; err = "the forecast doesn't cover now"; }
  }
  std::lock_guard<std::mutex> g(mu_);
  last_wx_at_ = now;
  last_wx_error_ = ok ? "" : err;
  if (ok) last_wx_ = d;
  return ok;
}

std::string Api::weather_json() {
  std::lock_guard<std::mutex> g(mu_);
  char b[512];
  snprintf(b, sizeof b,
           "{\"enabled\":%s,\"lat\":%.2f,\"lon\":%.2f,\"rain_mm\":%.1f,\"freeze_c\":%.1f,\"wind_kmh\":%.1f,\"can_fetch\":%s,"
           "\"last\":{\"at\":%lld,\"ok\":%s,\"skip\":%s,\"knows_past\":%s,\"rain_past\":%.1f,\"rain_next\":%.1f,\"min_temp\":%.1f,\"max_wind\":%.1f",
           weather_.enabled ? "true" : "false", weather_.lat, weather_.lon, weather_.rain_mm, weather_.freeze_c, weather_.wind_kmh,
           fetch_ ? "true" : "false", (long long)last_wx_at_, last_wx_error_.empty() && last_wx_at_ ? "true" : "false",
           last_wx_.skip ? "true" : "false", last_wx_.knows_past ? "true" : "false", last_wx_.rain_past, last_wx_.rain_next, last_wx_.min_temp, last_wx_.max_wind);
  return std::string(b) + ",\"reason\":" + json::str(last_wx_.reason) + ",\"source\":" + json::str(last_wx_.source) + ",\"error\":" + json::str(last_wx_error_) +
         ",\"action\":" + json::str(last_wx_action_) + "}}";
}

// Minutes after midnight of the first scheduled start today (local time), or -1; `day` is yyyymmdd.
int Api::first_start_today(int64_t now, int& day) {
  time_t tt = time_t(now);
  struct tm lt;
  localtime_r(&tt, &lt);
  day = (lt.tm_year + 1900) * 10000 + (lt.tm_mon + 1) * 100 + lt.tm_mday;
  Status s = c_.status();
  int first = -1;
  for (const Program& q : s.programs) {
    const Program p = as_planned(q, now);
    bool runs = false, any_zone = false;
    for (int z = 0; z < kZoneSlots; z++) any_zone |= p.run_s[z] > 0;
    switch (p.mode) {
      case 0: runs = p.days[lt.tm_wday]; break;              // custom days
      case 1: runs = p.days_left == 0; break;                 // every N days: due today
      case 2: runs = lt.tm_mday % 2 == 1 && lt.tm_mday != 31; break;   // odd
      case 3: runs = lt.tm_mday % 2 == 0; break;              // even
    }
    if (!runs || !any_zone) continue;
    for (int st : p.starts) if (st < kNoStart && (first < 0 || st < first)) first = st;
  }
  return first;
}

void Api::weather_tick() {
  WeatherConfig c;
  {
    std::lock_guard<std::mutex> g(mu_);
    c = weather_;
  }
  if (!c.enabled || !c.configured()) return;
  int64_t now = clock_ ? clock_() : int64_t(time(nullptr));
  int day = 0;
  int first = first_start_today(now, day);
  if (first < 0) return;
  time_t tt = time_t(now);
  struct tm lt;
  localtime_r(&tt, &lt);
  int m = lt.tm_hour * 60 + lt.tm_min;
  if (m < first - 30 || m >= first) return;   // check in the half hour before the first watering
  {
    std::lock_guard<std::mutex> g(mu_);
    if (last_wx_day_ == day) return;
    if (last_wx_try_ && now - last_wx_try_ < 5 * 60) return;   // a failed try: again in 5 minutes
    last_wx_try_ = now;
  }
  WeatherDecision d;
  std::string err, action;
  Status s = c_.status();
  bool got = check_weather(d, err);
  if (!got && m < first - 5) return;   // there's still time for another try
  {
    std::lock_guard<std::mutex> g(mu_);
    last_wx_day_ = day;
    last_wx_try_ = 0;
  }
  if (!got) {
    action = "Couldn't check the weather (" + err + "), so watering goes ahead";
  } else if (!d.skip) {
    action = "";   // nothing to say: watering as planned
  } else if (s.rain_delay_days > 0) {
    action = "Weather says skip (" + d.reason + "); a rain delay is already set";
  } else if (s.dial_auto == false) {
    action = "Weather says skip (" + d.reason + "); the dial is off anyway";
  } else {
    auto cmd = std::make_shared<Command>();
    cmd->type = CmdType::RainDelay;
    cmd->a = 1;
    action = c_.submit(cmd, 8000) ? "Skipped today's watering: " + d.reason
                                  : "Weather says skip (" + d.reason + ") but setting the rain delay failed: " + cmd->error;
    if (cmd->ok) {
      std::lock_guard<std::mutex> g(mu_);
      history_.push_back({now, 0, 0, "skip", "weather", d.reason});
      if (history_.size() > 4000) history_.pop_front();
    }
    if (cmd->ok && history_append_) history_append_(std::to_string(now) + "\t0\t0\tskip\tweather\t" + d.reason + "\n");
    if (cmd->ok) alert("weather", "skipping today's watering", d.reason);
    if (cmd->ok) tick_card(s, false, true);
    if (cmd->ok) mqtt_event("skipped", "\"reason\":" + json::str(d.reason));
  }
  {
    std::lock_guard<std::mutex> g(mu_);
    last_wx_action_ = action;
  }
  if (!action.empty()) log("Weather", action);
  c_.touch();
}

void Api::start_weather() {
  std::thread([this] {
    for (;;) {
      std::this_thread::sleep_for(std::chrono::seconds(30));
      weather_tick();
      smart_tick();
      feeding_tick();
    }
  }).detach();
}

void Api::log(const std::string& who, const std::string& what) {
  if (what.empty()) return;
  int64_t t = clock_ ? clock_() : int64_t(time(nullptr));
  std::string w = who, x = what;
  for (std::string* s : {&w, &x})
    for (char& c : *s)
      if (c == '\t' || c == '\n') c = ' ';
  {
    std::lock_guard<std::mutex> g(mu_);
    activity_.push_back({t, w, x});
    if (activity_.size() > 200) activity_.pop_front();
  }
  if (activity_append_) activity_append_(std::to_string(t) + "\t" + w + "\t" + x + "\n");
}

namespace {
// What a request needs: the permission, and a zone it touches (0 = none, -1 = the whole controller).
struct Need { Perm perm = Perm::View; int zone = 0; bool open = false; };

Need need_for(const std::string& m, const std::vector<std::string>& p) {
  Need n;
  if (p.empty()) { n.open = true; return n; }   // the built-in web page (its API calls are checked)
  if (p.size() < 2) return n;
  const std::string& r = p[1];
  if (m == "GET" && r == "info") { n.open = true; return n; }
  if (r == "claim" || (r == "invites" && p.size() == 3 && p[2] == "redeem")) { n.open = true; return n; }
  if (r == "wifi" && p.size() == 3 && (p[2] == "done" || p[2] == "app")) { n.open = true; return n; }   // the setup network: close it, or keep its page from popping up
  if (r == "web" && p.size() == 2 && m == "GET") { n.open = true; return n; }   // the login page asks: is there a password?
  if (r == "esphome") { n.perm = Perm::Owner; return n; }   // even reading: it shows Home Assistant's key
  if (m == "GET") return n;   // status, programs, activity, whoami...
  if (r == "stop" || r == "advance" || r == "rain-delay") { n.perm = Perm::Operate; return n; }
  if (r == "zones" && p.size() == 4 && (p[3] == "run" || p[3] == "note")) { n.perm = Perm::Operate; n.zone = std::atoi(p[2].c_str()); return n; }
  if (r == "programs" && p.size() == 4 && p[3] == "run") { n.perm = Perm::Operate; n.zone = -1; return n; }
  if (r == "programs" && p.size() == 3 && p[2] == "refresh") return n;
  if (r == "weather" && p.size() == 3 && p[2] == "check") return n;   // a dry run: changes nothing
  if (r == "smart" && p.size() == 3 && p[2] == "preview") return n;   // a dry run: changes nothing
  if (r == "dry" && p.size() == 3 && p[2] == "preview") return n;      // changes nothing either
  if (r == "alerts") return n;   // anyone with access signs their own phone up (or off) for alerts
  if (r == "calendar") { n.perm = Perm::Manage; return n; }
  if (r == "debug") { n.perm = Perm::Manage; return n; }   // talking to the controller directly (core/api_debug.cpp)   // resetting the calendar's key
  if (r == "web" && p.size() == 3 && (p[2] == "login" || p[2] == "logout" || p[2] == "setup" || p[2] == "reset" || p[2] == "unclaim")) { n.open = true; return n; }
  if (r == "web") { n.perm = Perm::Owner; return n; }   // setting or removing the web password from the app
  if (r == "zones" || r == "programs" || r == "order" || r == "weather" || r == "smart" || r == "rules" || r == "clock" || r == "dry" || r == "feeding" || r == "mowing" || r == "valves") { n.perm = Perm::Manage; n.zone = -1; return n; }
  n.perm = Perm::Owner;   // info (rename), grants, invites
  return n;
}
}  // namespace

std::string Api::describe(const std::string& m, const std::vector<std::string>& p, const std::string& body) {
  if (m == "GET" || p.size() < 2) return "";
  const std::string& r = p[1];
  long v = 0;
  bool b = true;
  std::string s;
  if (r == "stop") return "Stopped watering";
  if (r == "advance") return "Skipped to the next zone";
  if (r == "rain-delay" && json::get_int(body, "days", v)) return v ? "Set a rain delay of " + std::to_string(v) + " day" + (v == 1 ? "" : "s") : "Cleared the rain delay";
  if (r == "zones" && p.size() == 4 && p[3] == "run" && json::get_int(body, "minutes", v))
    return "Ran " + zone_name(std::atoi(p[2].c_str())) + " for " + std::to_string(v) + " min";
  if (r == "zones" && p.size() == 4 && p[3] == "note" && json::get_string(body, "note", s))
    return s.empty() ? "Cleared the note on " + zone_name(std::atoi(p[2].c_str())) : "Flagged " + zone_name(std::atoi(p[2].c_str())) + ": " + s;
  if (r == "zones" && p.size() == 4 && p[3] == "flow") return "";
  if (r == "esphome") return json::get_bool(body, "new_key", b) && b ? "Made a new Home Assistant key" : json::get_bool(body, "enabled", b) ? (b ? "Turned on Home Assistant discovery" : "Turned off Home Assistant discovery") : "Changed what Home Assistant may do";
  if (r == "mqtt") return json::get_bool(body, "enabled", b) && !b ? "Turned Home Assistant off" : "Changed the Home Assistant settings";
  if (r == "rules") return json::get_string(body, "days", s) && s == "any" && body.find("\"no_from\":-1") != std::string::npos ? "Cleared the watering rules" : "Changed the watering rules";
  if (r == "smart" && p.size() == 2) {
    if (json::get_bool(body, "check_ins", b)) return b ? "Turned smart watering's check-ins on" : "Turned smart watering's check-ins off";
    return "Changed the smart watering settings";
  }
  if (r == "smart" && p.size() == 3 && p[2] == "run") return "Ran smart watering's nightly plan";
  if (r == "valves" && p.size() == 4) return m == "DELETE" ? "Removed a valve box's photo" : "Saved a valve box's photo";
  if (r == "valves" && p.size() == 3 && p[2] == "controller") return m == "DELETE" ? "Removed the controller from the map" : "Saved where the controller is";
  if (r == "valves") return m == "DELETE" ? "Removed a valve box" : "Saved where a valve box is";
  if (r == "mowing") return p.size() == 2 ? "Changed a lawn's mowing height" : p[2] == "mowed" ? "Logged a mowing" : "Removed a logged mowing";
  if (r == "feeding" && p.size() == 2) return "Changed a lawn's feeding settings";
  if (r == "feeding" && p.size() == 3 && p[2] == "fed") return "Logged a feeding";
  if (r == "feeding" && p.size() == 3 && p[2] == "unfed") return "Removed a logged feeding";
  if (r == "smart" && p.size() == 3 && p[2] == "report") return "Said how a zone looks";
  if (r == "weather" && p.size() == 2) return json::get_bool(body, "enabled", b) && !b ? "Turned weather skip off" : "Changed the weather skip settings";
  if (r == "zones" && p.size() == 3 && json::get_string(body, "name", s)) return "Renamed zone " + p[2] + (s.empty() ? " back to its number" : " to " + s);
  if (r == "programs" && p.size() == 4 && p[3] == "run") return "Ran Program " + p[2];
  if (r == "programs" && p.size() == 4 && p[3] == "pause") return json::get_string(body, "note", s) && !s.empty() ? "Paused Program " + p[2] + ": " + s : "Paused Program " + p[2];
  if (r == "programs" && p.size() == 4 && p[3] == "resume") return "Resumed Program " + p[2];
  if (r == "order") {
    json::Value v;
    std::string o;
    if (json::parse(body, v) && v.get("order") && v.get("order")->type == json::Value::Array)
      for (auto& e : v.get("order")->arr) if (e.type == json::Value::String) o += (o.empty() ? "" : ", then ") + e.str;
    return o.find(',') == std::string::npos ? "Cleared the run order" : "Set the run order: " + o;
  }
  if (r == "programs" && p.size() == 4 && p[3] == "meta" && body.find("\"smart\"") != std::string::npos) {
    json::Value v;
    const json::Value* on = json::parse(body, v) && v.get("smart") ? v.get("smart")->get("on") : nullptr;
    if (on && on->type == json::Value::Bool) return std::string(on->b ? "Turned smart watering on" : "Turned smart watering off") + " for Program " + p[2];
    return "Changed Program " + p[2] + "'s smart watering";
  }
  if (r == "programs" && p.size() == 4 && p[3] == "meta" && json::get_string(body, "name", s))
    return s.empty() ? "Took Program " + p[2] + "'s name off" : "Named Program " + p[2] + " " + s;
  if (r == "programs" && p.size() == 4 && p[3] == "meta" && json::get_string(body, "tag", s)) return s.empty() ? "Took Program " + p[2] + " out of its fleet program" : "Put Program " + p[2] + " in fleet program " + s;
  if (r == "programs" && p.size() == 4 && p[3] == "meta") return "";   // bookkeeping after a fleet apply
  if (r == "programs" && p.size() == 3 && p[2] != "refresh") return "Changed Program " + p[2];
  if (r == "info" && json::get_string(body, "name", s)) return "Renamed the controller to " + s;
  return "";
}

Response Api::authorize_events(const std::string& path, const Headers& headers) {
  std::lock_guard<std::mutex> g(mu_);
  if (!auth_.claimed()) return {200, "", ""};
  if (web_session(path, headers, clock_ ? clock_() : int64_t(time(nullptr)))) return {200, "", ""};   // the web page's live view
  if (api_key(path, headers, clock_ ? clock_() : int64_t(time(nullptr)))) return {200, "", ""};       // an integration's
  Auth::Check c = auth_.verify("GET", path, "", headers, clock_ ? clock_() : int64_t(time(nullptr)));
  if (!c.grant) return error(c.status, c.error);
  return {200, "", ""};
}

Response Api::handle(const std::string& method, const std::string& path, const std::string& body, const Headers& headers) {
  std::vector<std::string> p = split_path(path);
  if (!p.empty() && p[0] != "api") {
    if (method == "GET" && captive_ && captive_()) return portal(p);
    return error(404, "not found");
  }
  if (p.size() == 2 && p[1] == "calendar.ics" && method == "GET") return calendar_route(method, p, path, headers);
  Need n = need_for(method, p);
  int64_t now = clock_ ? clock_() : int64_t(time(nullptr));
  Grant who;
  bool signed_in = false;
  {
    std::lock_guard<std::mutex> g(mu_);
    const Grant* web = auth_.claimed() ? web_session(path, headers, now) : nullptr;
    if (!web && auth_.claimed()) web = api_key(path, headers, now);   // an integration's API key
    if (web) {   // the web page (logged in with its password), or an API key
      who = *web;
      signed_in = true;
    } else if (auth_.claimed() && !n.open) {
      Auth::Check c = auth_.verify(method, path, body, headers, now);
      if (!c.grant) return error(c.status, c.error);
      who = *c.grant;
      signed_in = true;
    } else if (auth_.claimed() && !headers.empty()) {
      // open routes still learn who's asking when the request is signed (whoami, claim status)
      Auth::Check c = auth_.verify(method, path, body, headers, now);
      if (c.grant) { who = *c.grant; signed_in = true; }
    }
  }
  if (signed_in && !n.open) {
    if (!who.allows(n.perm)) return error(403, "your access (" + who.role + ") doesn't allow that");
    if (n.zone > 0 && !who.allows_zone(n.zone)) return error(403, "your access doesn't include zone " + std::to_string(n.zone));
    if (n.zone < 0 && !who.zones.empty()) return error(403, "your access is limited to some zones, so whole programs are off limits");
  }
  if (p.size() == 2 && p[1] == "relay") {
    if (method != "GET" && method != "PUT") return error(405, "use GET or PUT");
    Response r = relay_route(method, body);
    if (method == "PUT" && r.status == 200) {
      std::string url;
      json::get_string(body, "url", url);
      log(signed_in ? who.name : "On this network", url.empty() ? "Turned remote access off" : "Turned remote access on via " + url);
    }
    return r;
  }
  if (p.size() >= 2 && (p[1] == "claim" || p[1] == "grants" || p[1] == "invites" || p[1] == "keys" || p[1] == "whoami" || p[1] == "activity"))
    return access_route(method, p, body, signed_in ? &who : nullptr);
  if (p.size() >= 2 && (p[1] == "backup" || p[1] == "restore")) return backup_route(method, p, body, signed_in ? &who : nullptr);
  if (p.size() >= 2 && p[1] == "web") return web_route(method, p, body, signed_in ? &who : nullptr, headers);
  if (p.size() >= 2 && p[1] == "alerts") return alerts_route(method, p, body, signed_in ? who.id() : "");
  if (p.size() >= 2 && p[1] == "update") return update_route(method, p, body, signed_in ? who.name : "On its own network");
  if (p.size() >= 2 && p[1] == "wifi") return wifi_route(method, p, body, signed_in ? who.name : "On its own network");
  if (p.size() >= 2 && p[1] == "debug") return debug_route(method, p, body, signed_in ? who.name : "On this network");

  std::string what = describe(method, p, body);
  // A run from here: note it before asking the controller, because the zone can start (and the history watcher
  // see it) before the controller's reply gets back. Taken back if the controller refused.
  bool run = method == "POST" && p.size() == 4 && (p[1] == "zones" || p[1] == "programs") && p[3] == "run";
  int64_t was_t = 0;
  std::string was_who;
  if (run) {
    std::lock_guard<std::mutex> g(mu_);
    was_t = last_cmd_t_; was_who = last_cmd_who_;
    last_cmd_t_ = now;
    last_cmd_who_ = signed_in ? who.name : "";
  }
  Response r = p.size() >= 2 && p[1] == "valves" ? valves_route(method, p, body, signed_in ? who.zones : std::vector<int>())
                                                 : serve(method, path, body);
  if (r.status == 200 && !what.empty()) log(signed_in ? who.name : "On this network", what);
  if (run && r.status != 200) {
    std::lock_guard<std::mutex> g(mu_);
    if (last_cmd_t_ == now) { last_cmd_t_ = was_t; last_cmd_who_ = was_who; }
  }
  return r;
}

bool is_api_key(const Grant& g);   // api_web.cpp
extern const std::string kWebKey;

namespace {
std::string grant_json(const Grant& g, int64_t now) {
  const char* kind = g.key == kWebKey ? "web" : is_api_key(g) ? "key" : "phone";
  return "{\"id\":" + json::str(g.id()) + ",\"name\":" + json::str(g.name) + ",\"role\":" + json::str(g.role) +
         ",\"kind\":" + json::str(kind) +
         ",\"zones\":[" + zones_csv(g.zones) + "],\"expires\":" + std::to_string(g.expires) +
         ",\"expired\":" + (g.expires && g.expires < now ? "true" : "false") + ",\"by\":" + json::str(g.by) +
         ",\"at\":" + std::to_string(g.at) + "}";
}
std::string random_hex(int bytes) {
  std::random_device rd;   // /dev/urandom (Linux, macOS), the hardware RNG on ESP-IDF
  std::string raw;
  for (int i = 0; i < bytes; i++) raw.push_back(char(rd() & 0xff));
  return to_hex(raw);
}
}  // namespace

Response Api::access_route(const std::string& m, const std::vector<std::string>& p, const std::string& body, const Grant* who) {
  int64_t now = clock_ ? clock_() : int64_t(time(nullptr));
  const std::string& r = p[1];
  std::string key, name, s;
  long v = 0;

  if (r == "claim") {
    std::lock_guard<std::mutex> g(mu_);
    auto left = [&] { return std::to_string(claim_.deadline ? std::max<int64_t>(0, claim_.deadline - claim_time()) : 0); };
    if (m == "GET") {
      std::string stage = claim_.deadline ? (claim_.stage == 0 ? "turn_off" : "turn_back")
                          : claim_result_ == "expired" ? "expired" : auth_.claimed() ? "claimed" : "unclaimed";
      std::string out = "{\"stage\":" + json::str(stage) + ",\"claimed\":" + (auth_.claimed() ? "true" : "false") +
                        ",\"seconds_left\":" + left();
      if (claim_.deadline) out += ",\"turns_left\":" + std::to_string(claim_.need - claim_.done) + ",\"reset\":" + (claim_.reset ? "true" : "false") +
                                  ",\"web\":" + std::to_string(claim_.web);
      return {200, "application/json", out + "}"};
    }
    if (m != "POST") return error(405, "use GET or POST");
    if (!json::get_string(body, "key", key) || key.size() != 128) return error(400, "body needs {\"key\": \"<128 hex: P-256 X||Y>\", \"name\": \"...\"}");
    std::string raw;
    if (!from_hex(key, raw) || raw.size() != 64) return error(400, "key isn't hex");
    bool reset = false;
    json::get_bool(body, "reset", reset);
    if (auth_.claimed() && !reset)
      return error(409, "this controller already has an owner; ask them for an invite (or, if you're the owner and lost your phone, reset ownership at the controller)");
    if (claim_.deadline && claim_.key != key)
      return error(409, "another phone is claiming this controller right now; try again in " + left() + " s");
    json::get_string(body, "name", name);
    bool start_watch = claim_.deadline == 0;
    reset = reset && auth_.claimed();
    claim_ = {key, name.empty() ? "Owner" : name.substr(0, 40), claim_time() + 120, 0, reset ? 3 : 1, 0, reset, 0, ""};
    claim_result_.clear();
    if (start_watch) std::thread([this] { watch_claim(); }).detach();
    std::string how = reset ? "Turn the controller's dial to OFF and back to AUTO three times, within 2 minutes. Everyone's access is then removed and this phone becomes the owner."
                            : "Turn the controller's dial to OFF, then back to AUTO, within 2 minutes.";
    return {200, "application/json", "{\"ok\":true,\"stage\":\"turn_off\",\"seconds_left\":120,\"turns_left\":" + std::to_string(claim_.need) +
                                       ",\"reset\":" + (reset ? "true" : "false") + ",\"how\":" + json::str(how) + "}"};
  }

  if (r == "invites" && p.size() == 3 && p[2] == "redeem" && m == "POST") {
    std::string secret;
    if (!json::get_string(body, "secret", secret) || !json::get_string(body, "key", key) || key.size() != 128)
      return error(400, "body needs {\"secret\", \"key\", \"name\"}");
    std::string raw;
    if (!from_hex(key, raw) || raw.size() != 64) return error(400, "key isn't hex");
    json::get_string(body, "name", name);
    std::string h = to_hex(sha256(secret));
    Grant g;
    {
      std::lock_guard<std::mutex> lk(mu_);
      auth_.prune(now);
      auto& inv = auth_.invites();
      auto it = std::find_if(inv.begin(), inv.end(), [&](const Invite& i) { return i.secret_hash == h; });
      if (it == inv.end()) return error(404, "this invite has expired or was already used");
      g.key = key; g.role = it->role; g.zones = it->zones; g.expires = it->access_expires; g.by = it->by; g.at = now;
      g.name = !name.empty() ? name.substr(0, 40) : it->label;
      auth_.add(g);
      inv.erase(it);
    }
    save_state();
    log(g.name, "Joined as " + g.role + (g.zones.empty() ? "" : " (zones " + zones_csv(g.zones) + ")"));
    return {200, "application/json", "{\"ok\":true,\"you\":" + grant_json(g, now) + ",\"info\":" + info_json() + "}"};
  }

  if (r == "whoami" && m == "GET") {
    if (!who) return error(401, "not signed, or no access");
    return {200, "application/json", grant_json(*who, now)};
  }

  if (r == "activity" && m == "GET") {
    std::lock_guard<std::mutex> g(mu_);
    std::ostringstream o;
    o << "{\"activity\":[";
    for (size_t i = activity_.size(), k = 0; i > 0 && k < 100; i--, k++) {
      const Activity& a = activity_[i - 1];
      o << (k ? "," : "") << "{\"t\":" << a.t << ",\"who\":" << json::str(a.who) << ",\"what\":" << json::str(a.what) << "}";
    }
    o << "]}";
    return {200, "application/json", o.str()};
  }

  // everything below manages access: owner only (a phone may also remove its own access)
  bool self_remove = r == "grants" && m == "DELETE" && p.size() == 3 && who && who->id() == p[2];
  if (!self_remove && (!who || !who->allows(Perm::Owner))) return error(403, "only an owner can manage access");

  if (r == "grants" && m == "GET" && p.size() == 2) {
    std::lock_guard<std::mutex> g(mu_);
    std::ostringstream o;
    o << "{\"grants\":[";
    for (size_t i = 0; i < auth_.grants().size(); i++) o << (i ? "," : "") << grant_json(auth_.grants()[i], now);
    o << "],\"invites\":[";
    auth_.prune(now);
    for (size_t i = 0; i < auth_.invites().size(); i++) {
      const Invite& iv = auth_.invites()[i];
      o << (i ? "," : "") << "{\"id\":" << json::str(iv.id) << ",\"label\":" << json::str(iv.label) << ",\"role\":" << json::str(iv.role)
        << ",\"zones\":[" << zones_csv(iv.zones) << "],\"access_expires\":" << iv.access_expires << ",\"redeem_by\":" << iv.redeem_by << "}";
    }
    o << "]}";
    return {200, "application/json", o.str()};
  }
  if (r == "grants" && p.size() == 3 && (m == "DELETE" || m == "PUT")) {
    std::string removed_name;
    {
      std::lock_guard<std::mutex> g(mu_);
      Grant* t = auth_.find(p[2]);
      if (!t) return error(404, "no such access");
      bool last_owner = t->role == "owner" && auth_.owners() == 1;
      if (m == "DELETE") {
        if (last_owner) return error(409, "that's the last owner; add another owner first");
        removed_name = t->name;
        auth_.remove(p[2]);
      } else {
        if (json::get_string(body, "role", s)) {
          if (!valid_role(s)) return error(400, "role is owner, manager, operator or viewer");
          if (last_owner && s != "owner") return error(409, "that's the last owner; add another owner first");
          t->role = s;
        }
        if (json::get_string(body, "zones", s)) t->zones = parse_zones(s);
        if (json::get_int(body, "expires", v)) t->expires = v;
        removed_name = t->name;
      }
    }
    save_state();
    log(who ? who->name : "?", m == "DELETE" ? (self_remove ? "Left this controller" : "Removed " + removed_name + "'s access")
                                            : "Changed " + removed_name + "'s access");
    return {200, "application/json", "{\"ok\":true}"};
  }
  // POST /api/keys {"name","role","zones","expires_days"}: an API key for an integration. The token is in the reply
  // and nowhere else (the module keeps only its hash). Listed, changed and removed like anyone, under /api/grants.
  if (r == "keys" && m == "POST" && p.size() == 2) {
    std::string role = "operator", zones;
    json::get_string(body, "role", role);
    if (role != "viewer" && role != "operator" && role != "manager")
      return error(400, "an API key's role is viewer, operator or manager (managing access stays with people)");
    if (!json::get_string(body, "name", name) || name.empty()) return error(400, "body needs {\"name\": \"Homebridge\"} so you can tell keys apart");
    for (char& ch : name) if (ch == '\t' || ch == '\n' || ch == '\r') ch = ' ';
    json::get_string(body, "zones", zones);
    long days = 0;
    json::get_int(body, "expires_days", days);
    std::string token = "lbk_" + random_hex(16);
    Grant k;
    k.key = to_hex(sha256(token)) + std::string(64, '0');
    k.name = name.substr(0, 40); k.role = role; k.zones = parse_zones(zones);
    k.expires = days > 0 ? now + days * 86400 : 0;
    k.by = who->id(); k.at = now;
    {
      std::lock_guard<std::mutex> g(mu_);
      if (auth_.find(k.id())) return error(500, "try again");   // a 64-bit id clash: astronomically unlikely
      auth_.add(k);
    }
    save_state();
    log(who->name, "Made an API key for " + k.name + " (" + role + (k.zones.empty() ? "" : ", zones " + zones_csv(k.zones)) + ")");
    return {200, "application/json", "{\"ok\":true,\"token\":" + json::str(token) + ",\"key\":" + grant_json(k, now) + "}"};
  }
  if (r == "invites" && m == "POST" && p.size() == 2) {
    std::string role = "operator", label, zones;
    json::get_string(body, "role", role);
    if (!valid_role(role)) return error(400, "role is owner, manager, operator or viewer");
    json::get_string(body, "label", label);
    json::get_string(body, "zones", zones);
    long days = 0;
    json::get_int(body, "access_days", days);
    std::string secret = random_hex(16);
    Invite iv;
    iv.secret_hash = to_hex(sha256(secret));
    iv.id = iv.secret_hash.substr(0, 8);
    iv.role = role; iv.zones = parse_zones(zones); iv.label = label.substr(0, 40);
    iv.access_expires = days > 0 ? now + days * 86400 : 0;
    iv.redeem_by = now + 7 * 86400;
    iv.by = who->id();
    {
      std::lock_guard<std::mutex> g(mu_);
      auth_.invites().push_back(iv);
    }
    save_state();
    log(who->name, "Invited " + (iv.label.empty() ? std::string("someone") : iv.label) + " as " + role);
    return {200, "application/json", "{\"ok\":true,\"id\":" + json::str(iv.id) + ",\"secret\":" + json::str(secret) +
                                         ",\"redeem_by\":" + std::to_string(iv.redeem_by) + ",\"info\":" + info_json() + "}"};
  }
  if (r == "invites" && m == "DELETE" && p.size() == 3) {
    {
      std::lock_guard<std::mutex> g(mu_);
      auto& inv = auth_.invites();
      auto n0 = inv.size();
      inv.erase(std::remove_if(inv.begin(), inv.end(), [&](const Invite& i) { return i.id == p[2]; }), inv.end());
      if (inv.size() == n0) return error(404, "no such invite");
    }
    save_state();
    return {200, "application/json", "{\"ok\":true}"};
  }
  return error(404, "not found");
}

// The claim proof: the dial goes OFF, then back to AUTO (three times for an ownership reset), within the window.
// Only someone standing at the controller can do that, and only after a phone has asked.
void Api::watch_claim() {
  for (;;) {
    std::this_thread::sleep_for(std::chrono::milliseconds(250));
    Status st = c_.status();
    int64_t now = clock_ ? clock_() : int64_t(time(nullptr));
    std::string who, what;
    bool unclaim = false;
    {
      std::lock_guard<std::mutex> lk(mu_);
      if (claim_.deadline == 0) return;
      if (claim_time() > claim_.deadline) { claim_ = {}; claim_result_ = "expired"; return; }
      if (!st.connected) continue;
      if (claim_.stage == 0 && !st.dial_auto) claim_.stage = 1;
      if (!(claim_.stage == 1 && st.dial_auto)) continue;
      claim_.stage = 0;
      if (++claim_.done < claim_.need) continue;
      unclaim = claim_.web == 3;
      if (unclaim) {
        // reset access, like a factory reset for who may use it: the next person claims it fresh. The yard's own
        // settings (programs, zone names, flow rates, weather, rules, history) stay.
        auth_.reset();
        web_pw_.clear();
        web_sessions_.clear();
        cal_token_ = to_hex(random_bytes(16));   // the old calendar link stops working
        dests_.clear();                          // the iPhones that got alerts
        mqtt_ = MqttConfig{};                    // the Home Assistant broker and its password
        esphome_.key = random_bytes(32);         // and Home Assistant's ESPHome key: it has to be added again
        relay_url_.clear(); relay_last_.clear(); relay_connected_ = false; relay_error_.clear();   // remote access off; the relay token stays, so the same relay still accepts it
        who = "At the controller";
        what = "Reset access at the controller: everyone removed, unclaimed";
      } else if (claim_.web == 2 || (claim_.web == 1 && !auth_.claimed())) {
        // the web page: its password set (a reset proves presence like an ownership reset; a setup claims it)
        set_web_password(claim_.web_pw, now);
        who = "Web page";
        what = claim_.web == 2 ? "Reset the web page password at the controller" : "Claimed this controller from the web page";
      } else if (auth_.claimed() && !claim_.reset) {
        claim_ = {};
        claim_result_ = "claimed";   // someone else got there first
        return;
      } else {
        if (claim_.reset) auth_.reset();
        Grant g;
        g.key = claim_.key; g.name = claim_.name; g.role = "owner"; g.at = now;
        auth_.add(g);
        who = g.name;
        what = claim_.reset ? "Reset ownership at the controller (everyone else's access removed)" : "Claimed this controller";
      }
      claim_ = {};
      claim_result_ = "claimed";
    }
    save_state();
    log(who, what);
    if (unclaim) {   // outside the lock: these reconnect (or disconnect) the broker and the relay
      if (mqtt_changed_) mqtt_changed_();
      if (esphome_changed_) esphome_changed_();
      if (relay_changed_) relay_changed_();
    }
    return;
  }
}

}  // namespace rb
