// The setup portal's DNS: while the module's own network is up, every name a phone looks up is the module
// (192.168.4.1), so the phone's "is there internet?" check lands on the web page and opens it by itself.
#include "captive_dns.hpp"

#include <sys/socket.h>
#include <netinet/in.h>
#include <thread>

#include "captive.hpp"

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
      int n = recvfrom(fd, buf, sizeof buf, 0, reinterpret_cast<sockaddr*>(&from), &fl);
      if (n <= 0 || !active()) continue;
      if (int len = rb::captive_reply(buf, n, sizeof buf)) sendto(fd, buf, len, 0, reinterpret_cast<sockaddr*>(&from), fl);
    }
  }).detach();
}

}  // namespace lbdns
