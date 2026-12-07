#include "crypto.hpp"

#include <cstdint>
#include <cstring>
#include <random>

#include "auth.hpp"   // sha256

extern "C" {
#include "../third_party/micro-ecc/uECC.h"
}

namespace rb {

std::string random_bytes(size_t n) {
  static std::random_device rd;   // /dev/urandom on Linux and macOS
  std::string out(n, '\0');
  for (size_t i = 0; i < n; i += 4) {
    uint32_t v = rd();
    for (size_t j = 0; j < 4 && i + j < n; j++) out[i + j] = char(v >> (8 * j));
  }
  return out;
}

namespace {
int uecc_rng(uint8_t* dest, unsigned size) {
  std::string r = random_bytes(size);
  memcpy(dest, r.data(), size);
  return 1;
}
const uint8_t* u8(const std::string& s) { return reinterpret_cast<const uint8_t*>(s.data()); }
}  // namespace

bool p256_keypair(std::string& priv, std::string& pub) {
  uECC_set_rng(uecc_rng);
  uint8_t pr[32], pu[64];
  if (!uECC_make_key(pu, pr, uECC_secp256r1())) return false;
  priv.assign(reinterpret_cast<char*>(pr), 32);
  pub.assign(reinterpret_cast<char*>(pu), 64);
  return true;
}

bool p256_shared(const std::string& priv, const std::string& peer_pub, std::string& secret) {
  if (priv.size() != 32 || peer_pub.size() != 64) return false;
  if (!uECC_valid_public_key(u8(peer_pub), uECC_secp256r1())) return false;
  uECC_set_rng(uecc_rng);   // micro-ecc blinds the computation with random data
  uint8_t s[32];
  if (!uECC_shared_secret(u8(peer_pub), u8(priv), s, uECC_secp256r1())) return false;
  secret.assign(reinterpret_cast<char*>(s), 32);
  return true;
}

// ---------------------------------------------------------------- HMAC / HKDF

std::string hmac_sha256(const std::string& key, const std::string& msg) {
  std::string k = key.size() > 64 ? sha256(key) : key;
  k.resize(64, '\0');
  std::string ipad(64, '\0'), opad(64, '\0');
  for (int i = 0; i < 64; i++) {
    ipad[size_t(i)] = char(k[size_t(i)] ^ 0x36);
    opad[size_t(i)] = char(k[size_t(i)] ^ 0x5c);
  }
  return sha256(opad + sha256(ipad + msg));
}

std::string hkdf_sha256(const std::string& ikm, const std::string& salt, const std::string& info, size_t len) {
  std::string prk = hmac_sha256(salt.empty() ? std::string(32, '\0') : salt, ikm);
  std::string out, t;
  for (uint8_t i = 1; out.size() < len; i++) {
    t = hmac_sha256(prk, t + info + char(i));
    out += t;
  }
  out.resize(len);
  return out;
}

// ---------------------------------------------------------------- ChaCha20 (RFC 8439 §2.3)

namespace {
inline uint32_t rotl(uint32_t v, int c) { return (v << c) | (v >> (32 - c)); }
inline uint32_t le32(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }
inline void put_le32(uint8_t* p, uint32_t v) { p[0] = uint8_t(v); p[1] = uint8_t(v >> 8); p[2] = uint8_t(v >> 16); p[3] = uint8_t(v >> 24); }

#define QR(a, b, c, d) \
  a += b; d ^= a; d = rotl(d, 16); \
  c += d; b ^= c; b = rotl(b, 12); \
  a += b; d ^= a; d = rotl(d, 8);  \
  c += d; b ^= c; b = rotl(b, 7);

void chacha_block(const uint8_t key[32], uint32_t counter, const uint8_t nonce[12], uint8_t out[64]) {
  uint32_t s[16] = {0x61707865, 0x3320646e, 0x79622d32, 0x6b206574};
  for (int i = 0; i < 8; i++) s[4 + i] = le32(key + 4 * i);
  s[12] = counter;
  for (int i = 0; i < 3; i++) s[13 + i] = le32(nonce + 4 * i);
  uint32_t x[16];
  memcpy(x, s, sizeof x);
  for (int i = 0; i < 10; i++) {
    QR(x[0], x[4], x[8], x[12]) QR(x[1], x[5], x[9], x[13]) QR(x[2], x[6], x[10], x[14]) QR(x[3], x[7], x[11], x[15])
    QR(x[0], x[5], x[10], x[15]) QR(x[1], x[6], x[11], x[12]) QR(x[2], x[7], x[8], x[13]) QR(x[3], x[4], x[9], x[14])
  }
  for (int i = 0; i < 16; i++) put_le32(out + 4 * i, x[i] + s[i]);
}
#undef QR

std::string chacha20(const std::string& key, uint32_t counter, const std::string& nonce, const std::string& in) {
  std::string out(in.size(), '\0');
  uint8_t block[64];
  for (size_t off = 0; off < in.size(); off += 64, counter++) {
    chacha_block(u8(key), counter, u8(nonce), block);
    for (size_t i = 0; i < 64 && off + i < in.size(); i++) out[off + i] = char(uint8_t(in[off + i]) ^ block[i]);
  }
  return out;
}

// ---------------------------------------------------------------- Poly1305 (RFC 8439 §2.5), 26-bit limbs

std::string poly1305(const std::string& key32, const std::string& msg) {
  const uint8_t* k = u8(key32);
  uint32_t r0 = le32(k) & 0x3ffffff, r1 = (le32(k + 3) >> 2) & 0x3ffff03, r2 = (le32(k + 6) >> 4) & 0x3ffc0ff,
           r3 = (le32(k + 9) >> 6) & 0x3f03fff, r4 = (le32(k + 12) >> 8) & 0x00fffff;
  uint32_t s1 = r1 * 5, s2 = r2 * 5, s3 = r3 * 5, s4 = r4 * 5;
  uint32_t h0 = 0, h1 = 0, h2 = 0, h3 = 0, h4 = 0;
  const uint8_t* m = u8(msg);
  size_t len = msg.size();
  while (len > 0) {
    uint8_t blk[17] = {0};
    size_t n = len < 16 ? len : 16;
    memcpy(blk, m, n);
    blk[n] = 1;   // the 2^128 (or 2^(8n)) bit
    h0 += le32(blk) & 0x3ffffff;
    h1 += (le32(blk + 3) >> 2) & 0x3ffffff;
    h2 += (le32(blk + 6) >> 4) & 0x3ffffff;
    h3 += (le32(blk + 9) >> 6) & 0x3ffffff;
    h4 += (le32(blk + 12) >> 8) | (uint32_t(blk[16]) << 24);
    uint64_t d0 = uint64_t(h0) * r0 + uint64_t(h1) * s4 + uint64_t(h2) * s3 + uint64_t(h3) * s2 + uint64_t(h4) * s1;
    uint64_t d1 = uint64_t(h0) * r1 + uint64_t(h1) * r0 + uint64_t(h2) * s4 + uint64_t(h3) * s3 + uint64_t(h4) * s2;
    uint64_t d2 = uint64_t(h0) * r2 + uint64_t(h1) * r1 + uint64_t(h2) * r0 + uint64_t(h3) * s4 + uint64_t(h4) * s3;
    uint64_t d3 = uint64_t(h0) * r3 + uint64_t(h1) * r2 + uint64_t(h2) * r1 + uint64_t(h3) * r0 + uint64_t(h4) * s4;
    uint64_t d4 = uint64_t(h0) * r4 + uint64_t(h1) * r3 + uint64_t(h2) * r2 + uint64_t(h3) * r1 + uint64_t(h4) * r0;
    uint32_t c = uint32_t(d0 >> 26); h0 = uint32_t(d0) & 0x3ffffff;
    d1 += c; c = uint32_t(d1 >> 26); h1 = uint32_t(d1) & 0x3ffffff;
    d2 += c; c = uint32_t(d2 >> 26); h2 = uint32_t(d2) & 0x3ffffff;
    d3 += c; c = uint32_t(d3 >> 26); h3 = uint32_t(d3) & 0x3ffffff;
    d4 += c; c = uint32_t(d4 >> 26); h4 = uint32_t(d4) & 0x3ffffff;
    h0 += c * 5; c = h0 >> 26; h0 &= 0x3ffffff;
    h1 += c;
    m += n;
    len -= n;
  }
  // full carry, then reduce mod 2^130-5
  uint32_t c = h1 >> 26; h1 &= 0x3ffffff;
  h2 += c; c = h2 >> 26; h2 &= 0x3ffffff;
  h3 += c; c = h3 >> 26; h3 &= 0x3ffffff;
  h4 += c; c = h4 >> 26; h4 &= 0x3ffffff;
  h0 += c * 5; c = h0 >> 26; h0 &= 0x3ffffff;
  h1 += c;
  uint32_t g0 = h0 + 5; c = g0 >> 26; g0 &= 0x3ffffff;
  uint32_t g1 = h1 + c; c = g1 >> 26; g1 &= 0x3ffffff;
  uint32_t g2 = h2 + c; c = g2 >> 26; g2 &= 0x3ffffff;
  uint32_t g3 = h3 + c; c = g3 >> 26; g3 &= 0x3ffffff;
  uint32_t g4 = h4 + c - (1u << 26);
  uint32_t mask = (g4 >> 31) - 1;   // all ones if h >= p
  h0 = (h0 & ~mask) | (g0 & mask);
  h1 = (h1 & ~mask) | (g1 & mask);
  h2 = (h2 & ~mask) | (g2 & mask);
  h3 = (h3 & ~mask) | (g3 & mask);
  h4 = (h4 & ~mask) | (g4 & mask);
  // h = h + s (mod 2^128)
  uint64_t f0 = (uint64_t(h0) | uint64_t(h1) << 26) & 0xffffffff;
  uint64_t f1 = (uint64_t(h1) >> 6 | uint64_t(h2) << 20) & 0xffffffff;
  uint64_t f2 = (uint64_t(h2) >> 12 | uint64_t(h3) << 14) & 0xffffffff;
  uint64_t f3 = (uint64_t(h3) >> 18 | uint64_t(h4) << 8) & 0xffffffff;
  f0 += le32(k + 16);
  f1 += le32(k + 20) + (f0 >> 32);
  f2 += le32(k + 24) + (f1 >> 32);
  f3 += le32(k + 28) + (f2 >> 32);
  uint8_t tag[16];
  put_le32(tag, uint32_t(f0));
  put_le32(tag + 4, uint32_t(f1));
  put_le32(tag + 8, uint32_t(f2));
  put_le32(tag + 12, uint32_t(f3));
  return std::string(reinterpret_cast<char*>(tag), 16);
}

std::string aead_mac_data(const std::string& aad, const std::string& ct) {
  auto pad16 = [](std::string& s) { s.append((16 - s.size() % 16) % 16, '\0'); };
  std::string d = aad;
  pad16(d);
  d += ct;
  pad16(d);
  uint8_t lens[16];
  uint64_t a = aad.size(), c = ct.size();
  for (int i = 0; i < 8; i++) { lens[i] = uint8_t(a >> (8 * i)); lens[8 + i] = uint8_t(c >> (8 * i)); }
  d.append(reinterpret_cast<char*>(lens), 16);
  return d;
}
}  // namespace

std::string chacha20poly1305_seal(const std::string& key, const std::string& nonce, const std::string& aad, const std::string& plain) {
  std::string otk = chacha20(key, 0, nonce, std::string(32, '\0'));
  std::string ct = chacha20(key, 1, nonce, plain);
  return ct + poly1305(otk, aead_mac_data(aad, ct));
}

bool chacha20poly1305_open(const std::string& key, const std::string& nonce, const std::string& aad, const std::string& sealed,
                           std::string& plain) {
  if (sealed.size() < 16 || key.size() != 32 || nonce.size() != 12) return false;
  std::string ct = sealed.substr(0, sealed.size() - 16), tag = sealed.substr(sealed.size() - 16);
  std::string otk = chacha20(key, 0, nonce, std::string(32, '\0'));
  std::string want = poly1305(otk, aead_mac_data(aad, ct));
  uint8_t diff = 0;   // constant-time compare
  for (int i = 0; i < 16; i++) diff |= uint8_t(want[size_t(i)] ^ tag[size_t(i)]);
  if (diff) return false;
  plain = chacha20(key, 1, nonce, ct);
  return true;
}

// ---------------------------------------------------------------- base64 (RFC 4648)

std::string base64(const std::string& raw) {
  static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string o;
  size_t i = 0;
  for (; i + 2 < raw.size(); i += 3) {
    uint32_t v = uint32_t(uint8_t(raw[i])) << 16 | uint32_t(uint8_t(raw[i + 1])) << 8 | uint8_t(raw[i + 2]);
    o += t[v >> 18]; o += t[(v >> 12) & 63]; o += t[(v >> 6) & 63]; o += t[v & 63];
  }
  if (i + 1 == raw.size()) {
    uint32_t v = uint32_t(uint8_t(raw[i])) << 16;
    o += t[v >> 18]; o += t[(v >> 12) & 63]; o += "==";
  } else if (i + 2 == raw.size()) {
    uint32_t v = uint32_t(uint8_t(raw[i])) << 16 | uint32_t(uint8_t(raw[i + 1])) << 8;
    o += t[v >> 18]; o += t[(v >> 12) & 63]; o += t[(v >> 6) & 63]; o += '=';
  }
  return o;
}

bool unbase64(const std::string& b64, std::string& raw) {
  auto val = [](char c) { return c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : -1; };
  raw.clear();
  uint32_t acc = 0;
  int bits = 0;
  for (char c : b64) {
    if (c == '=') break;
    int v = val(c);
    if (v < 0) return false;
    acc = acc << 6 | uint32_t(v);
    bits += 6;
    if (bits >= 8) { bits -= 8; raw.push_back(char((acc >> bits) & 0xff)); }
  }
  return true;
}

}  // namespace rb

