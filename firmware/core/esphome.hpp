// The ESPHome native API, so Home Assistant adds a Lawnbreak module like an ESPHome device: discovered by itself,
// encrypted with a key, no MQTT broker (docs/home-assistant.md). Pure bytes in, bytes out: the socket lives in
// net/esphome_server, and what Home Assistant sees comes from Api (core/api_esphome.cpp).
//
// Wire format (as ESPHome and aioesphomeapi): frames of 0x01, a 2-byte big-endian length and a payload. The first
// frame from the client is a hello; the second is a Noise_NNpsk0_25519_ChaChaPoly_SHA256 handshake keyed by a 32-byte
// pre-shared key (the "encryption key" Home Assistant asks for). After that, each payload is encrypted and holds a
// 2-byte message type, a 2-byte length and a protobuf message.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace rb::esphome {

enum Msg : uint16_t {
  HelloRequest = 1, HelloResponse = 2, AuthenticationRequest = 3, AuthenticationResponse = 4,
  DisconnectRequest = 5, DisconnectResponse = 6, PingRequest = 7, PingResponse = 8,
  DeviceInfoRequest = 9, DeviceInfoResponse = 10, ListEntitiesRequest = 11,
  ListEntitiesBinarySensorResponse = 12, ListEntitiesSensorResponse = 16, ListEntitiesSwitchResponse = 17,
  ListEntitiesTextSensorResponse = 18, ListEntitiesDoneResponse = 19, SubscribeStatesRequest = 20,
  BinarySensorStateResponse = 21, SensorStateResponse = 25, SwitchStateResponse = 26, TextSensorStateResponse = 27,
  SwitchCommandRequest = 33, ListEntitiesNumberResponse = 49, NumberStateResponse = 50, NumberCommandRequest = 51,
  ListEntitiesButtonResponse = 61, ButtonCommandRequest = 62, ListEntitiesEventResponse = 107, EventResponse = 108,
  ListEntitiesValveResponse = 109, ValveStateResponse = 110, ValveCommandRequest = 111,
  ListEntitiesUpdateResponse = 116, UpdateStateResponse = 117, UpdateCommandRequest = 118,
};

// Protobuf, just the wire types these messages use.
struct Pb {
  std::string out;
  void varint(int field, uint64_t v);
  void boolean(int field, bool b) { if (b) varint(field, 1); }
  void fixed32(int field, uint32_t v);
  void flt(int field, float v);
  void str(int field, const std::string& s);   // also bytes and nested messages
};
struct PbField {
  int num = 0, wire = 0;
  uint64_t v = 0;     // varint, or fixed32's bits
  std::string bytes;  // length-delimited
  float f() const;
};
bool pb_parse(const std::string& in, std::vector<PbField>& out);
const PbField* pb_get(const std::vector<PbField>& fs, int num);

// The responder's side of the Noise handshake, then its two cipher states.
class Noise {
 public:
  explicit Noise(std::string psk) : psk_(std::move(psk)) {}
  void set_prologue(const std::string& p) { prologue_ = p; }
  // The client's handshake message (without the leading 0x00). Returns our reply, or "" if it doesn't decrypt
  // (the wrong key).
  std::string respond(const std::string& msg, const std::string& ephemeral_priv);
  bool ready() const { return ready_; }
  std::string encrypt(const std::string& plain);
  bool decrypt(const std::string& sealed, std::string& plain);

 private:
  std::string psk_, prologue_, ck_, h_, k_, send_k_, recv_k_;
  uint64_t n_ = 0, send_n_ = 0, recv_n_ = 0;
  bool ready_ = false;
  void mix_hash(const std::string& d);
  void mix_key(const std::string& ikm);
};

// Frames: 0x01, 2-byte length, payload. How long the next frame is: 0 = need more bytes, -1 = not a Noise frame.
long frame_length(const std::string& buf);
std::string frame(const std::string& payload);
// A message inside an encrypted frame: type and protobuf.
std::string message(uint16_t type, const std::string& pb);
bool split_message(const std::string& plain, uint16_t& type, std::string& pb);
// An entity's key: FNV-1 of "<kind>/<object id>" (a sensor and an event may share an object id).
uint32_t key_for(const std::string& object_id);

}  // namespace rb::esphome
