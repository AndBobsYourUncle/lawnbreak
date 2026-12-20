#include "link_esp32.hpp"

#include <cstdio>

#include "board.hpp"
#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_random.h"
#include "esp_rom_gpio.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "manchester.hpp"
#include "sdkconfig.h"
#include "soc/gpio_sig_map.h"

namespace rb {
namespace {
gpio_num_t kTx = GPIO_NUM_NC, kRx = GPIO_NUM_NC;   // the board's (board.hpp), set by begin()
constexpr uart_port_t kUart = UART_NUM_1;
inline uint64_t mono_us() { return uint64_t(esp_timer_get_time()); }
}  // namespace

void Esp32Link::begin() {
  kTx = lbboard::pins().tx;
  kRx = lbboard::pins().rx;
  uart_config_t c{};
  c.baud_rate = 9600;
  c.data_bits = UART_DATA_8_BITS;
  c.parity = UART_PARITY_DISABLE;
  c.stop_bits = UART_STOP_BITS_1;
  c.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
  c.source_clk = UART_SCLK_DEFAULT;
  uart_driver_install(kUart, 1024, 0, 0, nullptr, 0);
  uart_param_config(kUart, &c);
  gpio_config_t in{};
  in.pin_bit_mask = 1ull << kRx;
  in.mode = GPIO_MODE_INPUT;
  gpio_config(&in);
  release();
}

void Esp32Link::manchester_mode() {
  // detach the UART from the pins and drive TX as a plain output: level first, then output
  gpio_set_level(kTx, kManchesterIdle);
  esp_rom_gpio_connect_out_signal(kTx, SIG_GPIO_OUT_IDX, false, false);
  gpio_set_direction(kTx, GPIO_MODE_OUTPUT);
  gpio_set_direction(kRx, GPIO_MODE_INPUT);
  uart_on_ = false;
}

void Esp32Link::uart_mode() {
  // Which way up does D0 deliver the controller's line? Its UART idles high. A 6N137 front end passes that on as high;
  // the kit's PC817 as low. Just after the handshake the controller is quiet, so look at D0 for 3 ms
  // and set the UART to match: one firmware for every board. (The Manchester decoder tries both polarities itself.)
  int high = 0, n = 0;
  for (uint64_t t = mono_us(); mono_us() - t < 3000; n++) high += gpio_get_level(kRx);
  bool inv = high * 2 < n;
  if (inv != rx_inverted_ || !polarity_known_) {
    uart_set_line_inverse(kUart, inv ? UART_SIGNAL_RXD_INV : UART_SIGNAL_INV_DISABLE);
    log(std::string("link: controller line reads ") + (inv ? "inverted (phototransistor opto)" : "upright"));
    rx_inverted_ = inv;
    polarity_known_ = true;
  }
  uart_set_pin(kUart, kTx, kRx, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);   // UART idles high: pin 4 released
  uart_flush_input(kUart);
  uart_on_ = true;
}

void Esp32Link::release() {
  // input with the chip's pull-up: the opto's LED stays off, so pin 4 is released, as an unplugged module would leave
  // it. The kit also has its own pull-up on TX; module v1 has none, so this pull-up is what holds it there.
  esp_rom_gpio_connect_out_signal(kTx, SIG_GPIO_OUT_IDX, false, false);
  gpio_set_direction(kTx, GPIO_MODE_INPUT);
  gpio_set_pull_mode(kTx, GPIO_PULLUP_ONLY);
  uart_on_ = false;
}

std::vector<Bytes> Esp32Link::manchester_exchange(const std::vector<Bytes>& payloads, int listen_ms) {
  std::vector<uint8_t> hb = manchester_halfbits(payloads);
  std::vector<Edge> edges;
  edges.reserve(4096);
  const double half_us = kHalfUs;
  uint64_t t0 = mono_us();
  int prev = gpio_get_level(kRx);
  edges.push_back({0, prev});
  auto poll = [&]() {
    int lv = gpio_get_level(kRx);
    if (lv != prev) {
      prev = lv;
      edges.push_back({double(mono_us() - t0), lv});
    }
  };
  uint64_t start = t0 + 5000;   // 5 ms of quiet first, so the decoder sees silence before any reply
  while (mono_us() < start) poll();
  for (size_t i = 0; i < hb.size(); i++) {
    uint64_t due = start + uint64_t(double(i) * half_us);
    while (mono_us() < due) poll();
    gpio_set_level(kTx, hb[i]);
  }
  uint64_t tx_end = start + uint64_t(double(hb.size()) * half_us);
  while (mono_us() < tx_end) poll();
  gpio_set_level(kTx, kManchesterIdle);
  // listening: polled too (the reply's edges need microsecond times); the core-1 idle task isn't watched
  // (sdkconfig.defaults), so these busy spells don't trip the watchdog
  uint64_t end = tx_end + uint64_t(listen_ms) * 1000ull;
  while (mono_us() < end) poll();
  std::vector<Bytes> r = manchester_decode(edges, double(mono_us() - t0));
  last_edges = edges;
  if (verbose) {
    std::string s = "manchester: sent";
    for (const Bytes& p : payloads) s += " [" + hex(p) + "]";
    s += ", got";
    for (const Bytes& p : r) s += " [" + hex(p) + "]";
    log(s + " (" + std::to_string(edges.size()) + " edges)");
  }
  return r;
}

std::vector<Edge> Esp32Link::listen(int ms) {
  std::vector<Edge> edges;
  edges.reserve(4096);
  uint64_t t0 = mono_us(), end = t0 + uint64_t(ms) * 1000ull;
  int prev = gpio_get_level(kRx);
  edges.push_back({0, prev});
  while (mono_us() < end && edges.size() < 20000) {
    int lv = gpio_get_level(kRx);
    if (lv != prev) {
      prev = lv;
      edges.push_back({double(mono_us() - t0), lv});
    }
  }
  return edges;
}

bool Esp32Link::uart_request(const Bytes& payload, int timeout_ms, Bytes& reply, bool& ok) {
  if (!uart_on_) uart_mode();
  uart_flush_input(kUart);
  Bytes f = build_uart(payload);
  if (uart_write_bytes(kUart, f.data(), f.size()) != int(f.size())) return false;
  uart_wait_tx_done(kUart, pdMS_TO_TICKS(200));
  UartReader rd;
  uint64_t end = mono_us() + uint64_t(timeout_ms) * 1000ull;
  uint8_t buf[64];
  while (mono_us() < end) {
    int left_ms = int((end - mono_us()) / 1000) + 1;
    int n = uart_read_bytes(kUart, buf, sizeof buf, pdMS_TO_TICKS(left_ms < 20 ? left_ms : 20));
    for (int i = 0; i < n; i++) {
      if (rd.feed(buf[i], reply, ok)) {
        if (verbose) log("uart: " + hex(payload) + " -> " + hex(reply) + (ok ? "" : " (bad crc)"));
        return true;
      }
    }
  }
  return false;
}

uint64_t Esp32Link::now_ms() { return mono_us() / 1000; }
void Esp32Link::sleep_ms(int ms) { vTaskDelay(pdMS_TO_TICKS(ms > 0 ? ms : 1)); }
uint32_t Esp32Link::random32() { return esp_random(); }   // hardware RNG (real entropy once the radio is on)
void Esp32Link::log(const std::string& line) { printf("%s\n", line.c_str()); }

}  // namespace rb
