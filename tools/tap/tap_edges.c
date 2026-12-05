// The GPIO setup and timing helpers in this file derive from adidoo's rb_fronts.c
// (github.com/adidoo/rainbird-esp-me3, MIT, (c) 2026 adidoo). See LICENSE-adidoo-rainbird-esp-me3.txt.
// tap_edges: timestamp every level change on the tap HAT's two receive lines, by busy-polling the
// BCM2711 GPLEV0 register through /dev/gpiomem. This works while the pins are in UART mode, so it
// can run alongside sniff.py, and it captures both link layers (Manchester and UART).
//   GPIO5 = channel A = port pin 2 = controller -> module
//   GPIO9 = channel B = port pin 4 = module -> controller
// Usage: tap_edges <seconds> <out.txt>     (Ctrl+C stops early and still writes the file)
// Output: "# ..." header lines, then "t_ns A B" at the start and at each change.
// It also reports the longest gap between two polls: a gap longer than ~50 us can lose an edge.
// Idea from adidooo's rb_fronts.c (github.com/adidoo/rainbird-esp-me3, MIT); written anew here.
#define _GNU_SOURCE
#include <fcntl.h>
#include <sched.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <time.h>

#define GPIO_A 5
#define GPIO_B 9
#define MASK ((1u << GPIO_A) | (1u << GPIO_B))
#define MAX_EDGES 8000000

static volatile sig_atomic_t stop = 0;
static void on_sig(int s) { (void) s; stop = 1; }

static uint64_t now_ns(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (uint64_t) ts.tv_sec * 1000000000ull + ts.tv_nsec;
}

int main(int argc, char **argv) {
  if (argc != 3) {
    fprintf(stderr, "usage: %s <seconds> <out.txt>\n", argv[0]);
    return 1;
  }
  double secs = atof(argv[1]);
  int fd = open("/dev/gpiomem", O_RDONLY | O_SYNC);
  if (fd < 0) { perror("/dev/gpiomem"); return 1; }
  volatile uint32_t *gpio = mmap(NULL, 4096, PROT_READ, MAP_SHARED, fd, 0);
  if (gpio == MAP_FAILED) { perror("mmap"); return 1; }

  uint64_t *t = malloc(sizeof(uint64_t) * MAX_EDGES);
  uint8_t *v = malloc(MAX_EDGES);
  if (!t || !v) { fprintf(stderr, "out of memory\n"); return 1; }

  // Pin to the last core and raise priority. Not SCHED_FIFO: RT throttling would stall a busy loop
  // for 50 ms every second.
  cpu_set_t cs; CPU_ZERO(&cs); CPU_SET(3, &cs); sched_setaffinity(0, sizeof cs, &cs);
  setpriority(PRIO_PROCESS, 0, -20);
  mlockall(MCL_CURRENT | MCL_FUTURE);
  signal(SIGINT, on_sig); signal(SIGTERM, on_sig);

  struct timespec wall; clock_gettime(CLOCK_REALTIME, &wall);
  uint64_t start = now_ns(), end = start + (uint64_t) (secs * 1e9), prev_t = start, max_gap = 0, gaps50 = 0;
  uint32_t prev = gpio[13] & MASK;  // GPLEV0
  size_t n = 0;
  t[n] = start; v[n++] = (uint8_t) (((prev >> GPIO_A) & 1) | (((prev >> GPIO_B) & 1) << 1));
  while (!stop && n < MAX_EDGES) {
    uint32_t lv = gpio[13] & MASK;
    uint64_t tn = now_ns();
    uint64_t gap = tn - prev_t;
    if (gap > max_gap) max_gap = gap;
    if (gap > 50000) gaps50++;
    prev_t = tn;
    if (lv != prev) {
      t[n] = tn; v[n++] = (uint8_t) (((lv >> GPIO_A) & 1) | (((lv >> GPIO_B) & 1) << 1));
      prev = lv;
    } else if (tn > end) {
      break;
    }
  }
  FILE *f = fopen(argv[2], "w");
  if (!f) { perror(argv[2]); return 1; }
  fprintf(f, "# tap_edges gpioA=%d gpioB=%d start_unix=%ld.%09ld\n", GPIO_A, GPIO_B, (long) wall.tv_sec, wall.tv_nsec);
  fprintf(f, "# duration_s=%.3f edges=%zu max_poll_gap_us=%.1f gaps_over_50us=%llu\n",
          (prev_t - start) / 1e9, n - 1, max_gap / 1e3, (unsigned long long) gaps50);
  for (size_t i = 0; i < n; i++)
    fprintf(f, "%llu %u %u\n", (unsigned long long) (t[i] - start), v[i] & 1, (v[i] >> 1) & 1);
  fclose(f);
  fprintf(stderr, "%zu edges in %.1f s, longest poll gap %.1f us, %llu gaps > 50 us%s\n", n - 1,
          (prev_t - start) / 1e9, max_gap / 1e3, (unsigned long long) gaps50,
          n >= MAX_EDGES ? " (BUFFER FULL)" : "");
  return 0;
}
