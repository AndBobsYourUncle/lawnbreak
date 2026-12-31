// Setting a module up over Bluetooth (docs/api.md, "Setup over Bluetooth"): the phone sends the same few requests it
// would over the module's own network, and gets the same answers under the same access rules. Nothing else gets through.
// A message is cut to fit Bluetooth's packets; each piece starts with a byte: 1 = the first, 2 = the last, 3 = both.
//   request:  "PUT /api/wifi\n" + "x-lb-...: ...\n" (a claimed module's owner signs) + "\n" + the body
//   reply:    "200\n" + the body
#pragma once
#include <functional>
#include <string>
#include <vector>

#include "api.hpp"

namespace rb {

class BleMessage {
 public:
  bool add(const char* data, size_t n);   // a piece; true when the message is whole
  std::string take();

 private:
  std::string buf_;
  bool open_ = false;
};

using BleHandler = std::function<Response(const std::string& method, const std::string& path, const std::string& body, const Api::Headers& headers)>;
std::string ble_answer(const std::string& message, const BleHandler& handle);
std::vector<std::string> ble_pieces(const std::string& reply, size_t max);   // max: a whole piece, its first byte included

}  // namespace rb
