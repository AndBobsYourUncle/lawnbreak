#include "proto.hpp"

#include <cstdio>

namespace rb {

uint8_t crc8(const uint8_t* data, size_t n) {
  uint8_t c = 0;
  for (size_t i = 0; i < n; i++) {
    c ^= data[i];
    for (int k = 0; k < 8; k++) c = (c & 0x80) ? uint8_t((c << 1) ^ 0x07) : uint8_t(c << 1);
  }
  return c;
}

Bytes escape(const Bytes& body) {
  Bytes out;
  for (uint8_t b : body) {
    if (b == 0x1C) { out.push_back(0x1B); out.push_back(0x01); }
    else if (b == 0x1B) { out.push_back(0x1B); out.push_back(0x02); }
    else if (b == 0x1D) { out.push_back(0x1B); out.push_back(0x03); }
    else out.push_back(b);
  }
  return out;
}

Bytes unescape(const Bytes& body) {
  Bytes out;
  for (size_t i = 0; i < body.size(); i++) {
    if (body[i] == 0x1B && i + 1 < body.size()) {
      uint8_t n = body[++i];
      out.push_back(n == 0x01 ? 0x1C : n == 0x02 ? 0x1B : n == 0x03 ? 0x1D : n);
    } else {
      out.push_back(body[i]);
    }
  }
  return out;
}

Bytes build_uart(const Bytes& payload) {
  Bytes inner{uint8_t(payload.size()), 0x00};
  inner.insert(inner.end(), payload.begin(), payload.end());
  inner.push_back(crc8(inner));
  Bytes out{0x1C};
  Bytes e = escape(inner);
  out.insert(out.end(), e.begin(), e.end());
  out.push_back(0x1D);
  return out;
}

Bytes build_tm2(const Bytes& payload) {
  Bytes body{uint8_t(payload.size())};
  unsigned sum = payload.size();
  for (uint8_t b : payload) { body.push_back(b); sum += b; }
  body.push_back(uint8_t(sum));
  Bytes out{0xF5, 0xF5, 0x1C};
  Bytes e = escape(body);
  out.insert(out.end(), e.begin(), e.end());
  out.push_back(0x1D);
  return out;
}

bool parse_uart_body(const Bytes& raw, Bytes& payload) {
  Bytes c = unescape(raw);
  if (c.size() < 3) return false;
  payload.assign(c.begin() + 2, c.end() - 1);
  return c[0] == payload.size() && crc8(c.data(), c.size() - 1) == c.back();
}

bool parse_tm2_body(const Bytes& raw, Bytes& payload) {
  Bytes c = unescape(raw);
  if (c.size() < 2) return false;
  payload.assign(c.begin() + 1, c.end() - 1);
  unsigned sum = c[0];
  for (uint8_t b : payload) sum += b;
  return c[0] == payload.size() && uint8_t(sum) == c.back();
}

int tm2_frames(const Bytes& s, std::vector<Bytes>& out) {
  int found = 0;
  for (size_t i = 0; i < s.size(); i++) {
    if (s[i] != 0x1C) continue;
    size_t j = i + 1;
    while (j < s.size() && s[j] != 0x1D) j++;
    if (j >= s.size()) break;
    found++;
    Bytes p;
    if (parse_tm2_body(Bytes(s.begin() + i + 1, s.begin() + j), p)) out.push_back(p);
    i = j;
  }
  return found;
}

bool UartReader::feed(uint8_t b, Bytes& payload, bool& ok) {
  if (b == 0x1C) { buf_.clear(); in_ = true; return false; }
  if (!in_) return false;
  if (b == 0x1D) {
    in_ = false;
    ok = parse_uart_body(buf_, payload);
    buf_.clear();
    return true;
  }
  if (buf_.size() < 600) buf_.push_back(b);
  return false;
}

static int parity(uint32_t x) {
  x ^= x >> 16; x ^= x >> 8; x ^= x >> 4; x ^= x >> 2; x ^= x >> 1;
  return int(x & 1);
}

uint32_t T(uint32_t x) {
  for (int i = 0; i < 13; i++) {
    x = (x << 1) | uint32_t(parity(x & 0x80718611u));
    if (x == 0) x = 0xFFFFFFFFu;
  }
  return x;
}

Bytes object_request(const Bytes& inner) {
  // Header copied from the LNK2's own object writes (overnight1_sniff.log, 2026-11-24).
  Bytes out{0x0C, 0x20, 0x00, 0x01, 0x00, 0x08, 0x05, 0x00, 0x00, 0x00, 0x00, 0x0C,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00};
  out.push_back(uint8_t(inner.size()));
  out.push_back(uint8_t(inner.size() >> 8));
  out.insert(out.end(), inner.begin(), inner.end());
  return out;
}

std::string hex(const Bytes& b) {
  std::string s;
  char t[4];
  for (size_t i = 0; i < b.size(); i++) {
    snprintf(t, sizeof t, i ? " %02X" : "%02X", b[i]);
    s += t;
  }
  return s;
}

static const char* cmd_name(uint8_t op) {
  switch (op) {
    case 0x02: return "ModelAndVersion";
    case 0x03: return "AvailableStations";
    case 0x04: return "CommandSupport";
    case 0x06: return "Challenge";
    case 0x07: return "ChallengeAnswer";
    case 0x0B: return "ControllerFirmwareVersion";
    case 0x0C: return "Object";
    case 0x0D: return "Startup0D";
    case 0x0E: return "LinkMode";
    case 0x10: return "CurrentTime";
    case 0x12: return "CurrentDate";
    case 0x36: return "RainDelayGet";
    case 0x38: return "ManuallyRunProgram";
    case 0x3B: return "CurrentQueue";
    case 0x3E: return "CurrentRainSensorState";
    case 0x3F: return "CurrentStationsActive";
    case 0x40: return "StopIrrigation";
    case 0x42: return "AdvanceStation";
    case 0x48: return "CurrentIrrigationState";
    case 0x4B: return "StackManuallyRunStation";
    default: return nullptr;
  }
}

std::string name(const Bytes& p) {
  if (p.empty()) return "?";
  char t[8];
  auto nm = [&](uint8_t op) -> std::string {
    const char* n = cmd_name(op);
    if (n) return n;
    snprintf(t, sizeof t, "%02X", op);
    return t;
  };
  if (p[0] == 0x01 && p.size() >= 2) return "ACK " + nm(p[1]);
  if (p[0] == 0x00 && p.size() >= 2) return "NAK " + nm(p[1]);
  if (cmd_name(p[0])) return cmd_name(p[0]);
  if ((p[0] & 0x80) && cmd_name(p[0] & 0x7F)) return std::string("re ") + cmd_name(p[0] & 0x7F);
  return nm(p[0]) + "?";
}

}  // namespace rb
