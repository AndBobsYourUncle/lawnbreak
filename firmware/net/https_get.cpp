#include <algorithm>
#include <cctype>
#include "https_get.hpp"

#include <netdb.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cstdlib>

#include "tls.hpp"

namespace rb {
namespace {
// A dotted name (not an IP address, which a trailing dot breaks: "can't find 127.0.0.1") gets looked up exactly
static bool is_name(const std::string& h) {
#ifdef ESP_PLATFORM
  (void)h;
  return false;   // lwIP has no search domains to dodge, and may not take the trailing dot
#endif
  return h.find('.') != std::string::npos && h.back() != '.' && h.find(':') == std::string::npos &&
         std::any_of(h.begin(), h.end(), [](char c) { return std::isalpha(static_cast<unsigned char>(c)); });
}
}  // namespace

namespace {
bool https_call(const std::string& host, const std::string& head, const std::string& payload, int& status, std::string& body, std::string& err,
                size_t max_bytes = 1 << 20);
}

bool https_get(const std::string& host, const std::string& path, std::string& body, std::string& err) {
  int status = 0;
  std::string req = "GET " + path + " HTTP/1.0\r\nHost: " + host + "\r\nUser-Agent: lawnbreak-module/0.1 (+https://lawnbreak.com)\r\nAccept: application/json\r\n\r\n";
  if (!https_call(host, req, "", status, body, err)) return false;
  if (status != 200) { err = host + " said " + std::to_string(status); return false; }
  return true;
}

bool https_download(const std::string& host, const std::string& path, std::string& body, std::string& err, size_t max_bytes) {
  int status = 0;
  std::string req = "GET " + path + " HTTP/1.0\r\nHost: " + host + "\r\nUser-Agent: lawnbreak-module/0.1 (+https://lawnbreak.com)\r\n\r\n";
  if (!https_call(host, req, "", status, body, err, max_bytes)) return false;
  if (status != 200) { err = host + " said " + std::to_string(status); return false; }
  return true;
}

bool https_post(const std::string& host, const std::string& path, const std::string& json, int& status, std::string& reply, std::string& err) {
  std::string req = "POST " + path + " HTTP/1.0\r\nHost: " + host + "\r\nUser-Agent: lawnbreak-module/0.1 (+https://lawnbreak.com)\r\n"
                    "Content-Type: application/json\r\nContent-Length: " + std::to_string(json.size()) + "\r\n\r\n";
  return https_call(host, req, json, status, reply, err);
}

namespace {
bool https_call(const std::string& host, const std::string& head, const std::string& payload, int& status, std::string& body, std::string& err,
                size_t max_bytes) {
  if (!tls_available()) { (void)payload, (void)status, (void)body; err = "this build has no TLS"; return false; }
  addrinfo hints{}, *res = nullptr;
  hints.ai_socktype = SOCK_STREAM;
  std::string exact = is_name(host) ? host + "." : host;   // no search domain (relay_client.cpp)
  if (getaddrinfo(exact.c_str(), "443", &hints, &res) != 0 || !res) { err = "can't find " + host; return false; }
  int fd = -1;
  for (addrinfo* a = res; a; a = a->ai_next) {
    fd = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
    if (fd >= 0 && connect(fd, a->ai_addr, a->ai_addrlen) == 0) break;
    if (fd >= 0) close(fd);
    fd = -1;
  }
  freeaddrinfo(res);
  if (fd < 0) { err = "can't connect to " + host; return false; }
  timeval tv{15, 0};
  setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
  setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
  Tls* t = tls_start(fd, host, err);
  bool ok = false;
  if (t) {
    // HTTP/1.0: no chunked replies, the server closes when done
    std::string req = head + payload;
    if (tls_write(t, req.data(), req.size()) <= 0) {
      err = "couldn't send to " + host;
    } else {
      std::string all;
      char buf[4096];
      ssize_t n;
      bool sized = false;
      std::string too_big;
      while ((n = tls_read(t, buf, sizeof buf)) > 0 && all.size() < max_bytes + 4096) {
        all.append(buf, size_t(n));
        if (!sized && all.find("\r\n\r\n") != std::string::npos) {   // the headers are in: make room for the whole body once
          sized = true;
          std::string low = all.substr(0, all.find("\r\n\r\n"));
          for (char& c : low) c = char(std::tolower(static_cast<unsigned char>(c)));
          size_t cl = low.find("content-length:");
          if (cl != std::string::npos) {
            size_t len = size_t(std::strtoull(low.c_str() + cl + 15, nullptr, 10));
            if (len > max_bytes) { too_big = "too big (" + std::to_string(len) + " bytes)"; break; }
            all.reserve(low.size() + 4 + len);
          }
        }
      }
      if (all.size() > max_bytes + 4096) too_big = "too big";
      size_t sp = all.find(' '), hdr = all.find("\r\n\r\n");
      if (!too_big.empty()) err = too_big;
      else if (sp == std::string::npos || hdr == std::string::npos) err = "no reply from " + host;
      else { status = std::atoi(all.c_str() + sp + 1); all.erase(0, hdr + 4); body = std::move(all); ok = true; }   // not a second copy of a 2 MB image
    }
    tls_end(t);
  }
  close(fd);
  return ok;
}
}  // namespace

}  // namespace rb
