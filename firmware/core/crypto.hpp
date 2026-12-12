// Crypto for the remote tunnel (docs/relay.md): P-256 key agreement, HKDF-SHA256 and
// ChaCha20-Poly1305. The same primitives as Apple's CryptoKit, so the iOS app can talk to this directly.
// Byte strings are std::string (raw bytes).
#pragma once
#include <string>

namespace rb {

std::string random_bytes(size_t n);   // OS randomness (/dev/urandom; the ESP32's hardware RNG later)

// P-256: keys are 32-byte private / 64-byte public (X||Y, as CryptoKit's rawRepresentation).
bool p256_keypair(std::string& priv, std::string& pub);
// ECDH shared secret: the 32-byte X coordinate (CryptoKit's SharedSecret).
bool p256_shared(const std::string& priv, const std::string& peer_pub, std::string& secret);

std::string hmac_sha256(const std::string& key, const std::string& msg);
std::string pbkdf2_sha256(const std::string& pw, const std::string& salt, int iters);   // one 32-byte block (core/api_web.cpp)
// RFC 5869 extract-and-expand.
std::string hkdf_sha256(const std::string& ikm, const std::string& salt, const std::string& info, size_t len);

// RFC 8439 AEAD. seal returns ciphertext || 16-byte tag; open returns false if the tag doesn't match.
std::string chacha20poly1305_seal(const std::string& key, const std::string& nonce12, const std::string& aad,
                                  const std::string& plain);
bool chacha20poly1305_open(const std::string& key, const std::string& nonce12, const std::string& aad,
                           const std::string& sealed, std::string& plain);

// X25519 (RFC 7748), for Home Assistant's encrypted ESPHome API (core/esphome.cpp): 32-byte scalar and u-coordinate.
std::string x25519(const std::string& scalar, const std::string& point);
std::string x25519_base(const std::string& scalar);   // the public key for a private one

std::string base64(const std::string& raw);
bool unbase64(const std::string& b64, std::string& raw);

}  // namespace rb
