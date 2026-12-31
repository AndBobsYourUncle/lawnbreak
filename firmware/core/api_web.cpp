// The web page's login (docs/api.md, "Web page"): a password, for people who only use the module's own page.
// The page is a member of the access list ("Web page", owner by default, limitable like anyone), whose key can
// never sign anything, so only a login reaches it. Setting the password on an unclaimed controller claims it
// (dial OFF and back to AUTO); forgetting it is fixed at the controller (three turns), like an ownership reset.
#include <algorithm>
#include <ctime>
#include <thread>

#include "api.hpp"
#include "auth.hpp"
#include "crypto.hpp"
#include "json.hpp"

namespace rb {
// "web-page" in hex, then zeros: not a P-256 point, so no signature can ever be made for it
extern const std::string kWebKey;
const std::string kWebKey = "7765622d70616765" + std::string(112, '0');
// PBKDF2-HMAC-SHA256, one block (32 bytes). The key's inner and outer pad blocks are hashed once, so each of the
// rounds after the first is two SHA-256 blocks and no allocations (on the ESP32 the plain version took ~a minute).
std::string pbkdf2_sha256(const std::string& pw, const std::string& salt, int iters) {
  std::string u = hmac_sha256(pw, salt + std::string("\x00\x00\x00\x01", 4)), t = u;
  static const uint32_t kIV[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
  std::string key = pw.size() > 64 ? sha256(pw) : pw;
  unsigned char pad[64];
  uint32_t inner[8], outer[8];
  std::copy(kIV, kIV + 8, inner);
  std::copy(kIV, kIV + 8, outer);
  for (int i = 0; i < 64; i++) pad[i] = static_cast<unsigned char>((i < int(key.size()) ? key[size_t(i)] : 0) ^ 0x36);
  sha256_compress(inner, pad);
  for (int i = 0; i < 64; i++) pad[i] = static_cast<unsigned char>((i < int(key.size()) ? key[size_t(i)] : 0) ^ 0x5c);
  sha256_compress(outer, pad);
  // a 32-byte message after the 64-byte pad block: one block with padding and the length (96 bytes = 768 bits)
  unsigned char blk[64] = {0}, ub[32], tb[32];
  blk[32] = 0x80;
  blk[62] = 0x03;
  auto out = [](const uint32_t* h, unsigned char* o) {
    for (int i = 0; i < 8; i++) for (int j = 0; j < 4; j++) o[i * 4 + j] = static_cast<unsigned char>(h[i] >> (24 - j * 8));
  };
  std::copy(u.begin(), u.end(), ub);
  std::copy(t.begin(), t.end(), tb);
  for (int r = 1; r < iters; r++) {
    uint32_t s[8];
    std::copy(ub, ub + 32, blk);
    std::copy(inner, inner + 8, s);
    sha256_compress(s, blk);
    out(s, blk);
    std::copy(outer, outer + 8, s);
    sha256_compress(s, blk);
    out(s, ub);
    for (int k = 0; k < 32; k++) tb[k] ^= ub[k];
  }
  return std::string(reinterpret_cast<const char*>(tb), 32);
}
namespace {
const int kIterations = 20000;
const int64_t kSessionDays = 30;

Response err(int code, const std::string& msg) { return {code, "application/json", "{\"ok\":false,\"error\":" + json::str(msg) + "}"}; }

std::string stretch(const std::string& pw) {
  std::string salt = random_bytes(16);
  return to_hex(salt) + "\t" + std::to_string(kIterations) + "\t" + to_hex(pbkdf2_sha256(pw, salt, kIterations));
}
bool matches(const std::string& stored, const std::string& pw) {
  size_t a = stored.find('\t'), b = a == std::string::npos ? a : stored.find('\t', a + 1);
  if (b == std::string::npos) return false;
  std::string salt;
  if (!from_hex(stored.substr(0, a), salt)) return false;
  std::string want = stored.substr(b + 1), got = to_hex(pbkdf2_sha256(pw, salt, std::atoi(stored.c_str() + a + 1)));
  unsigned d = want.size() ^ got.size();
  for (size_t i = 0; i < std::min(want.size(), got.size()); i++) d |= unsigned(want[i] ^ got[i]);
  return d == 0;
}
bool good_password(const std::string& pw) { return pw.size() >= 6 && pw.size() <= 200; }
}  // namespace

void Api::set_web_password(const std::string& stretched, int64_t now) {
  web_pw_ = stretched;
  web_sessions_.clear();   // a new password logs every browser out
  Grant* g = auth_.find(kWebKey.substr(0, 16));
  if (!g) {
    Grant w;
    w.key = kWebKey; w.name = "Web page"; w.role = "owner"; w.at = now; w.by = "";
    auth_.add(w);
  } else if (g->role != "owner" && claim_.web == 2) {
    g->role = "owner";   // a reset at the controller proves the person is there: like an ownership reset
    g->zones.clear();
  }
}

// API keys for integrations (docs/api.md, "API keys"): a member of the access list like a phone, but holding a
// bearer token ("lbk_" + 32 hex) instead of a signing key. Only the token's SHA-256 is kept: the grant's key field is
// that hash followed by 64 zeros, which no P-256 public key can be.
bool is_api_key(const Grant& g) {
  return g.key.size() == 128 && g.key != kWebKey && g.key.compare(64, 64, std::string(64, '0')) == 0;
}

const Grant* Api::api_key(const std::string& path, const std::map<std::string, std::string>& headers, int64_t now) {
  std::string token;
  auto a = headers.find("authorization");
  if (a != headers.end() && a->second.compare(0, 11, "Bearer lbk_") == 0) token = a->second.substr(7);
  size_t q = path.find("api_key=");   // for EventSource and calendar apps, which can't send headers
  if (token.empty() && q != std::string::npos) {
    size_t e = path.find('&', q);
    token = path.substr(q + 8, e == std::string::npos ? std::string::npos : e - q - 8);
  }
  if (token.size() != 36 || token.compare(0, 4, "lbk_") != 0) return nullptr;
  std::string h = to_hex(sha256(token));
  const Grant* g = auth_.find(h.substr(0, 16));
  if (!g || !is_api_key(*g) || g->key.compare(0, 64, h) != 0 || (g->expires && g->expires < now)) return nullptr;
  return g;
}

const Grant* Api::web_session(const std::string& path, const std::map<std::string, std::string>& headers, int64_t now) {
  std::string token;
  auto a = headers.find("authorization");
  if (a != headers.end() && a->second.compare(0, 7, "Bearer ") == 0) token = a->second.substr(7);
  size_t q = path.find("session=");
  if (token.empty() && q != std::string::npos) token = path.substr(q + 8, path.find('&', q) == std::string::npos ? std::string::npos : path.find('&', q) - q - 8);
  if (token.size() != 32) return nullptr;
  auto it = web_sessions_.find(to_hex(sha256(token)));
  if (it == web_sessions_.end() || it->second < now) return nullptr;
  const Grant* g = auth_.find(kWebKey.substr(0, 16));
  if (!g || (g->expires && g->expires < now)) return nullptr;
  return g;
}

// GET /api/web: is there a password, and is the controller claimed. POST /api/web/login {"password"}: a session
// token for 30 days. POST /api/web/logout. POST /api/web/setup {"password"}: on an unclaimed controller, claim it
// for the web page (dial OFF, AUTO). POST /api/web/reset {"password"}: a new password (dial OFF, AUTO three times).
// PUT /api/web {"password","role"?}: the owner, from the app, turns web access on or changes it. DELETE: off.
Response Api::web_route(const std::string& method, const std::vector<std::string>& p, const std::string& body, const Grant* who,
                        const std::map<std::string, std::string>& headers) {
  int64_t now = clock_ ? clock_() : int64_t(time(nullptr));
  std::string pw;
  json::get_string(body, "password", pw);
  std::string sub = p.size() == 3 ? p[2] : "";
  if (method == "GET" && sub.empty()) {
    std::lock_guard<std::mutex> g(mu_);
    const Grant* w = auth_.find(kWebKey.substr(0, 16));
    return {200, "application/json", "{\"password_set\":" + std::string(!web_pw_.empty() && w ? "true" : "false") +
                                         ",\"claimed\":" + (auth_.claimed() ? "true" : "false") +
                                         ",\"role\":" + json::str(w ? w->role : "") + ",\"min_length\":6}"};
  }
  if (method == "POST" && sub == "login") {
    std::string token;
    std::string role;
    bool just_locked = false, log_login = false;
    {
      std::lock_guard<std::mutex> g(mu_);
      if (now < web_locked_until_) return err(429, "too many wrong passwords: try again in " + std::to_string(web_locked_until_ - now) + " s");
      const Grant* w = auth_.find(kWebKey.substr(0, 16));
      if (web_pw_.empty() || !w) return err(404, "this controller has no web page password");
    }
    std::string stored;
    {
      std::lock_guard<std::mutex> g(mu_);
      stored = web_pw_;
    }
    bool ok = matches(stored, pw);   // ~20,000 hash rounds: not while holding the lock
    {
      std::lock_guard<std::mutex> g(mu_);
      const Grant* w = auth_.find(kWebKey.substr(0, 16));
      if (web_pw_.empty() || !w) return err(404, "this controller has no web page password");
      if (!ok) {
        if (++web_fails_ < 5) return err(401, "wrong password");
        web_locked_until_ = now + 60;   // five in a row: a minute's pause, and an entry in the activity log (below)
        web_fails_ = 0;
        just_locked = true;
      } else {
        web_fails_ = 0;
        token = to_hex(random_bytes(16));
        for (auto it = web_sessions_.begin(); it != web_sessions_.end();) it = it->second < now ? web_sessions_.erase(it) : std::next(it);
        while (web_sessions_.size() >= 20) web_sessions_.erase(std::min_element(web_sessions_.begin(), web_sessions_.end(),
                                                                           [](auto& a, auto& b) { return a.second < b.second; }));
        web_sessions_[to_hex(sha256(token))] = now + kSessionDays * 86400;
        role = w->role;
        if (now - web_login_logged_ >= 12 * 3600) { web_login_logged_ = now; log_login = true; }
      }
    }
    if (just_locked) {
      log("Web page", "Five wrong passwords on the web page: logins paused for a minute");
      return err(401, "wrong password");
    }
    save_state();
    if (log_login) log("Web page", "Logged in on the web page");
    return {200, "application/json", "{\"ok\":true,\"token\":" + json::str(token) + ",\"role\":" + json::str(role) + "}"};
  }
  if (method == "POST" && sub == "logout") {
    auto a = headers.find("authorization");
    if (a != headers.end() && a->second.compare(0, 7, "Bearer ") == 0) {
      std::lock_guard<std::mutex> g(mu_);
      web_sessions_.erase(to_hex(sha256(a->second.substr(7))));
    }
    save_state();
    return {200, "application/json", "{\"ok\":true}"};
  }
  // POST /api/web/unclaim: reset access at the controller (three turns), from a page that can't log in
  if (method == "POST" && sub == "unclaim") {
    std::lock_guard<std::mutex> g(mu_);
    if (!auth_.claimed()) return err(409, "this controller isn't claimed");
    if (claim_.deadline) return err(409, "someone is already proving they're at the controller; try again in a couple of minutes");
    claim_ = {};
    claim_.deadline = claim_time() + 120;
    claim_.need = 3;
    claim_.web = 3;
    claim_result_.clear();
    std::thread([this] { watch_claim(); }).detach();
    return {200, "application/json", "{\"ok\":true,\"stage\":\"turn_off\",\"turns_left\":3,\"seconds_left\":120}"};
  }
  if (method == "POST" && (sub == "setup" || sub == "reset")) {
    if (!good_password(pw)) return err(400, "the password needs at least 6 characters");
    std::string stretched = stretch(pw);   // before the lock: it takes a moment
    std::lock_guard<std::mutex> g(mu_);
    if (sub == "setup" && auth_.claimed()) return err(409, "this controller already has an owner: log in, or use Forgot password");
    if (claim_.deadline) return err(409, "someone is already proving they're at the controller; try again in a couple of minutes");
    claim_ = {};
    claim_.deadline = claim_time() + 120;
    claim_.need = sub == "reset" ? 3 : 1;
    claim_.web = sub == "reset" ? 2 : 1;
    claim_.web_pw = stretched;
    claim_result_.clear();
    std::thread([this] { watch_claim(); }).detach();
    return {200, "application/json", "{\"ok\":true,\"stage\":\"turn_off\",\"seconds_left\":120,\"turns_left\":" + std::to_string(claim_.need) + "}"};
  }
  if (method == "PUT" && sub.empty()) {   // the owner, from the app
    if (!good_password(pw)) return err(400, "the password needs at least 6 characters");
    std::string role = "owner";
    json::get_string(body, "role", role);
    if (!valid_role(role)) return err(400, "role: owner, manager, operator or viewer");
    std::string stretched = stretch(pw);
    {
      std::lock_guard<std::mutex> g(mu_);
      set_web_password(stretched, now);
      if (Grant* w = auth_.find(kWebKey.substr(0, 16))) { w->role = role; w->by = who ? who->id() : ""; }
    }
    save_state();
    log(who ? who->name : "On this network", "Turned on the web page password (" + role + ")");
    return {200, "application/json", "{\"ok\":true}"};
  }
  if (method == "DELETE" && sub.empty()) {
    {
      std::lock_guard<std::mutex> g(mu_);
      web_pw_.clear();
      web_sessions_.clear();
      auth_.remove(kWebKey.substr(0, 16));
    }
    save_state();
    log(who ? who->name : "On this network", "Turned off the web page password");
    return {200, "application/json", "{\"ok\":true}"};
  }
  return err(404, "not found");
}

}  // namespace rb
