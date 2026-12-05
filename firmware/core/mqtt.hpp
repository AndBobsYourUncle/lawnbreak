// MQTT 3.1.1 packets, just what the module needs to talk to a home broker (Home Assistant, docs/home-assistant.md):
// CONNECT with a last will, PUBLISH (QoS 0, retained or not), SUBSCRIBE, PINGREQ, DISCONNECT, and reading what
// comes back. Pure bytes in, bytes out: the socket lives in net/mqtt_client.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace rb::mqtt {

enum Type { CONNECT = 1, CONNACK = 2, PUBLISH = 3, PUBACK = 4, SUBSCRIBE = 8, SUBACK = 9, PINGREQ = 12, PINGRESP = 13, DISCONNECT = 14 };

std::string connect(const std::string& client_id, const std::string& user, const std::string& pass, int keepalive_s,
                    const std::string& will_topic, const std::string& will_payload);
std::string publish(const std::string& topic, const std::string& payload, bool retain);
std::string subscribe(uint16_t packet_id, const std::vector<std::string>& topics);
std::string pingreq();
std::string disconnect();

// Incoming: one packet's type, flags and body (after the fixed header).
struct Packet {
  int type = 0, flags = 0;
  std::string body;
};
// How long the fixed header + body are, from the bytes so far: 0 = need more bytes; -1 = malformed.
long frame_length(const std::string& buf);
bool parse(const std::string& frame, Packet& out);
bool parse_publish(const Packet& p, std::string& topic, std::string& payload);
// CONNACK return code: 0 accepted, 4 bad user name or password, 5 not authorised, ...
int connack_code(const Packet& p);
std::string connack_reason(int code);

}  // namespace rb::mqtt
