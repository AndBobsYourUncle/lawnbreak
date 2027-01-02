#include "auth.hpp"

#include <algorithm>
#include <cstring>
#include <sstream>

extern "C" {
#include "../third_party/micro-ecc/uECC.h"
}

namespace rb {

// ---------------------------------------------------------------- SHA-256 (FIPS 180-4)

namespace {
const uint32_t K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

inline uint32_t rotr(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }
}  // namespace

void sha256_compress(uint32_t h[8], const unsigned char block[64]) {
  uint32_t w[64];
  for (int i = 0; i < 16; i++) {
    const unsigned char* p = block + i * 4;
    w[i] = uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
  }
  for (int i = 16; i < 64; i++) {
    uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
    uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
    w[i] = w[i - 16] + s0 + w[i - 7] + s1;
  }
  uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
  for (int i = 0; i < 64; i++) {
    uint32_t t1 = hh + (rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25)) + ((e & f) ^ (~e & g)) + K[i] + w[i];
    uint32_t t2 = (rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
    hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
  }
  h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
}

std::string sha256(const std::string& data) {
  uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
  // whole blocks straight from `data`; only the last piece is copied, to pad it. Copying it all took 9 MB for a 2.3 MB
  // firmware image, more than a module has, and crashed it mid-update (2027-01-01).
  size_t whole = data.size() / 64 * 64;
  for (size_t off = 0; off < whole; off += 64) sha256_compress(h, reinterpret_cast<const unsigned char*>(data.data() + off));
  std::string m = data.substr(whole);
  uint64_t bits = uint64_t(data.size()) * 8;
  m.push_back(char(0x80));
  while (m.size() % 64 != 56) m.push_back(0);
  for (int i = 7; i >= 0; i--) m.push_back(char((bits >> (i * 8)) & 0xff));
  for (size_t off = 0; off < m.size(); off += 64) sha256_compress(h, reinterpret_cast<const unsigned char*>(m.data() + off));
  std::string out(32, '\0');
  for (int i = 0; i < 8; i++)
    for (int j = 0; j < 4; j++) out[size_t(i * 4 + j)] = char((h[i] >> (24 - j * 8)) & 0xff);
  return out;
}

std::string to_hex(const std::string& raw) {
  static const char* d = "0123456789abcdef";
  std::string o;
  for (unsigned char c : raw) { o += d[c >> 4]; o += d[c & 15]; }
  return o;
}

bool from_hex(const std::string& hex, std::string& raw) {
  if (hex.size() % 2) return false;
  raw.clear();
  auto v = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; };
  for (size_t i = 0; i < hex.size(); i += 2) {
    int hi = v(hex[i]), lo = v(hex[i + 1]);
    if (hi < 0 || lo < 0) return false;
    raw.push_back(char(hi << 4 | lo));
  }
  return true;
}

bool p256_verify(const std::string& pub, const std::string& message, const std::string& sig) {
  if (pub.size() != 64 || sig.size() != 64) return false;
  const uECC_Curve curve = uECC_secp256r1();
  const auto* pk = reinterpret_cast<const uint8_t*>(pub.data());
  if (!uECC_valid_public_key(pk, curve)) return false;
  std::string h = sha256(message);
  return uECC_verify(pk, reinterpret_cast<const uint8_t*>(h.data()), 32, reinterpret_cast<const uint8_t*>(sig.data()), curve) == 1;
}

// ---------------------------------------------------------------- grants

bool valid_role(const std::string& r) { return r == "owner" || r == "manager" || r == "operator" || r == "viewer"; }

bool Grant::allows(Perm p) const {
  int level = role == "owner" ? 3 : role == "manager" ? 2 : role == "operator" ? 1 : 0;
  return level >= int(p);
}

bool Grant::allows_zone(int z) const { return zones.empty() || std::find(zones.begin(), zones.end(), z) != zones.end(); }

std::string zones_csv(const std::vector<int>& z) {
  std::string o;
  for (size_t i = 0; i < z.size(); i++) o += (i ? "," : "") + std::to_string(z[i]);
  return o;
}

std::vector<int> parse_zones(const std::string& csv) {
  std::vector<int> z;
  std::stringstream s(csv);
  std::string t;
  while (std::getline(s, t, ','))
    if (!t.empty() && t.find_first_not_of("0123456789") == std::string::npos && t.size() < 4) z.push_back(std::stoi(t));
  return z;
}

namespace {
std::vector<std::string> split_tabs(const std::string& line) {
  std::vector<std::string> f;
  size_t s = 0;
  for (;;) {
    size_t t = line.find('\t', s);
    f.push_back(line.substr(s, t == std::string::npos ? std::string::npos : t - s));
    if (t == std::string::npos) break;
    s = t + 1;
  }
  return f;
}
int64_t to_i64(const std::string& s) { return s.empty() ? 0 : std::strtoll(s.c_str(), nullptr, 10); }
std::string clean(std::string s) {
  for (char& c : s)
    if (c == '\t' || c == '\n' || c == '\r') c = ' ';
  return s;
}
}  // namespace

