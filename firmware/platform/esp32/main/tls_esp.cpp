// TLS on the ESP32: mbedTLS over the socket the caller connected, checked against ESP-IDF's bundle of
// common root certificates and the host name (net/tls.hpp).
#include "tls.hpp"

#include <sys/socket.h>
#include <cerrno>

#include "esp_crt_bundle.h"
#include "mbedtls/ssl.h"
#include "psa/crypto.h"

namespace rb {

struct Tls {
  int fd = -1;
  mbedtls_ssl_context ssl;
  mbedtls_ssl_config conf;
};

namespace {
int bio_send(void* ctx, const unsigned char* buf, size_t len) {
  int n = ::send(static_cast<Tls*>(ctx)->fd, buf, len, 0);
  if (n < 0) return (errno == EAGAIN || errno == EWOULDBLOCK) ? MBEDTLS_ERR_SSL_WANT_WRITE : MBEDTLS_ERR_SSL_INTERNAL_ERROR;
  return n;
}
int bio_recv(void* ctx, unsigned char* buf, size_t len) {
  int n = ::recv(static_cast<Tls*>(ctx)->fd, buf, len, 0);
  if (n < 0) return (errno == EAGAIN || errno == EWOULDBLOCK) ? MBEDTLS_ERR_SSL_TIMEOUT : MBEDTLS_ERR_SSL_INTERNAL_ERROR;
  return n;   // 0: the peer closed
}
}  // namespace

bool tls_available() { return true; }

Tls* tls_start(int fd, const std::string& host, std::string& err) {
  auto* t = new Tls;
  t->fd = fd;
  mbedtls_ssl_init(&t->ssl);
  mbedtls_ssl_config_init(&t->conf);
  // mbedTLS 4: randomness comes from PSA crypto (the hardware RNG), no DRBG to set up
  int r = psa_crypto_init() == PSA_SUCCESS ? 0 : -1;
  if (!r) r = mbedtls_ssl_config_defaults(&t->conf, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT);
  if (!r) {
    mbedtls_ssl_conf_authmode(&t->conf, MBEDTLS_SSL_VERIFY_REQUIRED);
    r = esp_crt_bundle_attach(&t->conf);
  }
  if (!r) r = mbedtls_ssl_setup(&t->ssl, &t->conf);
  if (!r) r = mbedtls_ssl_set_hostname(&t->ssl, host.c_str());   // SNI, and the name the certificate must carry
  if (!r) {
    mbedtls_ssl_set_bio(&t->ssl, t, bio_send, bio_recv, nullptr);
    while ((r = mbedtls_ssl_handshake(&t->ssl)) == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) {}
  }
  if (r || mbedtls_ssl_get_verify_result(&t->ssl) != 0) {
    err = "TLS to " + host + " failed (certificate?)";
    tls_end(t);
    return nullptr;
  }
  return t;
}

ssize_t tls_write(Tls* t, const char* p, size_t n) {
  int r;
  while ((r = mbedtls_ssl_write(&t->ssl, reinterpret_cast<const unsigned char*>(p), n)) == MBEDTLS_ERR_SSL_WANT_WRITE) {}
  return r < 0 ? -1 : r;
}

ssize_t tls_read(Tls* t, char* p, size_t n) {
  int r = mbedtls_ssl_read(&t->ssl, reinterpret_cast<unsigned char*>(p), n);
  if (r == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY) return 0;
  return r < 0 ? -1 : r;
}

bool tls_pending(Tls* t) { return mbedtls_ssl_get_bytes_avail(&t->ssl) > 0; }

void tls_end(Tls* t) {
  if (!t) return;
  mbedtls_ssl_close_notify(&t->ssl);
  mbedtls_ssl_free(&t->ssl);
  mbedtls_ssl_config_free(&t->conf);
  delete t;
}

}  // namespace rb
