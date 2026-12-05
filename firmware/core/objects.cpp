#include "objects.hpp"

namespace rb {

namespace {

void put_spec(Bytes& b, const ObjItem& it) {
  b.push_back(it.id);
  b.push_back(0x00);
  b.push_back(uint8_t(it.dims.size()));
  for (auto& d : it.dims) {
    b.push_back(uint8_t(d.first));
    b.push_back(uint8_t(d.first >> 8));
    b.push_back(uint8_t(d.second));
    b.push_back(uint8_t(d.second >> 8));
  }
}

// The inner message of a reply starts after the 19-byte header, a 2-byte token and a 2-byte length.
bool reply_inner(const Bytes& r, size_t& start, size_t& len) {
  if (r.size() < 23 || r[0] != 0x8C) return false;
  len = size_t(r[21]) | size_t(r[22]) << 8;
  start = 23;
  return start + len <= r.size();
}

}  // namespace

Bytes object_read_request(const std::vector<ObjItem>& items) {
  Bytes in{0x07, 0x0B, uint8_t(items.size())};
  for (auto& it : items) put_spec(in, it);
  return object_request(in);
}

Bytes object_write_request(const std::vector<ObjItem>& items) {
  Bytes in{0x05, 0x0B, uint8_t(items.size())};
  for (auto& it : items) {
    put_spec(in, it);
    in.push_back(it.size);
    for (uint32_t v : it.values)
      for (int k = 0; k < it.size; k++) in.push_back(uint8_t(v >> (8 * k)));
  }
  return object_request(in);
}

bool parse_object_reply(const Bytes& r, std::vector<ObjItem>& items) {
  size_t p, len;
  if (!reply_inner(r, p, len) || len < 3 || r[p] != 0x08 || r[p + 1] != 0x0B) return false;
  size_t end = p + len;
  int n = r[p + 2];
  p += 3;
  items.clear();
  for (int i = 0; i < n; i++) {
    if (p + 3 > end) return false;
    ObjItem it;
    it.id = r[p];
    int nd = r[p + 2];
    p += 3;
    if (p + size_t(nd) * 4 + 1 > end) return false;
    for (int d = 0; d < nd; d++) {
      it.dims.push_back({uint16_t(r[p] | r[p + 1] << 8), uint16_t(r[p + 2] | r[p + 3] << 8)});
      p += 4;
    }
    it.size = r[p++];
    if (it.size != 1 && it.size != 2 && it.size != 4) return false;
    size_t cnt = it.count();
    if (p + cnt * it.size > end) return false;
    for (size_t k = 0; k < cnt; k++) {
      uint32_t v = 0;
      for (int b = 0; b < it.size; b++) v |= uint32_t(r[p + b]) << (8 * b);
      it.values.push_back(v);
      p += it.size;
    }
    items.push_back(std::move(it));
  }
  return true;
}

bool object_write_ok(const Bytes& r) {
  size_t p, len;
  return reply_inner(r, p, len) && len == 3 && r[p] == 0x06 && r[p + 1] == 0x0B && r[p + 2] == 0x00;
}

}  // namespace rb
