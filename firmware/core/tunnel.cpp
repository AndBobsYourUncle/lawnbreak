#include "tunnel.hpp"

#include <sstream>
#include <thread>

#include "crypto.hpp"
#include "json.hpp"

namespace rb {

namespace {
const std::string kInfo = "lawnbreak tunnel v1";
std::string nonce(uint64_t n) {
  std::string out(12, '\0');
  for (int i = 0; i < 8; i++) out[size_t(4 + i)] = char((n >> (8 * i)) & 0xff);
  return out;
}
}  // namespace

Tunnel::Tunnel(Api& api, std::string box_priv, std::string box_pub, std::function<uint64_t()> version, Send send)
    : api_(api), priv_(std::move(box_priv)), pub_(std::move(box_pub)), version_(std::move(version)), send_(std::move(send)) {}

void Tunnel::opened(uint32_t chan) {
  std::lock_guard<std::mutex> g(mu_);
  sessions_[chan] = Session{};
}

void Tunnel::closed(uint32_t chan) {
  std::lock_guard<std::mutex> g(mu_);
  sessions_.erase(chan);
}

void Tunnel::close_all() {
  std::lock_guard<std::mutex> g(mu_);
  sessions_.clear();
}

void Tunnel::frame(uint32_t chan, const std::string& payload) {
  if (payload.empty()) return;
  std::string plain;
  {
    std::lock_guard<std::mutex> g(mu_);
    auto it = sessions_.find(chan);
    if (it == sessions_.end()) return;
    Session& s = it->second;
    if (!s.ready) {
      if (payload[0] == 0x01) handshake(chan, s, payload);
      return;
    }
    if (payload[0] != 0x03 || !chacha20poly1305_open(s.k_c2m, nonce(s.n_in), "", payload.substr(1), plain)) {
      sessions_.erase(it);   // tampered, replayed or out of order: drop the session
      return;
    }
    s.n_in++;
    // subscriptions and cancels are bookkeeping, handled here; everything else runs on its own thread
    long id = 0;
    json::get_int(plain, "id", id);
    std::string path;
    if (plain.find("\"cancel\":true") != std::string::npos) {
      s.subs.erase(id);
      return;
    }
    if (json::get_string(plain, "p", path) && path.rfind("/api/events", 0) == 0) {
      std::map<std::string, std::string> h;
      for (const char* k : {"x-lb-key", "x-lb-time", "x-lb-sig"}) {
        std::string v;
        if (json::get_string(plain, k, v)) h[k] = v;
      }
      Response a = api_.authorize_events(path, h);
      if (a.status != 200) {
        std::string out = "{\"id\":" + std::to_string(id) + ",\"s\":" + std::to_string(a.status) + ",\"b\":" + json::str(base64(a.body)) + "}";
        std::string sealed = chacha20poly1305_seal(s.k_m2c, nonce(s.n_out++), "", out);
        send_(chan, char(0x03) + sealed);
        return;
      }
      s.subs[id] = 0;   // tick() sends the first status at once
      std::string ok = "{\"id\":" + std::to_string(id) + ",\"s\":200}";
      send_(chan, char(0x03) + chacha20poly1305_seal(s.k_m2c, nonce(s.n_out++), "", ok));
      return;
    }
  }
  std::thread([this, chan, plain] { request(chan, plain); }).detach();
}

// mu_ held
void Tunnel::handshake(uint32_t chan, Session& s, const std::string& msg) {
  if (msg.size() != 65) { sessions_.erase(chan); return; }
  std::string e_pub = msg.substr(1), f_priv, f_pub, ss1, ss2;
  if (!p256_keypair(f_priv, f_pub) || !p256_shared(priv_, e_pub, ss1) || !p256_shared(f_priv, e_pub, ss2)) {
    sessions_.erase(chan);
    return;
  }
  std::string okm = hkdf_sha256(ss1 + ss2, "", kInfo + e_pub + f_pub + pub_, 64);
  s.k_c2m = okm.substr(0, 32);
  s.k_m2c = okm.substr(32, 32);
  s.ready = true;
  std::string confirm = chacha20poly1305_seal(s.k_m2c, nonce(s.n_out++), "", "lawnbreak");
  send_(chan, char(0x02) + f_pub + confirm);
}

void Tunnel::request(uint32_t chan, const std::string& json) {
  long id = 0;
  json::get_int(json, "id", id);
  std::string m, p, b64, body;
  json::get_string(json, "m", m);
  json::get_string(json, "p", p);
  if (json::get_string(json, "b", b64)) unbase64(b64, body);
  std::map<std::string, std::string> h;
  for (const char* k : {"x-lb-key", "x-lb-time", "x-lb-sig"}) {
    std::string v;
    if (json::get_string(json, k, v)) h[k] = v;
  }
  Response r = api_.handle(m, p, body, h);
  send_json(chan, "{\"id\":" + std::to_string(id) + ",\"s\":" + std::to_string(r.status) + ",\"t\":" + json::str(r.type) +
                      ",\"b\":" + json::str(base64(r.body)) + "}");
}

void Tunnel::send_json(uint32_t chan, const std::string& json) {
  std::lock_guard<std::mutex> g(mu_);
  auto it = sessions_.find(chan);
  if (it == sessions_.end() || !it->second.ready) return;
  Session& s = it->second;
  send_(chan, char(0x03) + chacha20poly1305_seal(s.k_m2c, nonce(s.n_out++), "", json));
}

void Tunnel::tick() {
  uint64_t v = version_();
  std::string status;
  std::lock_guard<std::mutex> g(mu_);
  for (auto& [chan, s] : sessions_) {
    for (auto& [id, seen] : s.subs) {
      if (seen == v && seen != 0) continue;
      if (status.empty()) status = api_.status_json();
      seen = v ? v : 1;
      std::string ev = "{\"id\":" + std::to_string(id) + ",\"ev\":" + json::str(status) + "}";
      send_(chan, char(0x03) + chacha20poly1305_seal(s.k_m2c, nonce(s.n_out++), "", ev));
    }
  }
}

}  // namespace rb
