// The ME3's object protocol (command 0C), decoded 2026-11-25 from the LNK2's captured reads and writes.
//
//   request  = 0C header(21 bytes) len16LE inner
//   reply    = 8C header(19 bytes) token16 len16LE inner
//   read     inner: 07 0B <n> { id 00 <ndims> {lo16LE hi16LE}*ndims }*n
//   reply    inner: 08 0B <n> { id 00 <ndims> {lo hi}*ndims <size> value*count }*n   (values LE, size 1/2/4 bytes)
//   write    inner: 05 0B <n> { the same as a read reply item }*n           -> reply inner 06 0B 00
// count = product of (hi - lo + 1) over the dims (1 for a scalar).
//
// Objects seen (research/02-protocol.md §5.2): 0A/0B cycle/soak per zone, 0D rain sensor bypass,
// 10 water days [prog][day Sun..Sat], 11 days left [prog], 12 cycle interval [prog], 13 day mode [prog],
// 14 rain delay, 15 run time s [prog][zone 0..21], 18 seasonal % [prog], 1D start min [prog][0][0..5].
#pragma once
#include <cstdint>
#include <utility>
#include <vector>

#include "proto.hpp"

namespace rb {

struct ObjItem {
  uint8_t id = 0;
  std::vector<std::pair<uint16_t, uint16_t>> dims;   // inclusive ranges
  uint8_t size = 1;                                   // bytes per value (writes and replies)
  std::vector<uint32_t> values;                       // row-major over dims

  size_t count() const {
    size_t n = 1;
    for (auto& d : dims) n *= size_t(d.second - d.first + 1);
    return n;
  }
};

Bytes object_read_request(const std::vector<ObjItem>& items);
Bytes object_write_request(const std::vector<ObjItem>& items);
// Parse a read reply. Returns false if the reply isn't a well-formed 08 0B answer.
bool parse_object_reply(const Bytes& reply, std::vector<ObjItem>& items);
// True if the reply is the write acknowledgement (inner 06 0B 00).
bool object_write_ok(const Bytes& reply);

}  // namespace rb
