// Moving to another module (docs/moving-a-module.md): everything this one keeps, and who it is, in one reply that another
// module can take on. The new one answers to the old one's id with the old one's keys, so every phone, the relay, alerts
// and Home Assistant carry on as if nothing changed.
//
// POST /api/backup {"to":"<P-256 public key, hex>"}: {"id","name","at","sealed"}, sealed (core/seal.hpp) to that key.
// POST /api/restore {"sealed"}: the same contents, sealed to this module's box key. It restarts as the other module.
// Only a phone that owns the module may do either: the contents hold its private keys. On a new module that means
// claiming it at the controller first, so nobody on the network can hand it a backup of their own.
// The Wi-Fi network isn't in it (the new module is already on one), nor valve box photos (the app copies those).
#include <ctime>
#include <sstream>

#include "api.hpp"
#include "crypto.hpp"
#include "json.hpp"
#include "jsonv.hpp"
#include "seal.hpp"

namespace rb {
bool is_api_key(const Grant& g);   // api_web.cpp
extern const std::string kWebKey;

namespace {
Response error(int code, const std::string& msg) { return {code, "application/json", "{\"error\":" + json::str(msg) + "}"}; }

bool good_id(const std::string& s) {
  if (s.empty() || s.size() > 40) return false;
  for (char c : s)
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_')) return false;
  return true;
}

std::string text(const json::Value& v, const char* k) {
  const json::Value* x = v.get(k);
  return x && x->type == json::Value::String ? x->str : "";
}
}  // namespace

std::string Api::saved_id(const std::string& state, const std::string& own) {
  std::istringstream in(state);
  std::string line;
  while (std::getline(in, line))
    if (line.rfind("modid\t", 0) == 0 && good_id(line.substr(6))) return line.substr(6);
  return own;
}

Response Api::backup_route(const std::string& method, const std::vector<std::string>& p, const std::string& body, const Grant* who) {
  if (method != "POST" || p.size() != 2) return error(405, "use POST");
  if (!who) return error(409, "claim this controller first");
  if (who->key == kWebKey || is_api_key(*who)) return error(403, "only from an owner's phone");
  int64_t now = clock_ ? clock_() : int64_t(time(nullptr));
  json::Value v;
  if (!json::parse(body, v) || v.type != json::Value::Object) return error(400, "a JSON object");

  if (p[1] == "backup") {
    std::string to;
    if (!from_hex(text(v, "to"), to) || to.size() != 64) return error(400, "to: a P-256 public key, in hex");
    std::string state = state_blob(), history, activity;
    {
      std::lock_guard<std::mutex> g(mu_);
      if (state.find("modid\t") != 0 && state.find("\nmodid\t") == std::string::npos) state += "modid\t" + id_ + "\n";
      for (const RunEntry& e : history_)
        history += std::to_string(e.t) + "\t" + std::to_string(e.seconds) + "\t" + std::to_string(e.zone) + "\t" + e.program + "\t" + e.source + "\t" + e.who + "\n";
      for (const Activity& a : activity_) activity += std::to_string(a.t) + "\t" + a.who + "\t" + a.what + "\n";
    }
    std::string sealed = seal_for(to, "{\"backup\":1,\"state\":" + json::str(state) + ",\"history\":" + json::str(history) + ",\"activity\":" + json::str(activity) + "}");
    if (sealed.empty()) return error(400, "to: not a P-256 public key");
    log(who->name, "Saved a backup of the module");
    return {200, "application/json", "{\"id\":" + json::str(id_) + ",\"name\":" + json::str(module_name()) + ",\"at\":" + std::to_string(now) + ",\"sealed\":" + json::str(sealed) + "}"};
  }

  if (!restorer_) return error(501, "this module can't take a backup");
  std::string plain;
  json::Value b;
  if (!open_sealed(box_priv_, box_pub_, text(v, "sealed"), plain, kMaxRestore)) return error(400, "sealed: not sealed to this module");
  if (!json::parse(plain, b) || b.type != json::Value::Object || !b.get("backup")) return error(400, "that isn't a Lawnbreak backup");
  if (!b.get("backup")->is_int() || int(b.get("backup")->num) != 1) return error(409, "that backup is from newer firmware: update this module first");
  std::string state = text(b, "state"), id = saved_id(state, "");
  if (id.empty() || state.find("box\t") == std::string::npos) return error(400, "that backup is incomplete");

  // Whoever is doing this keeps their access, even if the old module didn't know this phone (a lost phone, say).
  Auth access;
  std::string rest, line;
  std::istringstream in(state);
  while (std::getline(in, line))
    if (!access.load_line(line)) rest += line + "\n";
  const Grant* had = access.find(who->id());
  if (!had || had->role != "owner" || !had->zones.empty() || had->expires) access.add(*who);
  std::string activity = text(b, "activity") + std::to_string(now) + "\t" + who->name + "\tMoved to this module from a backup\n";
  {
    std::lock_guard<std::mutex> g(store_mu_);   // nothing of this module's is written over it before the restart
    std::string err;
    if (!restorer_(rest + access.dump(), text(b, "history"), activity, err)) return error(503, err.empty() ? "couldn't save the backup" : err);
    restored_ = true;
  }
  return {200, "application/json", "{\"ok\":true,\"id\":" + json::str(id) + "}"};
}

}  // namespace rb
