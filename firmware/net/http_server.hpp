// Minimal HTTP/1.1 server on POSIX sockets: one thread per connection, Connection: close, plus a
// Server-Sent Events stream. Written for this module only (no third-party code, no licence ties).
// POSIX sockets and std::thread also exist on ESP-IDF (lwIP + pthreads), so this ports as is.
#pragma once
#include <atomic>
#include <functional>
#include <map>
#include <string>

#include "../core/api.hpp"

namespace rb {

class HttpServer {
 public:
  struct Handlers {
    std::function<Response(const std::string& method, const std::string& path, const std::string& body,
                           const std::map<std::string, std::string>& headers)> request;
    // GET /api/events: 200 to open the stream, anything else is sent as the refusal.
    std::function<Response(const std::string& path, const std::map<std::string, std::string>& headers)> authorize_events;
    // For GET /api/events: current state as JSON, and a wait for the next change.
    std::function<std::string()> snapshot;
    std::function<uint64_t(uint64_t seen, int timeout_ms)> wait_change;
  };

  // loopback: only this device can connect (the app's built-in demo controller)
  HttpServer(int port, Handlers h, bool loopback = false) : port_(port), h_(std::move(h)), loopback_(loopback) {}
  // Blocks, accepting connections. Returns false if the port can't be opened.
  bool serve();

 private:
  void connection(int fd);
  void events(int fd);

  int port_;
  Handlers h_;
  bool loopback_ = false;
  std::atomic<int> active_{0};
};

}  // namespace rb
