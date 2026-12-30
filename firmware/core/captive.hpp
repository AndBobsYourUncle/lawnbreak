// The setup portal's DNS answer: while the module's own network is up, every name is the module (192.168.4.1), so a
// phone's "is there internet?" check lands on it and opens its page.
#pragma once
#include <cstdint>
#include <cstring>

namespace rb {

// Turns the query in `buf` (n bytes, room for `cap`) into its reply, in place; the reply's length, or 0 to stay quiet.
// Only an IPv4 question (type A) gets the address. Phones ask for IPv6 (AAAA) and HTTPS records alongside it: those get
// "no such record". An A record in answer to them is thrown away as wrong, and the phone waits out a timeout.
inline int captive_reply(uint8_t* buf, int n, int cap) {
  if (n < 12 || (buf[2] & 0x80) || buf[4] != 0 || buf[5] != 1) return 0;   // a query with one question
  int q = 12;
  while (q < n && buf[q]) q += buf[q] + 1;
  if (q + 5 > n) return 0;
  int type = buf[q + 1] << 8 | buf[q + 2];
  q += 5;   // the name's end, type, class
  buf[2] = uint8_t(0x84 | (buf[2] & 0x01));   // a response, authoritative; "recursion desired" as it was asked
  buf[3] = 0x80;
  memset(buf + 6, 0, 6);
  if (type != 1) return q;
  const uint8_t ans[] = {0xc0, 0x0c, 0, 1, 0, 1, 0, 0, 0, 10, 0, 4, 192, 168, 4, 1};   // that name, A, IN, 10 s
  if (q + int(sizeof ans) > cap) return 0;
  buf[7] = 1;
  memcpy(buf + q, ans, sizeof ans);
  return q + int(sizeof ans);
}

}  // namespace rb
