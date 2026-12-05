#include "mqtt_client.hpp"

#include <netdb.h>
#include <sys/poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <ctime>
#include <thread>

#include "../core/mqtt.hpp"

#include "tls.hpp"

namespace rb {

struct MqttClient::Conn {
  int fd = -1;
  Tls* tls = nullptr;
  ~Conn() {
    tls_end(tls);
    if (fd >= 0) close(fd);
  }
  ssize_t write_some(const char* p, size_t n) { return tls ? tls_write(tls, p, n) : ::send(fd, p, n, 0); }
  ssize_t read_some(char* p, size_t n) { return tls ? tls_read(tls, p, n) : ::recv(fd, p, n, 0); }
  bool pending() const { return tls && tls_pending(tls); }
};

MqttClient::MqttClient(Api& api, std::string module_id, std::function<uint64_t()> version)
    : api_(api), id_(std::move(module_id)), version_(std::move(version)) {}

void MqttClient::start() { std::thread([this] { run(); }).detach(); }

void MqttClient::restart() {
  generation_++;
  std::lock_guard<std::mutex> g(wmu_);
  if (conn_) shutdown(conn_->fd, SHUT_RDWR);
}

bool MqttClient::send(const std::string& bytes) {
  if (api_.mqtt_debug() && !bytes.empty())
    fprintf(stderr, "mqtt debug: out type %d, %zu bytes\n", uint8_t(bytes[0]) >> 4, bytes.size());
  std::lock_guard<std::mutex> g(wmu_);
  if (!conn_) return false;
  size_t off = 0;
  while (off < bytes.size()) {
    ssize_t n = conn_->write_some(bytes.data() + off, bytes.size() - off);
    if (n <= 0) return false;
    off += size_t(n);
  }
  return true;
}

void MqttClient::run() {
  int backoff = 2;
  for (;;) {
    Api::MqttConfig c = api_.mqtt_config();
    if (!c.enabled || c.host.empty()) {
      std::this_thread::sleep_for(std::chrono::seconds(2));
      continue;
    }
    uint64_t gen = generation_;
    auto t0 = std::chrono::steady_clock::now();
    bool ok = session(c);
    if (generation_ != gen) { backoff = 2; continue; }
    if (ok || std::chrono::steady_clock::now() - t0 > std::chrono::minutes(1)) backoff = 2;
    for (int i = 0; i < backoff * 10 && generation_ == gen; i++) std::this_thread::sleep_for(std::chrono::milliseconds(100));
    backoff = std::min(backoff * 2, 60);
  }
}

bool MqttClient::session(const Api::MqttConfig& c) {
  auto fail = [&](const std::string& why) {
    fprintf(stderr, "mqtt: %s:%d: %s\n", c.host.c_str(), c.port, why.c_str());   // the journal on the Pi: why a connection failed
    api_.set_mqtt_state(false, why);
    return false;
  };
  if (c.tls && !tls_available()) return fail("this build has no TLS: turn TLS off for testing");
  addrinfo hints{}, *res = nullptr;
  hints.ai_socktype = SOCK_STREAM;
  if (getaddrinfo(c.host.c_str(), std::to_string(c.port).c_str(), &hints, &res) != 0 || !res) return fail("can't find " + c.host);
  auto* conn = new Conn;
  for (addrinfo* a = res; a; a = a->ai_next) {
    conn->fd = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
    if (conn->fd >= 0 && connect(conn->fd, a->ai_addr, a->ai_addrlen) == 0) break;
    if (conn->fd >= 0) close(conn->fd);
    conn->fd = -1;
  }
  freeaddrinfo(res);
  if (conn->fd < 0) { delete conn; return fail("can't connect to " + c.host + ":" + std::to_string(c.port)); }
  timeval tv{10, 0};
  setsockopt(conn->fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
  if (c.tls) {
    std::string terr;
    conn->tls = tls_start(conn->fd, c.host, terr);
    if (!conn->tls) { delete conn; return fail(terr); }
  }
  {
    std::lock_guard<std::mutex> g(wmu_);
    conn_ = conn;
  }
  auto drop = [&](const std::string& why) {
    {
      std::lock_guard<std::mutex> g(wmu_);
      conn_ = nullptr;
    }
    delete conn;
    return fail(why);
  };
  std::string base = api_.mqtt_topic();
  uint64_t gen0 = generation_;
  send(mqtt::connect("lawnbreak-" + id_, c.user, c.pass, 60, base + "/status", "offline"));

  std::string buf;
  char tmp[4096];
  auto next_packet = [&](mqtt::Packet& p, int wait_ms) -> int {   // 1 packet, 0 nothing yet, -1 connection gone
    for (;;) {
      long n = mqtt::frame_length(buf);
      if (n < 0) return -1;
      if (n > 0 && buf.size() >= size_t(n)) {
        bool ok = mqtt::parse(buf.substr(0, size_t(n)), p);
        buf.erase(0, size_t(n));
        return ok ? 1 : -1;
      }
      pollfd pf{conn->fd, POLLIN, 0};
      int pr = conn->pending() ? 1 : poll(&pf, 1, wait_ms);
      if (pr < 0) return -1;
      if (pr == 0) return 0;
      ssize_t r = conn->read_some(tmp, sizeof tmp);
      if (r <= 0) return -1;
      buf.append(tmp, size_t(r));
      if (buf.size() > (1 << 20)) return -1;
      wait_ms = 0;
    }
  };
  mqtt::Packet p;
  if (next_packet(p, 10000) != 1 || p.type != mqtt::CONNACK) return drop("no answer from the broker");
  int rc = mqtt::connack_code(p);
  if (rc != 0) return drop(mqtt::connack_reason(rc));

  // announce: discovery (retained; withdraw entities that went away), online, the state, and listen for commands
  // (Re)announce: send configs that are new or changed (a renamed zone, program or controller), withdraw ones
  // that went away. `all` resends everything (Home Assistant restarted).
  auto announce = [&](bool all) {
    std::map<std::string, std::string> now;
    for (auto& d : api_.mqtt_discovery()) {
      auto it = announced_.find(d.first);
      if (all || it == announced_.end() || it->second != d.second) send(mqtt::publish(d.first, d.second, true));
      now[d.first] = d.second;
    }
    for (auto& t : announced_) if (!now.count(t.first)) send(mqtt::publish(t.first, "", true));
    announced_ = now;
  };
  // Just started? Wait (up to 30 s) until the module has the controller's status and programs, so Home Assistant
  // doesn't log a "disconnected" / "unknown" blip on every restart.
  for (int i = 0; i < 120 && !api_.controller_ready() && generation_ == gen0; i++) std::this_thread::sleep_for(std::chrono::milliseconds(250));
  announced_.clear();
  announce(true);
  send(mqtt::publish(base + "/status", "online", true));
  std::string last_state = api_.mqtt_state();
  send(mqtt::publish(base + "/state", last_state, true));
  send(mqtt::subscribe(1, {base + "/+/set", base + "/zone/+/set", base + "/program/+/run", base + "/program/+/pause", c.discovery + "/status"}));
  api_.set_mqtt_state(true, "");
  fprintf(stderr, "mqtt: connected to %s:%d as %s, %zu entities announced\n", c.host.c_str(), c.port, base.c_str(), announced_.size());

  uint64_t seen = version_();
  auto schedule_sig = [&] {   // when the schedule changes (a program edited, a pause, a rain delay), Home Assistant can refresh its calendar
    std::string sig;
    for (auto& r : api_.planned_runs(int64_t(time(nullptr)), 14)) sig += std::to_string(r.start) + ":" + std::to_string(r.end) + ";";
    return sig;
  };
  std::string last_sig = schedule_sig();
  auto last_ping = std::chrono::steady_clock::now(), last_heard = last_ping, last_state_at = last_ping;
  for (;;) {
    int got = next_packet(p, 250);
    if (got < 0) return drop("the broker closed the connection");
    auto now = std::chrono::steady_clock::now();
    if (got == 1) {
      if (api_.mqtt_debug()) fprintf(stderr, "mqtt debug: in type %d, %zu bytes\n", p.type, p.body.size());
      last_heard = now;
      std::string topic, payload;
      if (mqtt::parse_publish(p, topic, payload)) {
        if (topic == c.discovery + "/status" && payload == "online") {   // Home Assistant restarted: announce again
          announce(true);
          send(mqtt::publish(base + "/state", api_.mqtt_state(), true));
        } else {
          // a valve command: say "opening"/"closing" at once, then do it (the controller takes a few seconds)
          bool valve = api_.mqtt_valve_pending(topic, payload);
          if (valve) {
            last_state = api_.mqtt_state();
            send(mqtt::publish(base + "/state", last_state, true));
          }
          api_.mqtt_command(topic, payload);
          std::string st = api_.mqtt_state();
          if (st != last_state) {
            send(mqtt::publish(base + "/state", st, true));
            last_state = st;
            last_state_at = now;
          }
        }
      }
    }
    // the state, whenever the controller's status changed (names too: then the discovery is redone)
    uint64_t v = version_();
    if (v != seen) {
      seen = v;
      // right away when something real changes; the countdown alone at most every 30 s (it's chatty otherwise)
      std::string st = api_.mqtt_state();
      auto without_left = [](std::string s) { size_t a = s.find("\"remaining\":"), b = s.find(',', a); return a == std::string::npos ? s : s.erase(a, b - a); };
      bool real = without_left(st) != without_left(last_state);
      if (st != last_state && (real || now - last_state_at > std::chrono::seconds(30))) {
        if (!send(mqtt::publish(base + "/state", st, true))) return drop("the broker closed the connection");
        last_state = st;
        last_state_at = now;
      }
      std::string sig = schedule_sig();
      if (sig != last_sig) {
        // the first schedule the module learns (after starting) is where it begins, not a change
        if (!last_sig.empty()) send(mqtt::publish(base + "/event", "{\"event_type\":\"schedule_changed\"}", false));
        last_sig = sig;
      }
      announce(false);   // only what changed goes out
    }
    for (auto& e : api_.take_mqtt_events())
      if (!send(mqtt::publish(base + "/event", e, false))) return drop("the broker closed the connection");
    if (now - last_ping > std::chrono::seconds(30)) {
      if (!send(mqtt::pingreq())) return drop("the broker closed the connection");
      last_ping = now;
    }
    if (now - last_heard > std::chrono::seconds(95)) return drop("the broker stopped answering");
  }
}

}  // namespace rb
