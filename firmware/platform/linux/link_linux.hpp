// Link for a Raspberry Pi 4 with the tap HAT (TX path enabled: SJ5 bridged on v1, JP1 capped on v2).
//   TX: GPIO12. Output for Manchester (bit-banged through /dev/gpiomem), ALT4 = UART5 TX for 9600 baud.
//       GPIO12 drives the 6N137 LED's cathode, so pin 4's level follows GPIO12 (high = released).
//   RX: GPIO5 = channel A = controller -> module. Captured raw for Manchester, /dev/ttyAMA3 for UART.
// Needs /boot/firmware/config.txt: dtoverlay=uart3, dtoverlay=uart5, and the user in
// the gpio + dialout groups.
#pragma once
#include <cstdint>
#include <string>

#include "../../core/link.hpp"

namespace rb {

class LinuxLink : public Link {
 public:
  bool open_all(std::string& err);
  void manchester_mode() override;
  std::vector<Bytes> manchester_exchange(const std::vector<Bytes>& payloads, int listen_ms) override;
  void uart_mode() override;
  bool uart_request(const Bytes& payload, int timeout_ms, Bytes& reply, bool& ok) override;
  void release() override;
  uint64_t now_ms() override;
  void sleep_ms(int ms) override;
  uint32_t random32() override;
  void log(const std::string& line) override;
  bool verbose = false;

 private:
  void set_fn(int gpio, unsigned fn);
  volatile uint32_t* gpio_ = nullptr;
  int tx_fd_ = -1, rx_fd_ = -1;
};

}  // namespace rb
