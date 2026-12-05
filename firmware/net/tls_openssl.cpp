#include "tls.hpp"

#include <openssl/ssl.h>
#include <openssl/x509v3.h>

namespace rb {

struct Tls {
  SSL_CTX* ctx = nullptr;
  SSL* ssl = nullptr;
};

bool tls_available() { return true; }

Tls* tls_start(int fd, const std::string& host, std::string& err) {
  auto* t = new Tls;
  t->ctx = SSL_CTX_new(TLS_client_method());
  SSL_CTX_set_default_verify_paths(t->ctx);
  SSL_CTX_set_verify(t->ctx, SSL_VERIFY_PEER, nullptr);
  t->ssl = SSL_new(t->ctx);
  SSL_set_tlsext_host_name(t->ssl, host.c_str());
  SSL_set1_host(t->ssl, host.c_str());   // the certificate must be for this host
  SSL_set_fd(t->ssl, fd);
  if (SSL_connect(t->ssl) != 1 || SSL_get_verify_result(t->ssl) != X509_V_OK) {
    err = "TLS to " + host + " failed (certificate?)";
    tls_end(t);
    return nullptr;
  }
  return t;
}

ssize_t tls_write(Tls* t, const char* p, size_t n) { return SSL_write(t->ssl, p, int(n)); }
ssize_t tls_read(Tls* t, char* p, size_t n) { return SSL_read(t->ssl, p, int(n)); }
bool tls_pending(Tls* t) { return SSL_pending(t->ssl) > 0; }

void tls_end(Tls* t) {
  if (!t) return;
  if (t->ssl) { SSL_shutdown(t->ssl); SSL_free(t->ssl); }
  if (t->ctx) SSL_CTX_free(t->ctx);
  delete t;
}

}  // namespace rb
