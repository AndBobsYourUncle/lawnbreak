#include "esphome.hpp"

#include <cstring>

#include "auth.hpp"   // sha256
#include "crypto.hpp"

namespace rb::esphome {

// ---------------------------------------------------------------- protobuf

void Pb::varint(int field, uint64_t v) {
  uint64_t tag = uint64_t(field) << 3;
  auto put = [&](uint64_t x) {
    while (x >= 0x80) { out.push_back(char(x | 0x80)); x >>= 7; }
    out.push_back(char(x));
  };
  put(tag);
  put(v);
}

void Pb::fixed32(int field, uint32_t v) {
  out.push_back(char(field << 3 | 5));
  for (int i = 0; i < 4; i++) out.push_back(char(v >> (8 * i)));
}

void Pb::flt(int field, float v) {
  uint32_t bits;
  memcpy(&bits, &v, 4);
  fixed32(field, bits);
}

void Pb::str(int field, const std::string& s) {
  if (s.empty()) return;
  uint64_t tag = uint64_t(field) << 3 | 2, n = s.size();
  while (tag >= 0x80) { out.push_back(char(tag | 0x80)); tag >>= 7; }
  out.push_back(char(tag));
  while (n >= 0x80) { out.push_back(char(n | 0x80)); n >>= 7; }
  out.push_back(char(n));
  out += s;
}

float PbField::f() const {
  uint32_t bits = uint32_t(v);
  float x;
  memcpy(&x, &bits, 4);
  return x;
}

bool pb_parse(const std::string& in, std::vector<PbField>& out) {
  size_t i = 0;
  auto varint = [&](uint64_t& v) {
    v = 0;
    for (int shift = 0; shift < 64; shift += 7) {
      if (i >= in.size()) return false;
      uint8_t b = uint8_t(in[i++]);
      v |= uint64_t(b & 0x7f) << shift;
      if (!(b & 0x80)) return true;
    }
    return false;
  };
  while (i < in.size()) {
    uint64_t tag;
    if (!varint(tag)) return false;
    PbField f;
    f.num = int(tag >> 3);
    f.wire = int(tag & 7);
    if (f.wire == 0) {
      if (!varint(f.v)) return false;
    } else if (f.wire == 5) {
      if (i + 4 > in.size()) return false;
      for (int k = 0; k < 4; k++) f.v |= uint64_t(uint8_t(in[i + size_t(k)])) << (8 * k);
      i += 4;
    } else if (f.wire == 1) {
      if (i + 8 > in.size()) return false;
      for (int k = 0; k < 8; k++) f.v |= uint64_t(uint8_t(in[i + size_t(k)])) << (8 * k);
      i += 8;
    } else if (f.wire == 2) {
      uint64_t n;
      if (!varint(n) || n > in.size() - i) return false;
      f.bytes = in.substr(i, size_t(n));
      i += size_t(n);
    } else {
      return false;
    }
    out.push_back(std::move(f));
  }
  return true;
}

const PbField* pb_get(const std::vector<PbField>& fs, int num) {
  for (auto& f : fs)
    if (f.num == num) return &f;
  return nullptr;
}

// ---------------------------------------------------------------- Noise_NNpsk0_25519_ChaChaPoly_SHA256, responder

namespace {
const char kProtocol[] = "Noise_NNpsk0_25519_ChaChaPoly_SHA256";

std::string nonce(uint64_t n) {   // 32 bits of zeros, then the counter little-endian
  std::string o(4, '\0');
  for (int i = 0; i < 8; i++) o.push_back(char(n >> (8 * i)));
  return o;
}
// Noise's HKDF: two or three 32-byte outputs, chained from HMAC(ck, ikm).
void hkdf(const std::string& ck, const std::string& ikm, std::string& o1, std::string& o2, std::string* o3 = nullptr) {
  std::string tk = hmac_sha256(ck, ikm);
  o1 = hmac_sha256(tk, std::string(1, '\x01'));
  o2 = hmac_sha256(tk, o1 + '\x02');
  if (o3) *o3 = hmac_sha256(tk, o2 + '\x03');
}
}  // namespace

void Noise::mix_hash(const std::string& d) { h_ = sha256(h_ + d); }

void Noise::mix_key(const std::string& ikm) {
  std::string ck, k;
  hkdf(ck_, ikm, ck, k);
  ck_ = ck;
  k_ = k;
  n_ = 0;
}

std::string Noise::respond(const std::string& msg, const std::string& e_priv) {
  if (psk_.size() != 32 || msg.size() < 32 + 16 || e_priv.size() != 32) return "";
  h_ = sha256(kProtocol);   // the name is longer than 32 bytes: hashed
  ck_ = h_;
  mix_hash(prologue_);
  // <- psk, e, payload
  std::string ck, th, tk;
  hkdf(ck_, psk_, ck, th, &tk);
  ck_ = ck;
  mix_hash(th);
  k_ = tk;
  n_ = 0;
  std::string re = msg.substr(0, 32);
  mix_hash(re);
  mix_key(re);   // psk handshakes mix e into the key too
  std::string sealed = msg.substr(32), payload;
  if (!chacha20poly1305_open(k_, nonce(n_), h_, sealed, payload)) return "";
  n_++;
  mix_hash(sealed);
  // -> e, ee, payload (empty)
  std::string e_pub = x25519_base(e_priv);
  mix_hash(e_pub);
  mix_key(e_pub);
  mix_key(x25519(e_priv, re));
  std::string ct = chacha20poly1305_seal(k_, nonce(n_), h_, "");
  n_++;
  mix_hash(ct);
  // split: the initiator sends with the first key, we send with the second
  hkdf(ck_, "", recv_k_, send_k_);
  send_n_ = recv_n_ = 0;
  ready_ = true;
  return e_pub + ct;
}

std::string Noise::encrypt(const std::string& plain) { return chacha20poly1305_seal(send_k_, nonce(send_n_++), "", plain); }

bool Noise::decrypt(const std::string& sealed, std::string& plain) {
  return chacha20poly1305_open(recv_k_, nonce(recv_n_++), "", sealed, plain);
}

// ---------------------------------------------------------------- frames

long frame_length(const std::string& buf) {
  if (buf.empty()) return 0;
  if (uint8_t(buf[0]) != 0x01) return -1;
  if (buf.size() < 3) return 0;
  return 3 + (long(uint8_t(buf[1])) << 8 | uint8_t(buf[2]));
}

std::string frame(const std::string& payload) {
  return std::string{char(0x01), char(payload.size() >> 8), char(payload.size() & 0xff)} + payload;
}

std::string message(uint16_t type, const std::string& pb) {
  return std::string{char(type >> 8), char(type & 0xff), char(pb.size() >> 8), char(pb.size() & 0xff)} + pb;
}

bool split_message(const std::string& plain, uint16_t& type, std::string& pb) {
  if (plain.size() < 4) return false;
  type = uint16_t(uint8_t(plain[0]) << 8 | uint8_t(plain[1]));
  size_t n = size_t(uint8_t(plain[2])) << 8 | uint8_t(plain[3]);
  if (plain.size() < 4 + n) return false;
  pb = plain.substr(4, n);
  return true;
}

uint32_t key_for(const std::string& object_id) {
  uint32_t h = 2166136261u;
  for (unsigned char c : object_id) {
    h *= 16777619u;
    h ^= c;
  }
  return h;
}

}  // namespace rb::esphome
