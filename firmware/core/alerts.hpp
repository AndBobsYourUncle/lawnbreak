// Alerts (docs/alerts.md): the module notices things worth telling people and writes them as records into
// each signed-up phone's own private iCloud database (CloudKit Web Services). The Lawnbreak app subscribes
// to those records, so Apple delivers real Lawnbreak notifications: no Lawnbreak server, no push key here.
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace rb {

// One phone's iCloud, signed up for this controller's alerts.
struct AlertDest {
  std::string id;          // where it goes: the person's Apple ID (an id the app derives from it), or, from older apps, the phone's key id
  std::string by;          // the devices (key ids, comma-separated) that signed up for this id: any of them may sign it off
  std::string name;        // "Nick's iPhone"
  std::string container;   // "iCloud.com.lawnbreak.app"
  std::string env;         // "development" | "production"
  std::string api_token;   // the app's CloudKit API token (meant to ship inside apps)
  std::string web_token;   // this user's ckWebAuthToken, from CKFetchWebAuthTokenOperation
  bool started = true;     // a visible "watering started" notification (the silent card updates always go)
  std::string key;         // 32 bytes: this phone's alert key, from ECDH(module box key, the phone's alert key)
  int64_t last_ok = 0;
  std::string last_error;
};

struct AlertMsg {
  std::string type;        // CloudKit record type: "Alert" (a visible notification) or "Tick" (silent: moves the card)
  std::string kind;        // started | dial_off | unreachable | missed | weather | ... ; for Ticks: run
  std::map<std::string, std::string> text;    // string fields
  std::map<std::string, int64_t> num;         // number fields
};

std::string url_encode(const std::string& s);
// The records/modify call: path on api.apple-cloudkit.com, and its JSON body. The record is in the app's public
// database, so everything but `dest` (which phone it's for, so its subscription can find it) is sealed with that
// phone's key: `payload` = base64(nonce 12 | ChaCha20-Poly1305 of the message as JSON).
std::string cloudkit_path(const AlertDest& d);
std::string cloudkit_body(const AlertMsg& m, const AlertDest& d, const std::string& record_name, const std::string& nonce12);
// The phone's alert key: HKDF-SHA256(ECDH(box_priv, phone_pub), "", "lawnbreak alerts v1" | module id), 32 bytes.
bool alert_key(const std::string& box_priv, const std::string& phone_pub64, const std::string& module_id, std::string& key);
std::string message_json(const AlertMsg& m);

}  // namespace rb