// grant \t key \t role \t zones \t expires \t by \t at \t name
// invite \t secret_hash \t role \t zones \t access_expires \t redeem_by \t by \t label
bool Auth::load_line(const std::string& line) {
  auto f = split_tabs(line);
  if (f[0] == "grant" && f.size() >= 8 && f[1].size() == 128 && valid_role(f[2])) {
    Grant g;
    g.key = f[1]; g.role = f[2]; g.zones = parse_zones(f[3]); g.expires = to_i64(f[4]);
    g.by = f[5]; g.at = to_i64(f[6]); g.name = f[7];
    grants_.push_back(g);
    return true;
  }
  if (f[0] == "invite" && f.size() >= 8 && f[1].size() == 64 && valid_role(f[2])) {
    Invite i;
    i.secret_hash = f[1]; i.id = f[1].substr(0, 8); i.role = f[2]; i.zones = parse_zones(f[3]);
    i.access_expires = to_i64(f[4]); i.redeem_by = to_i64(f[5]); i.by = f[6]; i.label = f[7];
    invites_.push_back(i);
    return true;
  }
  return false;
}

std::string Auth::dump() const {
  std::string o;
  for (const Grant& g : grants_)
    o += "grant\t" + g.key + "\t" + g.role + "\t" + zones_csv(g.zones) + "\t" + std::to_string(g.expires) + "\t" + g.by + "\t" +
         std::to_string(g.at) + "\t" + clean(g.name) + "\n";
  for (const Invite& i : invites_)
    o += "invite\t" + i.secret_hash + "\t" + i.role + "\t" + zones_csv(i.zones) + "\t" + std::to_string(i.access_expires) + "\t" +
         std::to_string(i.redeem_by) + "\t" + i.by + "\t" + clean(i.label) + "\n";
  return o;
}

Grant* Auth::find(const std::string& id) {
  for (Grant& g : grants_)
    if (g.id() == id || g.key == id) return &g;
  return nullptr;
}

void Auth::add(Grant g) {
  g.name = clean(g.name);
  for (Grant& e : grants_)
    if (e.key == g.key) { e = g; return; }
  grants_.push_back(g);
}

bool Auth::remove(const std::string& id) {
  auto n = grants_.size();
  grants_.erase(std::remove_if(grants_.begin(), grants_.end(), [&](const Grant& g) { return g.id() == id; }), grants_.end());
  return grants_.size() != n;
}

int Auth::owners() const {
  int n = 0;
  for (const Grant& g : grants_) n += g.role == "owner";
  return n;
}

void Auth::prune(int64_t now) {
  invites_.erase(std::remove_if(invites_.begin(), invites_.end(), [&](const Invite& i) { return i.redeem_by && i.redeem_by < now; }),
                 invites_.end());
  // expired grants stay listed (so the owner sees "expired") but verify() refuses them
  for (auto it = seen_sigs_.begin(); it != seen_sigs_.end();)
    it = it->second < now - 600 ? seen_sigs_.erase(it) : std::next(it);
}

Auth::Check Auth::verify(const std::string& method, const std::string& path, const std::string& body,
                         const std::map<std::string, std::string>& headers, int64_t now) {
  Check c;
  auto get = [&](const char* k) { auto it = headers.find(k); return it == headers.end() ? std::string() : it->second; };
  std::string id = get("x-lb-key"), ts = get("x-lb-time"), sighex = get("x-lb-sig");
  if (id.empty() || ts.empty() || sighex.empty()) return {401, "this controller is claimed: requests must be signed by a phone with access", nullptr};
  Grant* g = find(id);
  if (!g) return {401, "this phone has no access to this controller", nullptr};
  int64_t t = to_i64(ts);
  if (t < now - 300 || t > now + 300) return {401, "request time is more than 5 minutes off the controller's clock", nullptr};
  std::string pub, sig;
  if (!from_hex(g->key, pub) || !from_hex(sighex, sig)) return {401, "bad key or signature encoding", nullptr};
  std::string msg = method + "\n" + path + "\n" + ts + "\n" + to_hex(sha256(body));
  if (!p256_verify(pub, msg, sig)) return {401, "signature doesn't match", nullptr};
  prune(now);
  if (seen_sigs_.count(sighex)) return {401, "this request was already used (replay)", nullptr};
  seen_sigs_[sighex] = t;
  if (g->expires && g->expires < now) return {403, "this phone's access has expired", nullptr};
  c.grant = g;
  return c;
}

}  // namespace rb
