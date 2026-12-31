#include "ble_setup.hpp"

namespace rb {

namespace {
constexpr size_t kMaxMessage = 2048;

bool allowed(const std::string& m, const std::string& p) {
  if (m == "GET") return p == "/api/info" || p == "/api/wifi" || p == "/api/wifi/scan";
  if (m == "PUT") return p == "/api/wifi" || p == "/api/clock";
  return m == "POST" && p == "/api/wifi/done";
}
}  // namespace

bool BleMessage::add(const char* data, size_t n) {
  if (n == 0) return false;
  if (data[0] & 1) { buf_.clear(); open_ = true; }
  if (!open_) return false;   // the middle of something: its start never came, or it was too long
  if (buf_.size() + n - 1 > kMaxMessage) { buf_.clear(); open_ = false; return false; }
  buf_.append(data + 1, n - 1);
  if (!(data[0] & 2)) return false;
  open_ = false;
  return true;
}

std::string BleMessage::take() {
  std::string s;
  s.swap(buf_);
  return s;
}

std::string ble_answer(const std::string& message, const BleHandler& handle) {
  size_t end = message.find("\n\n");
  size_t line = message.find('\n'), sp = message.find(' ');
  if (end == std::string::npos || sp == std::string::npos || sp > line) return "400\n{\"ok\":false,\"error\":\"not a request\"}";
  std::string method = message.substr(0, sp), path = message.substr(sp + 1, line - sp - 1);
  if (!allowed(method, path)) return "403\n{\"ok\":false,\"error\":\"not over Bluetooth\"}";
  Api::Headers headers;
  for (size_t a = line + 1; a < end + 1;) {
    size_t b = message.find('\n', a), c = message.find(": ", a);
    if (b == std::string::npos) break;
    if (c != std::string::npos && c < b) headers[message.substr(a, c - a)] = message.substr(c + 2, b - c - 2);
    a = b + 1;
  }
  Response r = handle(method, path, message.substr(end + 2), headers);
  return std::to_string(r.status) + "\n" + r.body;
}

std::vector<std::string> ble_pieces(const std::string& reply, size_t max) {
  std::vector<std::string> out;
  if (max < 2) return out;
  size_t at = 0;
  do {
    std::string part = reply.substr(at, max - 1);
    char flags = char((at == 0 ? 1 : 0) | (at + part.size() >= reply.size() ? 2 : 0));
    at += part.size();
    out.push_back(flags + part);
  } while (at < reply.size());
  return out;
}

}  // namespace rb
