// What the core needs from the hardware. One implementation per platform:
//   platform/linux/link_linux.cpp   Pi + tap HAT (GPIO12 bit-bang / UART5 TX, GPIO5 capture / UART3 RX)
//   test/sim_link.hpp               a simulated ME3 for tests on any machine
//   platform/esp32/main/link_esp32  the module: polled GPIO for Manchester, then the hardware UART
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "manchester.hpp"
#include "proto.hpp"

namespace rb {

class Link {
 public:
  virtual ~Link() = default;

  // Put the TX pin in Manchester mode, holding the idle level (pin 4 low).
  virtual void manchester_mode() = 0;
  // Send the payloads as one Manchester burst (TM2 frames back to back), then listen for
  // `listen_ms`. Returns the controller's decoded reply payloads (good checksums only).
  virtual std::vector<Bytes> manchester_exchange(const std::vector<Bytes>& payloads, int listen_ms) = 0;

  // Switch the TX pin to the 9600-baud UART (idle high).
  virtual void uart_mode() = 0;
  // Send one UART request and wait up to `timeout_ms` for one reply frame.
  // Returns false on timeout. A frame with a bad CRC sets ok=false.
  virtual bool uart_request(const Bytes& payload, int timeout_ms, Bytes& reply, bool& ok) = 0;

  // Release the TX pin (module silent). Called on shutdown.
  virtual void release() = 0;

  // Debugging (core/debug.cpp). The raw changes on the receive line during the last manchester_exchange(), and a
  // way to record the line without sending. Platforms that can't leave them empty.
  std::vector<Edge> last_edges;
  virtual std::vector<Edge> listen(int ms) { sleep_ms(ms); return {}; }

  virtual uint64_t now_ms() = 0;
  virtual void sleep_ms(int ms) = 0;
  virtual uint32_t random32() = 0;
  virtual void log(const std::string& line) = 0;
};

}  // namespace rb
