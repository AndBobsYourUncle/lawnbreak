// The GPIO setup and timing helpers in this file derive from adidoo's rb_fronts.c
// (github.com/adidoo/rainbird-esp-me3, MIT, (c) 2026 adidoo). See LICENSE-adidoo-rainbird-esp-me3.txt.
// mtx: send one Manchester burst on GPIO12 (the HAT's transmit path to port pin 4), then record both
// receive lines so the controller's reply can be decoded with decode_edges.py.
//
// GPIO12 drives the 6N137 LED's cathode (3.3 V -> 330R -> LED -> GPIO12): GPIO high = LED off =
// pin 4 released (the controller pulls it high), GPIO low = pin 4 pulled low. So the pin-4 level
// follows the GPIO level. GPIO12 must already be an output (talk.py runs `pinctrl set 12 op`).
//
// Usage: mtx <half_us> <idle 0|1> <halfbits> <listen_ms> <out.txt>
//   halfbits: a string of '0'/'1', one character per half-bit, sent back to back from the idle level.
// Output: the same format as tap_edges ("t_ns A B"), from 5 ms before the first transmitted edge, so
// decode_edges.load() reads it. Channel B shows our own transmission, as a check.
#define _GNU_SOURCE
#include <fcntl.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <time.h>

#define GPIO_TX 12
#define GPIO_A 5
#define GPIO_B 9
#define MASK ((1u << GPIO_A) | (1u << GPIO_B))
#define MAX_EDGES 200000
#define GPSET0 7
#define GPCLR0 10
#define GPLEV0 13

static uint64_t now_ns(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (uint64_t) ts.tv_sec * 1000000000ull + ts.tv_nsec;
}

static uint64_t t[MAX_EDGES];
static uint8_t v[MAX_EDGES];
static size_t n;
static uint32_t prev;

static inline void poll_once(volatile uint32_t *gpio, uint64_t start) {
  uint32_t lv = gpio[GPLEV0] & MASK;
  if (lv != prev && n < MAX_EDGES) {
    t[n] = now_ns() - start;
    v[n++] = (uint8_t) (((lv >> GPIO_A) & 1) | (((lv >> GPIO_B) & 1) << 1));
    prev = lv;
  }
}

static inline void drive(volatile uint32_t *gpio, int level) {
  gpio[level ? GPSET0 : GPCLR0] = 1u << GPIO_TX;
}

int main(int argc, char **argv) {
  if (argc != 6) {
    fprintf(stderr, "usage: %s <half_us> <idle 0|1> <halfbits> <listen_ms> <out.txt>\n", argv[0]);
    return 1;
  }
  double half_ns = atof(argv[1]) * 1000.0;
  int idle = atoi(argv[2]);
  const char *hb = argv[3];
  double listen_ms = atof(argv[4]);
  size_t nhb = strlen(hb);
  for (size_t i = 0; i < nhb; i++)
    if (hb[i] != '0' && hb[i] != '1') { fprintf(stderr, "halfbits must be 0/1\n"); return 1; }

  int fd = open("/dev/gpiomem", O_RDWR | O_SYNC);
  if (fd < 0) { perror("/dev/gpiomem"); return 1; }
  volatile uint32_t *gpio = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
  if (gpio == MAP_FAILED) { perror("mmap"); return 1; }

  cpu_set_t cs; CPU_ZERO(&cs); CPU_SET(3, &cs); sched_setaffinity(0, sizeof cs, &cs);
  setpriority(PRIO_PROCESS, 0, -20);
  mlockall(MCL_CURRENT | MCL_FUTURE);

  drive(gpio, idle);
  struct timespec wall; clock_gettime(CLOCK_REALTIME, &wall);
  uint64_t t0 = now_ns();
  uint64_t start = t0 + 5000000;  // 5 ms of idle first, so the decoder sees silence before the burst
  prev = gpio[GPLEV0] & MASK;
  t[n] = 0; v[n++] = (uint8_t) (((prev >> GPIO_A) & 1) | (((prev >> GPIO_B) & 1) << 1));
  while (now_ns() < start) poll_once(gpio, t0);

  // Transmit: absolute deadlines, so jitter never accumulates. Poll the inputs while waiting.
  uint64_t late_max = 0;
  for (size_t i = 0; i < nhb; i++) {
    uint64_t due = start + (uint64_t) (i * half_ns);
    uint64_t tn;
    while ((tn = now_ns()) < due) poll_once(gpio, t0);
    if (tn - due > late_max) late_max = tn - due;
    drive(gpio, hb[i] - '0');
  }
  uint64_t tx_end = start + (uint64_t) (nhb * half_ns);
  while (now_ns() < tx_end) poll_once(gpio, t0);
  drive(gpio, idle);

  uint64_t end = tx_end + (uint64_t) (listen_ms * 1e6);
  while (now_ns() < end) poll_once(gpio, t0);
  uint64_t stop = now_ns();

  FILE *f = fopen(argv[5], "w");
  if (!f) { perror(argv[5]); return 1; }
  fprintf(f, "# mtx gpioA=%d gpioB=%d gpioTX=%d start_unix=%ld.%09ld\n", GPIO_A, GPIO_B, GPIO_TX,
          (long) wall.tv_sec, wall.tv_nsec);
  fprintf(f, "# duration_s=%.3f edges=%zu halfbits=%zu tx_late_max_us=%.1f\n", (stop - t0) / 1e9, n - 1, nhb,
          late_max / 1e3);
  for (size_t i = 0; i < n; i++)
    fprintf(f, "%llu %u %u\n", (unsigned long long) t[i], v[i] & 1, (v[i] >> 1) & 1);
  fclose(f);
  fprintf(stderr, "sent %zu half-bits (latest edge %.1f us late), recorded %zu edges\n", nhb, late_max / 1e3, n - 1);
  return 0;
}
