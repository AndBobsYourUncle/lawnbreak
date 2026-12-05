// 2400 bit/s Manchester, TM2 framing: the ME3's start-up link layer (before `0E 02` switches to UART).
// Encoder matches the LNK2's own bursts half-bit for half-bit (57/57, tools/tap/talk.py --check).
// Decoder is a port of tools/tap/decode_edges.py's manchester_decode (verified on our captures).
#pragma once
#include <vector>

#include "proto.hpp"

namespace rb {

constexpr double kHalfUs = 1e6 / 2400 / 2;   // 208.33 µs
constexpr int kManchesterIdle = 0;           // module holds pin 4 low between bursts

// Line levels, one per half-bit: a 1 bit is (1,0), a 0 bit is (0,1), MSB first, frames back to back.
std::vector<uint8_t> manchester_halfbits(const std::vector<Bytes>& payloads);

struct Edge {
  double t_us;   // time of the change (the first entry is the starting level at t=0)
  int level;
};

// Decode every Manchester burst on one line into TM2 payloads (good checksums only).
// `t_end_us` is when the recording stopped, so a burst running to the end keeps its last level.
std::vector<Bytes> manchester_decode(const std::vector<Edge>& edges, double t_end_us);

}  // namespace rb
