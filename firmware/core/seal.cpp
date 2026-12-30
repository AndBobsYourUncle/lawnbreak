#include "seal.hpp"

#include "auth.hpp"
#include "crypto.hpp"

namespace rb {
namespace {
std::string be32(uint32_t i) { return std::string{char(i >> 24), char(i >> 16), char(i >> 8), char(i)}; }

std::string keystream_xor(const std::string& k_enc, const std::string& data) {
  std::string out = data;
  for (size_t i = 0; i < out.size(); i++) {
    if (i % 32 == 0) {
      std::string block = hmac_sha256(k_enc, be32(uint32_t(i / 32)));
      for (size_t j = 0; j < 32 && i + j < out.size(); j++) out[i + j] = char(out[i + j] ^ block[j]);
    }
  }
  return out;
}

bool keys(const std::string& shared, const std::string& eph, const std::string& nonce, const std::string& module_pub,
          std::string& k_enc, std::string& k_mac) {
  std::string okm = hkdf_sha256(shared, nonce, "lawnbreak seal v1" + eph + module_pub, 64);
  if (okm.size() != 64) return false;
  k_enc = okm.substr(0, 32);
  k_mac = okm.substr(32);
  return true;
}

bool same(const std::string& a, const std::string& b) {   // constant time
  if (a.size() != b.size()) return false;
  unsigned char d = 0;
  for (size_t i = 0; i < a.size(); i++) d |= static_cast<unsigned char>(a[i] ^ b[i]);
  return d == 0;
}
}  // namespace

bool open_sealed(const std::string& module_priv, const std::string& module_pub, const std::string& sealed_b64, std::string& plain,
                 size_t max_plain) {
  std::string raw;
  if (!unbase64(sealed_b64, raw) || raw.size() < 64 + 16 + 32 || raw.size() > 64 + 16 + max_plain + 32) return false;
  std::string eph = raw.substr(0, 64), nonce = raw.substr(64, 16);
  std::string ct = raw.substr(80, raw.size() - 80 - 32), tag = raw.substr(raw.size() - 32);
  std::string shared, k_enc, k_mac;
  if (!p256_shared(module_priv, eph, shared) || !keys(shared, eph, nonce, module_pub, k_enc, k_mac)) return false;
  if (!same(hmac_sha256(k_mac, eph + nonce + ct), tag)) return false;
  plain = keystream_xor(k_enc, ct);
  return true;
}

std::string seal_for(const std::string& module_pub, const std::string& plain) {
  std::string eph_priv, eph, shared, k_enc, k_mac;
  p256_keypair(eph_priv, eph);
  std::string nonce = random_bytes(16);
  if (!p256_shared(eph_priv, module_pub, shared) || !keys(shared, eph, nonce, module_pub, k_enc, k_mac)) return "";
  std::string ct = keystream_xor(k_enc, plain);
  return base64(eph + nonce + ct + hmac_sha256(k_mac, eph + nonce + ct));
}

}  // namespace rb
