#include "alerts.hpp"

#include <cstdio>

#include "crypto.hpp"
#include "json.hpp"

namespace rb {

std::string url_encode(const std::string& s) {
  std::string o;
  char b[4];
  for (unsigned char c : s) {
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') o += char(c);
    else { snprintf(b, sizeof b, "%%%02X", c); o += b; }
  }
  return o;
}

std::string cloudkit_path(const AlertDest& d) {
  // The public database: Advanced Data Protection turns web access to the private one off (2026-11-25);
  // what goes in is end-to-end encrypted (see AlertMsg / docs/alerts.md).
  return "/database/1/" + d.container + "/" + d.env + "/public/records/modify?ckAPIToken=" + url_encode(d.api_token) +
         "&ckWebAuthToken=" + url_encode(d.web_token);
}

std::string message_json(const AlertMsg& m) {
  std::string f = "\"kind\":" + json::str(m.kind);
  for (auto& kv : m.text) f += "," + json::str(kv.first) + ":" + json::str(kv.second);
  for (auto& kv : m.num) f += "," + json::str(kv.first) + ":" + std::to_string(kv.second);
  return "{" + f + "}";
}

std::string cloudkit_body(const AlertMsg& m, const AlertDest& d, const std::string& record_name, const std::string& nonce12) {
  std::string sealed = nonce12 + chacha20poly1305_seal(d.key, nonce12, "", message_json(m));
  return "{\"operations\":[{\"operationType\":\"create\",\"record\":{\"recordName\":" + json::str(record_name) +
         ",\"recordType\":" + json::str(m.type) + ",\"fields\":{\"dest\":{\"value\":" + json::str(d.id) +
         "},\"payload\":{\"value\":" + json::str(base64(sealed)) + "}}}}]}";
}

bool alert_key(const std::string& box_priv, const std::string& phone_pub64, const std::string& module_id, std::string& key) {
  std::string shared;
  if (phone_pub64.size() != 64 || !p256_shared(box_priv, phone_pub64, shared)) return false;
  key = hkdf_sha256(shared, "", "lawnbreak alerts v1" + module_id, 32);
  return true;
}

}  // namespace rb