// ---------------------------------------------------------------- X25519 (RFC 7748)
// After TweetNaCl's crypto_scalarmult (public domain): field elements as sixteen 16-bit limbs, a constant-time ladder.

namespace rb {
namespace {
typedef int64_t gf[16];

void car25519(gf o) {
  for (int i = 0; i < 16; i++) {
    o[i] += (int64_t(1) << 16);
    int64_t c = o[i] >> 16;
    o[(i + 1) * (i < 15)] += c - 1 + 37 * (c - 1) * (i == 15);
    o[i] -= c * 65536;
  }
}
void sel25519(gf p, gf q, int b) {
  int64_t c = ~(int64_t(b) - 1);
  for (int i = 0; i < 16; i++) {
    int64_t t = c & (p[i] ^ q[i]);
    p[i] ^= t;
    q[i] ^= t;
  }
}
void pack25519(uint8_t* o, const gf n) {
  gf m, t;
  for (int i = 0; i < 16; i++) t[i] = n[i];
  car25519(t);
  car25519(t);
  car25519(t);
  for (int j = 0; j < 2; j++) {
    m[0] = t[0] - 0xffed;
    for (int i = 1; i < 15; i++) {
      m[i] = t[i] - 0xffff - ((m[i - 1] >> 16) & 1);
      m[i - 1] &= 0xffff;
    }
    m[15] = t[15] - 0x7fff - ((m[14] >> 16) & 1);
    int b = int((m[15] >> 16) & 1);
    m[14] &= 0xffff;
    sel25519(t, m, 1 - b);
  }
  for (int i = 0; i < 16; i++) {
    o[2 * i] = uint8_t(t[i] & 0xff);
    o[2 * i + 1] = uint8_t(t[i] >> 8);
  }
}
void unpack25519(gf o, const uint8_t* n) {
  for (int i = 0; i < 16; i++) o[i] = n[2 * i] + (int64_t(n[2 * i + 1]) << 8);
  o[15] &= 0x7fff;
}
void fadd(gf o, const gf a, const gf b) { for (int i = 0; i < 16; i++) o[i] = a[i] + b[i]; }
void fsub(gf o, const gf a, const gf b) { for (int i = 0; i < 16; i++) o[i] = a[i] - b[i]; }
void fmul(gf o, const gf a, const gf b) {
  int64_t t[31] = {0};
  for (int i = 0; i < 16; i++)
    for (int j = 0; j < 16; j++) t[i + j] += a[i] * b[j];
  for (int i = 0; i < 15; i++) t[i] += 38 * t[i + 16];
  for (int i = 0; i < 16; i++) o[i] = t[i];
  car25519(o);
  car25519(o);
}
void fsq(gf o, const gf a) { fmul(o, a, a); }
void inv25519(gf o, const gf in) {
  gf c;
  for (int a = 0; a < 16; a++) c[a] = in[a];
  for (int a = 253; a >= 0; a--) {
    fsq(c, c);
    if (a != 2 && a != 4) fmul(c, c, in);
  }
  for (int a = 0; a < 16; a++) o[a] = c[a];
}
}  // namespace

std::string x25519(const std::string& scalar, const std::string& point) {
  if (scalar.size() != 32 || point.size() != 32) return "";
  static const gf k121665 = {0xDB41, 1};
  uint8_t z[32];
  for (int i = 0; i < 32; i++) z[i] = uint8_t(scalar[size_t(i)]);
  z[31] = (z[31] & 127) | 64;
  z[0] &= 248;
  gf x, a = {0}, b, c = {0}, d = {0}, e, f;
  unpack25519(x, reinterpret_cast<const uint8_t*>(point.data()));
  for (int i = 0; i < 16; i++) b[i] = x[i];
  a[0] = d[0] = 1;
  for (int i = 254; i >= 0; --i) {
    int r = (z[i >> 3] >> (i & 7)) & 1;
    sel25519(a, b, r);
    sel25519(c, d, r);
    fadd(e, a, c);
    fsub(a, a, c);
    fadd(c, b, d);
    fsub(b, b, d);
    fsq(d, e);
    fsq(f, a);
    fmul(a, c, a);
    fmul(c, b, e);
    fadd(e, a, c);
    fsub(a, a, c);
    fsq(b, a);
    fsub(c, d, f);
    fmul(a, c, k121665);
    fadd(a, a, d);
    fmul(c, c, a);
    fmul(a, d, f);
    fmul(d, b, x);
    fsq(b, e);
    sel25519(a, b, r);
    sel25519(c, d, r);
  }
  inv25519(c, c);
  fmul(a, a, c);
  uint8_t out[32];
  pack25519(out, a);
  return std::string(reinterpret_cast<char*>(out), 32);
}

std::string x25519_base(const std::string& scalar) {
  std::string nine(32, '\0');
  nine[0] = 9;
  return x25519(scalar, nine);
}

}  // namespace rb
