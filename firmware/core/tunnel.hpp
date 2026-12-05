// The encrypted tunnel between a phone and this module, carried over a relay channel (docs/relay.md).
// Transport-agnostic: the relay client hands frames in and gets frames out, one channel per phone.
//
// Handshake (phone knows the module's static "box" key S from local pairing or an invite):
//   phone  -> 0x01 | e_pub (64)
//   module -> 0x02 | f_pub (64) | seal(k_m2c, n=0, "lawnbreak")      (proves the module holds S)
//   ikm = ECDH(e, S) || ECDH(e, f);  okm = HKDF-SHA256(ikm, salt="", info="lawnbreak tunnel v1"|e_pub|f_pub|S_pub, 64)
//   k_c2m = okm[0:32], k_m2c = okm[32:64]
// Then 0x03 | seal(key, nonce = 4 zero bytes + 8-byte little-endian counter, aad="", json), counters per direction.
// Requests inside are the same signed HTTP requests as on the local network:
//   {"id":1,"m":"GET","p":"/api/status","h":{"x-lb-key":...},"b":""} -> {"id":1,"s":200,"t":"application/json","b":"..."}
//   p = "/api/events" subscribes: {"id":n,"s":200} then {"id":n,"ev":"<status json>"} on every change; {"id":n,"cancel":true} ends it.
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <string>

#include "api.hpp"

namespace rb {

class Tunnel {
 public:
  using Send = std::function<void(uint32_t chan, const std::string& frame)>;
  // box_priv/box_pub: the module's static key pair. version(): changes whenever status does.
  Tunnel(Api& api, std::string box_priv, std::string box_pub, std::function<uint64_t()> version, Send send);

  void opened(uint32_t chan);
  void closed(uint32_t chan);
  void frame(uint32_t chan, const std::string& payload);
  // Call often (e.g. every 250 ms): pushes status to subscribed channels when it changed.
  void tick();
  void close_all();

 private:
  struct Session {
    bool ready = false;
    std::string k_c2m, k_m2c;
    uint64_t n_in = 0, n_out = 0;
    std::map<long, uint64_t> subs;   // event-stream request id -> status version last sent
  };
  void handshake(uint32_t chan, Session& s, const std::string& msg);
  void request(uint32_t chan, const std::string& json);
  void send_json(uint32_t chan, const std::string& json);   // encrypts and sends, in order

  Api& api_;
  std::string priv_, pub_;
  std::function<uint64_t()> version_;
  Send send_;
  std::mutex mu_;
  std::map<uint32_t, Session> sessions_;
};

}  // namespace rb
