#include <algorithm>
#include <cctype>
#include "relay_client.hpp"

#include <netdb.h>
#include <sys/poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <chrono>
#include <cstring>

#include "../core/crypto.hpp"
#include "../core/json.hpp"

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

// A TCP connection, optionally wrapped in TLS.
struct RelayClient::Conn {
  int fd = -1;
  Tls* tls = nullptr;
  ~Conn() {
    tls_end(tls);
    if (fd >= 0) close(fd);
  }
  ssize_t write_some(const char* p, size_t n) { return tls ? tls_write(tls, p, n) : ::send(fd, p, n, 0); }
  ssize_t read_some(char* p, size_t n) { return tls ? tls_read(tls, p, n) : ::recv(fd, p, n, 0); }
  bool pending() const { return tls && tls_pending(tls); }
  bool write_all(const std::string& s) {
    size_t off = 0;
    while (off < s.size()) {
      ssize_t n = write_some(s.data() + off, s.size() - off);
      if (n <= 0) return false;
      off += size_t(n);
    }
    return true;
  }
  bool read_exact(char* p, size_t n) {
    while (n) {
      ssize_t r = read_some(p, n);
      if (r <= 0) return false;
      p += r;
      n -= size_t(r);
    }
    return true;
  }
};

RelayClient::RelayClient(Api& api, std::string module_id, std::function<uint64_t()> version)
    : api_(api), id_(std::move(module_id)),
      tunnel_(api, api.box_priv(), api.box_pub(), std::move(version), [this](uint32_t chan, const std::string& payload) {
        std::string f(4, '\0');
        for (int i = 0; i < 4; i++) f[size_t(i)] = char(chan >> (24 - 8 * i));
        send_frame(0x2, f + payload);
      }) {}

void RelayClient::start() {
  std::thread([this] { run(); }).detach();
}

void RelayClient::restart() {
  generation_++;
  std::lock_guard<std::mutex> g(wmu_);
  if (conn_) shutdown(conn_->fd, SHUT_RDWR);   // wakes the reader; run() then dials the new setting
}

bool RelayClient::send_frame(int opcode, const std::string& payload) {
  std::lock_guard<std::mutex> g(wmu_);
  if (!conn_) return false;
  std::string h;
  h.push_back(char(0x80 | opcode));
  size_t n = payload.size();
  if (n < 126) {
    h.push_back(char(0x80 | n));
  } else if (n < 65536) {
    h.push_back(char(0x80 | 126));
    h.push_back(char(n >> 8));
    h.push_back(char(n & 0xff));
  } else {
    h.push_back(char(0x80 | 127));
    for (int i = 7; i >= 0; i--) h.push_back(char((uint64_t(n) >> (8 * i)) & 0xff));
  }
  std::string mask = random_bytes(4);   // clients must mask (RFC 6455)
  h += mask;
  std::string body = payload;
  for (size_t i = 0; i < body.size(); i++) body[i] = char(body[i] ^ mask[i % 4]);
  return conn_->write_all(h + body);
}

void RelayClient::run() {
  int backoff = 2;
  for (;;) {
    std::string url = api_.relay_url(), token = api_.relay_token();
    if (url.empty()) {
      api_.set_relay_state(false, "");
      std::this_thread::sleep_for(std::chrono::seconds(2));
      continue;
    }
    uint64_t gen = generation_;
    auto t0 = std::chrono::steady_clock::now();
    bool ok = session(url, token);
    tunnel_.close_all();
    if (generation_ != gen) { backoff = 2; continue; }   // the setting changed: dial again now
    if (ok || std::chrono::steady_clock::now() - t0 > std::chrono::minutes(1)) backoff = 2;
    for (int i = 0; i < backoff * 10 && generation_ == gen; i++) std::this_thread::sleep_for(std::chrono::milliseconds(100));
    backoff = std::min(backoff * 2, 60);
  }
}

