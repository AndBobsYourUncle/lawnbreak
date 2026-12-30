#include "http_server.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <thread>

namespace rb {

namespace {

constexpr int kMaxConnections = 16;
constexpr size_t kMaxHeader = 8192, kMaxBody = 4096;
constexpr size_t kMaxUpdate = 3 * 1024 * 1024;   // POST /api/update: a firmware image (an app slot is 3 MB)

bool send_all(int fd, const std::string& s) {
  size_t off = 0;
  while (off < s.size()) {
#ifdef MSG_NOSIGNAL
    ssize_t n = send(fd, s.data() + off, s.size() - off, MSG_NOSIGNAL);
#else
    ssize_t n = send(fd, s.data() + off, s.size() - off, 0);
#endif
    if (n <= 0) return false;
    off += size_t(n);
  }
  return true;
}

const char* reason(int code) {
  switch (code) {
    case 200: return "OK";
    case 204: return "No Content";
    case 302: return "Found";
    case 400: return "Bad Request";
    case 401: return "Unauthorized";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 409: return "Conflict";
    case 413: return "Payload Too Large";
    case 503: return "Service Unavailable";
    default: return "Error";
  }
}

const char* kCors =
    "Access-Control-Allow-Origin: *\r\n"
    "Access-Control-Allow-Methods: GET, POST, PUT, DELETE, OPTIONS\r\n"
    "Access-Control-Allow-Headers: Content-Type, X-LB-Key, X-LB-Time, X-LB-Sig\r\n";

}  // namespace

bool HttpServer::serve() {
  auto open_socket = [this]() -> int {
    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) return -1;
    int one = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(uint16_t(port_));
    a.sin_addr.s_addr = htonl(loopback_ ? INADDR_LOOPBACK : INADDR_ANY);
    if (bind(s, reinterpret_cast<sockaddr*>(&a), sizeof a) < 0 || listen(s, 16) < 0) {
      close(s);
      return -1;
    }
    return s;
  };
  int s = open_socket();
  if (s < 0) return false;
  for (;;) {
    int fd = accept(s, nullptr, nullptr);
    if (fd < 0) {
      if (errno == EINTR || errno == ECONNABORTED || errno == EMFILE || errno == ENFILE) continue;
      // the listening socket itself is gone (iOS takes it back from a suspended app): open it again
      close(s);
      while ((s = open_socket()) < 0) std::this_thread::sleep_for(std::chrono::seconds(1));
      continue;
    }
#ifdef SO_NOSIGPIPE
    {   // Apple systems have no MSG_NOSIGNAL: a client gone mid-reply mustn't kill the app
      int on = 1;
      setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
    }
#endif
    if (active_ >= kMaxConnections) {
      send_all(fd, "HTTP/1.1 503 Service Unavailable\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
      close(fd);
      continue;
    }
    active_++;
    try {
      std::thread([this, fd] {
        connection(fd);
        close(fd);
        active_--;
      }).detach();
    } catch (const std::exception& e) {   // no memory for another thread: turn this one away, don't take the server down
      fprintf(stderr, "http: no thread for a connection (%s, %d open)\n", e.what(), int(active_));
      send_all(fd, "HTTP/1.1 503 Service Unavailable\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
      close(fd);
      active_--;
    }
  }
}

void HttpServer::connection(int fd) {
  timeval tv{10, 0};   // a client that stalls mid-request gets dropped
  setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
  std::string buf;
  char tmp[2048];
  size_t hdr_end;
  while ((hdr_end = buf.find("\r\n\r\n")) == std::string::npos) {
    if (buf.size() > kMaxHeader) return;
    ssize_t n = recv(fd, tmp, sizeof tmp, 0);
    if (n <= 0) return;
    buf.append(tmp, size_t(n));
  }
  std::string head = buf.substr(0, hdr_end);
  std::string body = buf.substr(hdr_end + 4);
  size_t sp1 = head.find(' '), sp2 = head.find(' ', sp1 + 1);
  if (sp1 == std::string::npos || sp2 == std::string::npos) return;
  std::string method = head.substr(0, sp1), path = head.substr(sp1 + 1, sp2 - sp1 - 1);

  size_t clen = 0;
  std::map<std::string, std::string> headers;   // only the X-LB-* signature headers (and Authorization, for the calendar)
  for (size_t p = head.find("\r\n"); p != std::string::npos; p = head.find("\r\n", p + 2)) {
    std::string line = head.substr(p + 2, head.find("\r\n", p + 2) - p - 2);
    if (line.size() > 15 && strncasecmp(line.c_str(), "content-length:", 15) == 0) clen = strtoul(line.c_str() + 15, nullptr, 10);
    if ((line.size() > 5 && strncasecmp(line.c_str(), "x-lb-", 5) == 0) || (line.size() > 14 && strncasecmp(line.c_str(), "authorization:", 14) == 0)) {
      size_t c = line.find(':');
      if (c == std::string::npos) continue;
      std::string k = line.substr(0, c), v = line.substr(c + 1);
      for (char& ch : k) ch = char(tolower((unsigned char)ch));
      while (!v.empty() && (v[0] == ' ' || v[0] == '\t')) v.erase(0, 1);
      while (!v.empty() && (v.back() == ' ' || v.back() == '\t')) v.pop_back();
      headers[k] = v;
    }
  }
  bool update = method == "POST" && path == "/api/update";
  bool photo = method == "PUT" && path.rfind("/api/valves/", 0) == 0 && path.size() > 6 && path.compare(path.size() - 6, 6, "/photo") == 0;
  bool restore = method == "POST" && path == "/api/restore";   // sealed and in base64: a third bigger
  if (clen > (update ? kMaxUpdate : restore ? Api::kMaxRestore * 3 / 2 : photo ? Api::kMaxPhoto : kMaxBody)) {
    send_all(fd, "HTTP/1.1 413 Payload Too Large\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
    return;
  }
  if (update || restore) body.reserve(clen);   // one allocation (PSRAM on the ESP32), not a doubling string
  while (body.size() < clen) {
    ssize_t n = recv(fd, tmp, sizeof tmp, 0);
    if (n <= 0) return;
    body.append(tmp, size_t(n));
  }

  if (method == "OPTIONS") {
    send_all(fd, std::string("HTTP/1.1 204 No Content\r\n") + kCors + "Content-Length: 0\r\nConnection: close\r\n\r\n");
    return;
  }
  if (method == "GET" && path.rfind("/api/events", 0) == 0) {
    Response a = h_.authorize_events ? h_.authorize_events(path, headers) : Response{200, "", ""};
    if (a.status == 200) {
      events(fd);
      return;
    }
    send_all(fd, "HTTP/1.1 " + std::to_string(a.status) + " " + reason(a.status) + "\r\nContent-Type: " + a.type + "\r\n" + kCors +
                     "Content-Length: " + std::to_string(a.body.size()) + "\r\nConnection: close\r\n\r\n" + a.body);
    return;
  }
  Response r = h_.request(method, path, body, headers);
  // calendar apps (and Home Assistant's Remote Calendar) log in with HTTP Basic when asked
  std::string challenge = r.status == 401 && path.find("calendar.ics") != std::string::npos ? "WWW-Authenticate: Basic realm=\"Lawnbreak calendar\"\r\n" : "";
  std::string out = "HTTP/1.1 " + std::to_string(r.status) + " " + reason(r.status) + "\r\n" + challenge +
                    (r.location.empty() ? "" : "Location: " + r.location + "\r\n") +
                    "Content-Type: " + r.type + "\r\n" + kCors + "Cache-Control: no-store\r\n" +
                    "Content-Length: " + std::to_string(r.body.size()) + "\r\nConnection: close\r\n\r\n" + r.body;
  send_all(fd, out);
}

// Server-Sent Events: a "status" event with the full state at once and after every change, and a
// comment line every 15 s so idle connections (and dead clients) are noticed.
void HttpServer::events(int fd) {
  int one = 1;
  setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
  if (!send_all(fd, std::string("HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nCache-Control: no-store\r\n") +
                        kCors + "Connection: keep-alive\r\n\r\n"))
    return;
  uint64_t seen = ~0ull;
  for (;;) {
    uint64_t v = h_.wait_change(seen, 15000);
    if (v != seen) {
      seen = v;
      if (!send_all(fd, "event: status\ndata: " + h_.snapshot() + "\n\n")) return;
    } else if (!send_all(fd, ": ping\n\n")) {
      return;
    }
  }
}

}  // namespace rb
