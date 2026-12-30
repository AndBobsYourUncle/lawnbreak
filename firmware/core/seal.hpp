// Sealed secrets: a short secret (a Wi-Fi password, the page's login password) encrypted by a browser or the app to
// the module's own key (the box key the relay tunnel uses), so it can cross the module's open setup network.
// Built only from what a page served over plain http:// can do in JavaScript (WebCrypto is switched off there):
// P-256 ECDH, SHA-256, HMAC. The page's side is in web/index.html (LBSeal.sealFor; make test-seal checks the two agree); the format:
//   base64( eph_pub[64] || nonce[16] || ciphertext || tag[32] )
//   shared = ECDH(module_priv, eph_pub)
//   k_enc||k_mac = HKDF-SHA256(shared, salt = nonce, info = "lawnbreak seal v1" || eph_pub || module_pub, 64)
//   ciphertext = plain XOR (HMAC(k_enc, be32(0)) || HMAC(k_enc, be32(1)) || ...)
//   tag = HMAC(k_mac, eph_pub || nonce || ciphertext)       (encrypt, then MAC)
#pragma once
#include <string>

namespace rb {

bool open_sealed(const std::string& module_priv, const std::string& module_pub, const std::string& sealed_b64, std::string& plain,
                 size_t max_plain = 256);
// The same, in C++: for tests and tools.
std::string seal_for(const std::string& module_pub, const std::string& plain);

}  // namespace rb
