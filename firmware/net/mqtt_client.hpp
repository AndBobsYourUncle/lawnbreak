// Connects the module to the owner's MQTT broker for Home Assistant (docs/home-assistant.md): announces the device
// (discovery), keeps its state topic current, and passes commands to Api::mqtt_command. Reconnects with back-off.
// mqtts:// via OpenSSL when built with RB_TLS (the Pi). The ESP32 port will swap this for esp-mqtt.
#pragma once
#include <atomic>
#include <functional>
#include <mutex>
#include <map>
#include <string>

#include "../core/api.hpp"

namespace rb {

class MqttClient {
 public:
  MqttClient(Api& api, std::string module_id, std::function<uint64_t()> version);
  void start();
  void restart();   // settings changed

 private:
  void run();
  bool session(const Api::MqttConfig& c);
  bool send(const std::string& bytes);
  Api& api_;
  std::string id_;
  std::function<uint64_t()> version_;
  std::atomic<uint64_t> generation_{0};
  std::mutex wmu_;
  struct Conn;
  Conn* conn_ = nullptr;
  std::map<std::string, std::string> announced_;   // discovery topic -> config last published (resend changes, retract leftovers)
};

}  // namespace rb