bool RelayClient::session(const std::string& url, const std::string& token) {
  bool tls = url.rfind("wss://", 0) == 0;
  std::string rest = url.substr(tls ? 6 : 5);
  size_t slash = rest.find('/');
  std::string hostport = rest.substr(0, slash), base = slash == std::string::npos ? "" : rest.substr(slash);
  while (!base.empty() && base.back() == '/') base.pop_back();
  std::string host = hostport, port = tls ? "443" : "80";
  size_t colon = hostport.rfind(':');
  if (colon != std::string::npos) { host = hostport.substr(0, colon); port = hostport.substr(colon + 1); }

  auto fail = [&](const std::string& why) { api_.set_relay_state(false, why); return false; };
  if (tls && !tls_available()) return fail("this build has no TLS: use ws:// for testing");
  addrinfo hints{}, *res = nullptr;
  hints.ai_socktype = SOCK_STREAM;
  // the exact name only (trailing dot): never with the home network's search domain appended, which on a network
  // with a catch-all domain answers for any name and sends us to the wrong server while the real name is new
  std::string exact = is_name(host) ? host + "." : host;
  if (getaddrinfo(exact.c_str(), port.c_str(), &hints, &res) != 0 || !res) return fail("can't find " + host);
  auto* c = new Conn;
  for (addrinfo* a = res; a; a = a->ai_next) {
    c->fd = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
    if (c->fd >= 0 && connect(c->fd, a->ai_addr, a->ai_addrlen) == 0) break;
    if (c->fd >= 0) close(c->fd);
    c->fd = -1;
  }
  freeaddrinfo(res);
  if (c->fd < 0) { delete c; return fail("can't connect to " + host); }
  timeval tv{20, 0};
  setsockopt(c->fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
  if (tls) {
    std::string terr;
    c->tls = tls_start(c->fd, host, terr);
    if (!c->tls) { delete c; return fail(terr); }
  }
  // WebSocket upgrade
  std::string key = base64(random_bytes(16));
  std::string req = "GET " + base + "/m/" + id_ + " HTTP/1.1\r\nHost: " + host + "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                    "Sec-WebSocket-Key: " + key + "\r\nSec-WebSocket-Version: 13\r\nUser-Agent: lawnbreak-module\r\n\r\n";
  std::string head;
  char ch;
  if (!c->write_all(req)) { delete c; return fail("relay closed the connection"); }
  while (head.find("\r\n\r\n") == std::string::npos && head.size() < 4096) {
    if (!c->read_exact(&ch, 1)) { delete c; return fail("relay closed the connection"); }
    head += ch;
  }
  if (head.find(" 101 ") == std::string::npos) { delete c; return fail("relay refused the upgrade: " + head.substr(0, head.find("\r\n"))); }
  {
    std::lock_guard<std::mutex> g(wmu_);
    conn_ = c;
  }
  auto drop = [&](const std::string& why) {
    {
      std::lock_guard<std::mutex> g(wmu_);
      conn_ = nullptr;
    }
    delete c;
    api_.set_relay_state(false, why);
    return false;
  };
  send_frame(0x1, "{\"t\":\"hello\",\"token\":" + json::str(token) + "}");

  // read loop: tunnel frames in, keepalives out, status pushes on each tick
  bool hello_ok = false;
  auto last_ping = std::chrono::steady_clock::now();
  auto last_heard = last_ping;
  for (;;) {
    pollfd p{c->fd, POLLIN, 0};
    int pr = c->pending() ? 1 : poll(&p, 1, 250);
    if (pr < 0) return drop("connection error");
    if (hello_ok) tunnel_.tick();
    auto now = std::chrono::steady_clock::now();
    if (now - last_ping > std::chrono::seconds(10)) {
      send_frame(0x1, "ping");   // answered by the relay without waking it (Cloudflare auto-response)
      last_ping = now;
    }
    // Every ping gets a "pong" within a fraction of a second, so 25 s of silence (two missed) means the connection is dead even though our side still looks open (a
    // router or network change drops it without telling us). Without this the kernel took ~15 minutes to notice,
    // and all that time the relay had no way to reach us: phones away from home just hung on "Connecting…".
    if (now - last_heard > std::chrono::seconds(25)) return drop("no answer from the relay");
    if (pr == 0) continue;
    unsigned char h2[2];
    if (!c->read_exact(reinterpret_cast<char*>(h2), 2)) return drop("relay closed the connection");
    last_heard = std::chrono::steady_clock::now();
    int op = h2[0] & 0x0f;
    uint64_t len = h2[1] & 0x7f;
    if (len == 126) {
      unsigned char e[2];
      if (!c->read_exact(reinterpret_cast<char*>(e), 2)) return drop("relay closed the connection");
      len = uint64_t(e[0]) << 8 | e[1];
    } else if (len == 127) {
      unsigned char e[8];
      if (!c->read_exact(reinterpret_cast<char*>(e), 8)) return drop("relay closed the connection");
      len = 0;
      for (int i = 0; i < 8; i++) len = len << 8 | e[i];
    }
    if (len > 1 << 20) return drop("oversized frame from the relay");
    std::string payload(size_t(len), '\0');
    if (len && !c->read_exact(&payload[0], size_t(len))) return drop("relay closed the connection");
    if (op == 0x8) return drop("relay closed the connection");
    if (op == 0x9) { send_frame(0xA, payload); continue; }   // ping -> pong
    if (op == 0x1) {
      std::string t;
      json::get_string(payload, "t", t);
      long chan = 0;
      json::get_int(payload, "c", chan);
      if (t == "ok") { hello_ok = true; api_.set_relay_state(true, ""); }
      else if (t == "open") tunnel_.opened(uint32_t(chan));
      else if (t == "close") tunnel_.closed(uint32_t(chan));
      continue;
    }
    if (op == 0x2 && payload.size() >= 4 && hello_ok) {
      uint32_t chan = uint32_t(uint8_t(payload[0])) << 24 | uint32_t(uint8_t(payload[1])) << 16 | uint32_t(uint8_t(payload[2])) << 8 | uint8_t(payload[3]);
      tunnel_.frame(chan, payload.substr(4));
    }
  }
}

}  // namespace rb
