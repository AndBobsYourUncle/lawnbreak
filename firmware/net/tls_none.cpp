#include "tls.hpp"

namespace rb {
struct Tls {};
bool tls_available() { return false; }
Tls* tls_start(int, const std::string&, std::string& err) { err = "this build has no TLS"; return nullptr; }
ssize_t tls_write(Tls*, const char*, size_t) { return -1; }
ssize_t tls_read(Tls*, char*, size_t) { return -1; }
bool tls_pending(Tls*) { return false; }
void tls_end(Tls*) {}
}  // namespace rb
