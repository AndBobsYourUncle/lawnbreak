// Rain Bird accessory-port protocol: framing, checksums, escaping, the handshake function T().
// Portable C++17, no OS calls. Mirrors tools/tap/rbproto.py (research/02-protocol.md §5.2).
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace rb {

using Bytes = std::vector<uint8_t>;

// CRC-8, polynomial 0x07, init 0 (UART frames).
uint8_t crc8(const uint8_t* data, size_t n);
inline uint8_t crc8(const Bytes& b) { return crc8(b.data(), b.size()); }

// 1B/1C/1D inside a frame become 1B 02 / 1B 01 / 1B 03.
Bytes escape(const Bytes& body);
Bytes unescape(const Bytes& body);

// UART (9600 8N1):  1C escape(len 00 payload crc8) 1D
Bytes build_uart(const Bytes& payload);
// Manchester (TM2 framing), module side:  F5 F5 1C escape(len payload sum) 1D
Bytes build_tm2(const Bytes& payload);

// Body = the bytes between 1C and 1D, still escaped. Return false on a bad length/checksum.
bool parse_uart_body(const Bytes& raw, Bytes& payload);
bool parse_tm2_body(const Bytes& raw, Bytes& payload);

// All TM2 frames in a byte stream (only those with a good checksum go to `out`).
// Returns the number of frames found, good or bad.
int tm2_frames(const Bytes& stream, std::vector<Bytes>& out);

// Feeds UART bytes one at a time and yields complete frames.
class UartReader {
 public:
  // Returns true when a frame ended; `payload` and `ok` describe it.
  bool feed(uint8_t b, Bytes& payload, bool& ok);
  void reset() { buf_.clear(); in_ = false; }

 private:
  Bytes buf_;
  bool in_ = false;
};

// Handshake: 13 steps of a 32-bit LFSR, feedback = parity(x & 0x80718611); 0 becomes FFFFFFFF.
uint32_t T(uint32_t x);

// Object protocol envelope (command 0C) around an inner object message, as the LNK2 sends it.
// Inner example, rain delay: 05 0B 01 14 00 00 01 <days>   (the controller answers ... 06 0B 00)
Bytes object_request(const Bytes& inner);

std::string hex(const Bytes& b);
std::string name(const Bytes& payload);   // "CurrentTime", "ACK StopIrrigation", ...

}  // namespace rb
