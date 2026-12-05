// Dials out to the owner's relay and carries the encrypted tunnel over it (docs/relay.md).
// POSIX sockets; wss:// uses OpenSSL when built with RB_TLS (the Pi), ws:// is for local testing.
// The ESP32 port will swap this file for esp_websocket_client; Tunnel stays as is.
#pragma once
#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

#include "../core/api.hpp"
#include "../core/tunnel.hpp"

namespace rb {

class RelayClient {
 public:
  RelayClient(Api& api, std::string module_id, std::function<uint64_t()> version);
  void start();     // runs forever on its own thread
  void restart();   // the relay setting changed: drop the connection and dial the new one

 private:
  void run();
  bool session(const std::string& url, const std::string& token);   // one connection; false on failure
  bool send_frame(int opcode, const std::string& payload);

  Api& api_;
  std::string id_;
  Tunnel tunnel_;
  std::atomic<uint64_t> generation_{0};
  std::mutex wmu_;
  struct Conn;
  Conn* conn_ = nullptr;
};

}  // namespace rb
