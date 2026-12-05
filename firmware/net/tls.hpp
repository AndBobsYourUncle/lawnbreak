// TLS for the module's outgoing connections (the relay, the weather and alert services, an MQTT broker).
// One implementation per platform:
//   net/tls_openssl.cpp      Linux (the Pi): the system's OpenSSL and root certificates
//   net/tls_none.cpp         the simulator and tests: no TLS ("this build has no TLS")
//   platform/esp32/tls_esp.cpp   ESP-IDF: mbedTLS with ESP-IDF's bundle of common root certificates
// Every one checks the certificate chain and that it's for `host`.
#pragma once
#include <cstddef>
#include <string>
#include <sys/types.h>

namespace rb {

struct Tls;   // a TLS session over a connected socket

bool tls_available();
// Starts TLS on a connected socket. nullptr and `err` on failure; the socket stays the caller's to close.
Tls* tls_start(int fd, const std::string& host, std::string& err);
ssize_t tls_write(Tls* t, const char* p, size_t n);
ssize_t tls_read(Tls* t, char* p, size_t n);   // 0 when closed, < 0 on error or timeout
bool tls_pending(Tls* t);                      // decrypted bytes waiting (poll() can't see them)
void tls_end(Tls* t);                          // closes the session and frees it (not the socket)

}  // namespace rb
