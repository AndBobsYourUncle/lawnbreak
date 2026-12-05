#include "link_linux.hpp"

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/select.h>
#include <termios.h>
#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <ctime>
#include <thread>

#include "../../core/manchester.hpp"

namespace rb {

namespace {

constexpr int kTx = 12, kRxA = 5;
constexpr unsigned kFnOutput = 1, kFnAlt4 = 3;   // GPFSEL codes
constexpr int GPSET0 = 7, GPCLR0 = 10, GPLEV0 = 13;

uint64_t mono_ns() {
  timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return uint64_t(ts.tv_sec) * 1000000000ull + uint64_t(ts.tv_nsec);
}

int open_uart(const char* path, int flags, std::string& err) {
  int fd = open(path, flags | O_NOCTTY);
  if (fd < 0) {
    err = std::string("can't open ") + path;
    return -1;
  }
  termios t{};
  tcgetattr(fd, &t);
  cfmakeraw(&t);
  cfsetispeed(&t, B9600);
  cfsetospeed(&t, B9600);
  t.c_cflag |= CLOCAL | CREAD;
  t.c_cflag &= ~(CSTOPB | PARENB | CRTSCTS);
  t.c_cc[VMIN] = 0;
  t.c_cc[VTIME] = 0;
  tcsetattr(fd, TCSANOW, &t);
  return fd;
}

}  // namespace

bool LinuxLink::open_all(std::string& err) {
  int fd = open("/dev/gpiomem", O_RDWR | O_SYNC);
  if (fd < 0) { err = "can't open /dev/gpiomem (is the user in the gpio group?)"; return false; }
  void* m = mmap(nullptr, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
  close(fd);
  if (m == MAP_FAILED) { err = "can't map /dev/gpiomem"; return false; }
  gpio_ = static_cast<volatile uint32_t*>(m);
  tx_fd_ = open_uart("/dev/ttyAMA5", O_WRONLY, err);
  rx_fd_ = open_uart("/dev/ttyAMA3", O_RDONLY | O_NONBLOCK, err);
  return tx_fd_ >= 0 && rx_fd_ >= 0;
}

void LinuxLink::set_fn(int g, unsigned fn) {
  volatile uint32_t& reg = gpio_[g / 10];
  unsigned shift = unsigned(g % 10) * 3;
  reg = (reg & ~(7u << shift)) | (fn << shift);
}

void LinuxLink::manchester_mode() {
  gpio_[kManchesterIdle ? GPSET0 : GPCLR0] = 1u << kTx;   // set the level first, then switch to output
  set_fn(kTx, kFnOutput);
}

void LinuxLink::uart_mode() {
  set_fn(kTx, kFnAlt4);   // UART idles high: pin 4 released
}

void LinuxLink::release() {
  if (gpio_) set_fn(kTx, kFnAlt4);
}

// Same timing method as tools/tap/mtx.c: absolute deadlines (no accumulated jitter), polling the
// receive line while waiting. Runs on the controller thread, which main() pins to CPU 3.
std::vector<Bytes> LinuxLink::manchester_exchange(const std::vector<Bytes>& payloads, int listen_ms) {
  std::vector<uint8_t> hb = manchester_halfbits(payloads);
  std::vector<Edge> edges;
  edges.reserve(4096);
  const double half_ns = kHalfUs * 1000.0;
  uint64_t t0 = mono_ns();
  int prev = (gpio_[GPLEV0] >> kRxA) & 1;
  edges.push_back({0, prev});
  auto poll = [&]() {
    int lv = (gpio_[GPLEV0] >> kRxA) & 1;
    if (lv != prev) {
      prev = lv;
      edges.push_back({(mono_ns() - t0) / 1000.0, lv});
    }
  };
  uint64_t start = t0 + 5000000;   // 5 ms of quiet first, so the decoder sees silence before any reply
  while (mono_ns() < start) poll();
  for (size_t i = 0; i < hb.size(); i++) {
    uint64_t due = start + uint64_t(double(i) * half_ns);
    while (mono_ns() < due) poll();
    gpio_[hb[i] ? GPSET0 : GPCLR0] = 1u << kTx;
  }
  uint64_t tx_end = start + uint64_t(double(hb.size()) * half_ns);
  while (mono_ns() < tx_end) poll();
  gpio_[kManchesterIdle ? GPSET0 : GPCLR0] = 1u << kTx;
  uint64_t end = tx_end + uint64_t(listen_ms) * 1000000ull;
  while (mono_ns() < end) poll();
  std::vector<Bytes> r = manchester_decode(edges, (mono_ns() - t0) / 1000.0);
  if (verbose) {
    std::string s = "manchester: sent";
    for (const Bytes& p : payloads) s += " [" + hex(p) + "]";
    s += ", got";
    for (const Bytes& p : r) s += " [" + hex(p) + "]";
    log(s + " (" + std::to_string(edges.size()) + " edges)");
  }
  return r;
}

bool LinuxLink::uart_request(const Bytes& payload, int timeout_ms, Bytes& reply, bool& ok) {
  tcflush(rx_fd_, TCIFLUSH);
  Bytes f = build_uart(payload);
  if (write(tx_fd_, f.data(), f.size()) != ssize_t(f.size())) return false;
  tcdrain(tx_fd_);
  UartReader rd;
  uint64_t end = mono_ns() + uint64_t(timeout_ms) * 1000000ull;
  uint8_t buf[256];
  for (;;) {
    uint64_t now = mono_ns();
    if (now >= end) return false;
    fd_set fs;
    FD_ZERO(&fs);
    FD_SET(rx_fd_, &fs);
    uint64_t left_us = (end - now) / 1000;
    timeval tv{time_t(left_us / 1000000), suseconds_t(left_us % 1000000)};
    if (select(rx_fd_ + 1, &fs, nullptr, nullptr, &tv) <= 0) continue;
    ssize_t n = read(rx_fd_, buf, sizeof buf);
    for (ssize_t i = 0; i < n; i++) {
      if (rd.feed(buf[i], reply, ok)) {
        if (verbose) log("uart: " + hex(payload) + " -> " + hex(reply) + (ok ? "" : " (bad crc)"));
        return true;
      }
    }
  }
}

uint64_t LinuxLink::now_ms() { return mono_ns() / 1000000; }
void LinuxLink::sleep_ms(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

uint32_t LinuxLink::random32() {
  uint32_t v = 0;
  int fd = open("/dev/urandom", O_RDONLY);
  if (fd >= 0) {
    if (read(fd, &v, sizeof v) != sizeof v) v = uint32_t(mono_ns());
    close(fd);
  }
  return v ? v : 0x12345678u;
}

void LinuxLink::log(const std::string& line) {
  // journald adds the timestamp when running as a service
  fprintf(stdout, "%s\n", line.c_str());
  fflush(stdout);
}

}  // namespace rb
