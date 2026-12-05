#include "mqtt.hpp"

namespace rb::mqtt {
namespace {
std::string len(size_t n) {   // remaining length: 7 bits a byte, high bit = more
  std::string o;
  do {
    uint8_t b = n % 128;
    n /= 128;
    if (n) b |= 0x80;
    o.push_back(char(b));
  } while (n);
  return o;
}
std::string str(const std::string& s) { return std::string{char(s.size() >> 8), char(s.size() & 0xff)} + s; }
std::string packet(int type, int flags, const std::string& body) { return std::string(1, char(type << 4 | flags)) + len(body.size()) + body; }
}  // namespace

std::string connect(const std::string& client_id, const std::string& user, const std::string& pass, int keepalive_s,
                    const std::string& will_topic, const std::string& will_payload) {
  uint8_t flags = 0x02;   // clean session
  if (!will_topic.empty()) flags |= 0x04 | 0x20;   // a will, retained (QoS 0)
  if (!user.empty()) flags |= 0x80;
  if (!pass.empty()) flags |= 0x40;
  std::string b = str("MQTT") + char(4) + char(flags) + char(keepalive_s >> 8) + char(keepalive_s & 0xff) + str(client_id);
  if (!will_topic.empty()) b += str(will_topic) + str(will_payload);
  if (!user.empty()) b += str(user);
  if (!pass.empty()) b += str(pass);
  return packet(CONNECT, 0, b);
}

std::string publish(const std::string& topic, const std::string& payload, bool retain) {
  return packet(PUBLISH, retain ? 1 : 0, str(topic) + payload);
}

std::string subscribe(uint16_t id, const std::vector<std::string>& topics) {
  std::string b{char(id >> 8), char(id & 0xff)};
  for (auto& t : topics) b += str(t) + char(0);   // QoS 0
  return packet(SUBSCRIBE, 2, b);
}

std::string pingreq() { return std::string{char(PINGREQ << 4), 0}; }
std::string disconnect() { return std::string{char(DISCONNECT << 4), 0}; }

long frame_length(const std::string& buf) {
  if (buf.size() < 2) return 0;
  size_t n = 0, mult = 1, i = 1;
  for (;; i++) {
    if (i >= buf.size()) return 0;
    if (i > 4) return -1;
    uint8_t b = uint8_t(buf[i]);
    n += (b & 0x7f) * mult;
    mult *= 128;
    if (!(b & 0x80)) break;
  }
  return long(i + 1 + n);
}

bool parse(const std::string& frame, Packet& out) {
  long n = frame_length(frame);
  if (n <= 0 || size_t(n) != frame.size()) return false;
  size_t i = 1;
  while (uint8_t(frame[i]) & 0x80) i++;
  out.type = uint8_t(frame[0]) >> 4;
  out.flags = uint8_t(frame[0]) & 0x0f;
  out.body = frame.substr(i + 1);
  return true;
}

bool parse_publish(const Packet& p, std::string& topic, std::string& payload) {
  if (p.type != PUBLISH || p.body.size() < 2) return false;
  size_t tl = size_t(uint8_t(p.body[0])) << 8 | uint8_t(p.body[1]);
  if (p.body.size() < 2 + tl) return false;
  topic = p.body.substr(2, tl);
  size_t at = 2 + tl + (((p.flags >> 1) & 3) ? 2 : 0);   // QoS 1/2 carry a packet id
  if (p.body.size() < at) return false;
  payload = p.body.substr(at);
  return true;
}

int connack_code(const Packet& p) { return p.type == CONNACK && p.body.size() >= 2 ? uint8_t(p.body[1]) : -1; }

std::string connack_reason(int code) {
  switch (code) {
    case 0: return "connected";
    case 1: return "the broker doesn't speak MQTT 3.1.1";
    case 2: return "the broker refused the client id";
    case 3: return "the broker is unavailable";
    case 4: return "wrong user name or password";
    case 5: return "not authorised: check the user's permissions on the broker";
    default: return "the broker said no (" + std::to_string(code) + ")";
  }
}

}  // namespace rb::mqtt
