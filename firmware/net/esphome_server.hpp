// Home Assistant's ESPHome integration connects here (port 6053; core/esphome.hpp has the protocol, docs/home-assistant.md
// the setup). Each connection gets its own thread: the encrypted handshake with the module's key, then the device's
// info, its entities, their states as they change, the watering events, and Home Assistant's commands.
#pragma once
#include <atomic>
#include <functional>
#include <string>
#include <vector>

#include "../core/api.hpp"

namespace rb {

class EsphomeServer {
 public:
  // node: the module's name on the network ("lawnbreak-1a2b"), as advertised over mDNS; mac: 12 lowercase hex digits.
  // web_port: where the module's web page is (Home Assistant links to it).
  EsphomeServer(Api& api, std::string node, std::string mac, std::function<uint64_t()> version, int web_port = 80, int port = 6053);
  void start();     // listens on its own thread
  void restart();   // the settings changed (a new key, on or off, what Home Assistant may do): drop every connection
  int port() const { return port_; }

 private:
  void listen_loop();
  void serve(int fd);
  Api& api_;
  std::string node_, mac_;
  std::function<uint64_t()> version_;
  int web_port_, port_;
  std::atomic<uint64_t> generation_{0};
  std::atomic<int> clients_{0};
};

// The mDNS TXT records Home Assistant's discovery reads (_esphomelib._tcp): (key, value) pairs.
std::vector<std::pair<std::string, std::string>> esphome_txt(Api& api, const std::string& mac);

}  // namespace rb
