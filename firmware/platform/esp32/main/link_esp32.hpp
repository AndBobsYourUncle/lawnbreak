// Link for the ESP32 module (module v1, the module kit, the breadboard build; pins from board.hpp). Boards can differ in which way up D0 delivers the
// controller's line; uart_mode() looks and sets the UART to match.
//   TX (XIAO D1, v1 GPIO10): drives U5's LED cathode through R4 from 3.3 V, so the controller's pin 4
//       follows it (low = LED on = pin 4 pulled low). R5 holds it high (released) while the chip boots.
//       A plain GPIO for Manchester, UART1 TX at 9600 baud after the switch.
//   RX (XIAO D0, v1 GPIO14): U4's output, pulled up by R3: the controller's pin 2, same sense.
// Manchester is timed the way the Pi does it (absolute deadlines, polling the receive line while waiting),
// on a task pinned to core 1, away from Wi-Fi on core 0.
#pragma once
#include <cstdint>
#include <string>

#include "link.hpp"

namespace rb {

class Esp32Link : public Link {
 public:
  void begin();
  void manchester_mode() override;
  std::vector<Bytes> manchester_exchange(const std::vector<Bytes>& payloads, int listen_ms) override;
  void uart_mode() override;
  bool uart_request(const Bytes& payload, int timeout_ms, Bytes& reply, bool& ok) override;
  std::vector<Edge> listen(int ms) override;
  void release() override;
  uint64_t now_ms() override;
  void sleep_ms(int ms) override;
  uint32_t random32() override;
  void log(const std::string& line) override;
  bool verbose = false;

 private:
  bool uart_on_ = false;
  bool rx_inverted_ = false;
  bool polarity_known_ = false;
};

}  // namespace rb
