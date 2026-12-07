#include "esphome_server.hpp"

#include <netinet/in.h>
#include <sys/poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cctype>
#include <chrono>
#include <map>
#include <cstdio>
#include <ctime>
#include <thread>

#include "../core/crypto.hpp"
#include "../core/esphome.hpp"

namespace rb {

namespace {
// The ESPHome version the module answers as. Home Assistant reads it to know what the device understands; the
// module speaks the API of this release (minor version 10) and says it's Lawnbreak in the compilation field.
const char kEsphomeVersion[] = "2025.11.0";
const int kMaxClients = 4;
}  // namespace

EsphomeServer::EsphomeServer(Api& api, std::string node, std::string mac, std::function<uint64_t()> version, int web_port, int port)
    : api_(api), node_(std::move(node)), mac_(std::move(mac)), version_(std::move(version)), web_port_(web_port), port_(port) {}

void EsphomeServer::start() { std::thread([this] { listen_loop(); }).detach(); }

void EsphomeServer::restart() { generation_++; }

void EsphomeServer::listen_loop() {
  int ls = socket(AF_INET, SOCK_STREAM, 0);
  int one = 1;
  setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_addr.s_addr = htonl(INADDR_ANY);
  a.sin_port = htons(uint16_t(port_));
  if (ls < 0 || bind(ls, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0 || listen(ls, 4) != 0) {
    fprintf(stderr, "esphome: can't listen on port %d\n", port_);
    if (ls >= 0) close(ls);
    return;
  }
  for (;;) {
    int fd = accept(ls, nullptr, nullptr);
    if (fd < 0) { std::this_thread::sleep_for(std::chrono::milliseconds(200)); continue; }
    if (!api_.esphome_config().enabled || clients_ >= kMaxClients) { close(fd); continue; }
    clients_++;
    api_.set_esphome_clients(clients_);
    std::thread([this, fd] {
      serve(fd);
      close(fd);
      clients_--;
      api_.set_esphome_clients(clients_);
    }).detach();
  }
}

void EsphomeServer::serve(int fd) {
  using namespace esphome;
  int one = 1;
  setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &one, sizeof one);
  uint64_t gen0 = generation_;
  // Just started? Wait (up to 15 s) until the module has the controller's status and programs, so the entities
  // Home Assistant gets are the whole set (as for MQTT), not one that changes a moment later.
  for (int i = 0; i < 60 && !api_.controller_ready(); i++) std::this_thread::sleep_for(std::chrono::milliseconds(250));
  Api::EsphomeConfig cfg = api_.esphome_config();
  Noise noise(cfg.key);
  enum { HELLO, HANDSHAKE, READY } stage = HELLO;
  std::string buf;
  char tmp[2048];
  auto write_all = [&](const std::string& b) {
    size_t off = 0;
    while (off < b.size()) {
      ssize_t n = ::send(fd, b.data() + off, b.size() - off, 0);
      if (n <= 0) return false;
      off += size_t(n);
    }
    return true;
  };
  auto send = [&](uint16_t type, const std::string& pb) { return write_all(frame(noise.encrypt(message(type, pb)))); };
  // the next whole frame's payload: 1 got one, 0 nothing yet, -1 the connection is done
  auto next_frame = [&](std::string& payload, int wait_ms) -> int {
    for (;;) {
      long n = frame_length(buf);
      if (n < 0) {   // not a Noise frame: a client without the key, trying plain text. Say it needs encryption.
        write_all(frame(std::string("\x01") + "Bad indicator byte"));
        return -1;
      }
      if (n > 0 && buf.size() >= size_t(n)) {
        payload = buf.substr(3, size_t(n) - 3);
        buf.erase(0, size_t(n));
        return 1;
      }
      pollfd pf{fd, POLLIN, 0};
      int pr = poll(&pf, 1, wait_ms);
      if (pr < 0) return -1;
      if (pr == 0) return 0;
      ssize_t r = recv(fd, tmp, sizeof tmp, 0);
      if (r <= 0) return -1;
      buf.append(tmp, size_t(r));
      wait_ms = 0;
    }
  };

  // the hello and the handshake, within 10 s
  auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
  while (stage != READY) {
    if (std::chrono::steady_clock::now() > deadline) return;
    std::string p;
    int got = next_frame(p, 250);
    if (got < 0) return;
    if (got == 0) continue;
    if (stage == HELLO) {
      // the hello's contents go into the prologue, as ESPHome does; we answer with the protocol, our name and MAC
      noise.set_prologue(std::string("NoiseAPIInit") + char(p.size() >> 8) + char(p.size() & 0xff) + p);
      if (!write_all(frame(std::string("\x01") + node_ + '\0' + mac_ + '\0'))) return;
      stage = HANDSHAKE;
    } else {
      std::string reply = p.empty() || p[0] != 0 ? "" : noise.respond(p.substr(1), random_bytes(32));
      if (reply.empty()) {   // the wrong key: Home Assistant shows "invalid encryption key"
        write_all(frame(std::string("\x01") + "Handshake MAC failure"));
        return;
      }
      if (!write_all(frame(std::string(1, '\0') + reply))) return;
      stage = READY;
    }
  }

  bool subscribed = false;
  std::map<uint32_t, std::pair<uint16_t, std::string>> sent;   // the state Home Assistant has, per entity
  std::string listed;                                          // the entities it was given
  auto list_sig = [&] {
    std::string s;
    for (auto& m : api_.esphome_list()) s += std::to_string(m.first) + ":" + m.second + ";";
    return s;
  };
  auto push_states = [&](bool all) {
    for (auto& s : api_.esphome_states()) {
      auto it = sent.find(s.first);
      if (!all && it != sent.end() && it->second == s.second) continue;
      if (!send(s.second.first, s.second.second)) return false;
      sent[s.first] = s.second;
    }
    return true;
  };
  auto schedule_sig = [&] {
    std::string sig;
    for (auto& r : api_.planned_runs(int64_t(time(nullptr)), 14)) sig += std::to_string(r.start) + ":" + std::to_string(r.end) + ";";
    return sig;
  };
  uint32_t event_key = key_for("event/watering");
  uint64_t seen = version_(), event_seq = 0;
  api_.esphome_events(event_seq);   // only events from now on
  std::string last_sig;
  auto last_heard = std::chrono::steady_clock::now(), last_left = last_heard;

  for (;;) {
    if (generation_ != gen0) return;   // new settings: Home Assistant reconnects and gets them
    std::string p;
    int got = next_frame(p, 250);
    if (got < 0) return;
    auto now = std::chrono::steady_clock::now();
    if (got == 1) {
      last_heard = now;
      std::string plain, pb;
      uint16_t type;
      if (!noise.decrypt(p, plain) || !split_message(plain, type, pb)) return;
      switch (type) {
        case HelloRequest: {
          Pb m;
          m.varint(1, 1);
          m.varint(2, 10);
          m.str(3, "Lawnbreak " + api_.version());
          m.str(4, node_);
          if (!send(HelloResponse, m.out)) return;
          break;
        }
        case AuthenticationRequest:   // no password: the key already proved who it is
          if (!send(AuthenticationResponse, "")) return;
          break;
        case DisconnectRequest:
          send(DisconnectResponse, "");
          return;
        case DisconnectResponse:
          return;
        case PingRequest:
          if (!send(PingResponse, "")) return;
          break;
        case DeviceInfoRequest: {
          Pb m;
          m.str(2, node_);
          std::string mac;
          for (size_t i = 0; i < mac_.size(); i++) mac += (i && i % 2 == 0 ? ":" : "") + std::string(1, char(toupper(mac_[i])));
          m.str(3, mac);
          m.str(4, kEsphomeVersion);
          m.str(5, "Lawnbreak " + api_.version());
          m.str(6, "Lawnbreak module");
          m.str(8, "Lawnbreak.Lawnbreak module");   // Home Assistant shows this as the maker and model
          m.str(9, api_.version());
          m.varint(10, uint64_t(web_port_));          // the module's web page: Home Assistant's "Visit" link
          m.str(12, "Lawnbreak");
          m.str(13, api_.friendly_name());
          m.boolean(19, true);                        // encrypted
          if (!send(DeviceInfoResponse, m.out)) return;
          break;
        }
        case ListEntitiesRequest: {
          listed.clear();
          for (auto& m : api_.esphome_list()) {
            if (!send(m.first, m.second)) return;
            listed += std::to_string(m.first) + ":" + m.second + ";";
          }
          if (!send(ListEntitiesDoneResponse, "")) return;
          break;
        }
        case SubscribeStatesRequest:
          subscribed = true;
          sent.clear();
          if (!push_states(true)) return;
          last_sig = schedule_sig();
          break;
        case SwitchCommandRequest:
        case NumberCommandRequest:
        case ButtonCommandRequest:
        case ValveCommandRequest:
        case UpdateCommandRequest:
          api_.esphome_command(type, pb, [&] { if (subscribed) push_states(false); });
          if (subscribed && !push_states(false)) return;
          break;
        default:
          break;   // logs, Home Assistant's own states, Bluetooth...: nothing here for them
      }
    }
    if (!subscribed) {
      if (now - last_heard > std::chrono::seconds(90)) return;
      continue;
    }
    uint64_t v = version_();
    if (v != seen) {
      seen = v;
      // renamed zones, a new program, other access: Home Assistant only re-reads entities when it reconnects
      if (!listed.empty() && list_sig() != listed) {
        send(DisconnectRequest, "");
        return;
      }
      // the countdown alone at most every 30 s; anything else at once
      auto states = api_.esphome_states();
      bool real = false;
      for (auto& s : states) {
        auto it = sent.find(s.first);
        if (it == sent.end() || it->second != s.second) {
          if (s.second.first != SensorStateResponse) { real = true; break; }
        }
      }
      if (real || now - last_left > std::chrono::seconds(30)) {
        if (!push_states(false)) return;
        last_left = now;
      }
      std::string sig = schedule_sig();
      if (sig != last_sig) {
        if (!last_sig.empty()) {
          Pb m;
          m.fixed32(1, event_key);
          m.str(2, "schedule_changed");
          if (!send(EventResponse, m.out)) return;
        }
        last_sig = sig;
      }
    }
    for (auto& e : api_.esphome_events(event_seq)) {
      Pb m;
      m.fixed32(1, event_key);
      m.str(2, e);
      if (!send(EventResponse, m.out)) return;
    }
    if (now - last_heard > std::chrono::seconds(90)) return;   // Home Assistant pings every 20 s or so
  }
}

std::vector<std::pair<std::string, std::string>> esphome_txt(Api& api, const std::string& mac) {
  return {{"friendly_name", api.friendly_name()},
          {"version", kEsphomeVersion},
          {"mac", mac},
          {"platform", "ESP32"},
          {"network", "wifi"},
          {"api_encryption", "Noise_NNpsk0_25519_ChaChaPoly_SHA256"},
          {"project_name", "Lawnbreak.Lawnbreak module"},
          {"project_version", api.version()}};
}

}  // namespace rb
