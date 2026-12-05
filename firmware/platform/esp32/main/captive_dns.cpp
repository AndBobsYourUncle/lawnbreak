// The setup portal's DNS: while the module's own network is up, every name a phone looks up is the module
// (192.168.4.1), so the phone's "is there internet?" check lands on the web page and opens it by itself.
#include "captive_dns.hpp"

#include <sys/socket.h>
#include <netinet/in.h>
#include <cstring>
#include <thread>

namespace lbdns {

void start(std::function<bool()> active) {
  std::thread([active] {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(53);
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    if (fd < 0 || bind(fd, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0) return;
    uint8_t buf[512];
    for (;;) {
      sockaddr_in from{};
      socklen_t fl = sizeof from;
      int n = recvfrom(fd, buf, sizeof buf - 16, 0, reinterpret_cast<sockaddr*>(&from), &fl);
      if (n < 12 || !active()) continue;
      // the question as it came, then one answer: a pointer to the name, type A, class IN, TTL 10 s, 192.168.4.1
      int q = 12;
      while (q < n && buf[q]) q += buf[q] + 1;
      q += 5;   // the name's end, QTYPE, QCLASS
      if (q > n) continue;
      buf[2] = 0x84;   // a response, authoritative
      buf[3] = 0x00;
      buf[6] = 0; buf[7] = 1;   // one answer
      buf[8] = buf[9] = buf[10] = buf[11] = 0;
      const uint8_t ans[] = {0xc0, 0x0c, 0, 1, 0, 1, 0, 0, 0, 10, 0, 4, 192, 168, 4, 1};
      memcpy(buf + q, ans, sizeof ans);
      sendto(fd, buf, q + sizeof ans, 0, reinterpret_cast<sockaddr*>(&from), fl);
    }
  }).detach();
}

}  // namespace lbdns
