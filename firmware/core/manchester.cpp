#include "manchester.hpp"

#include <algorithm>
#include <cmath>

namespace rb {

std::vector<uint8_t> manchester_halfbits(const std::vector<Bytes>& payloads) {
  std::vector<uint8_t> hb;
  for (const Bytes& p : payloads) {
    for (uint8_t byte : build_tm2(p)) {
      for (int k = 7; k >= 0; k--) {
        bool one = (byte >> k) & 1;
        hb.push_back(one ? 1 : 0);
        hb.push_back(one ? 0 : 1);
      }
    }
  }
  return hb;
}

namespace {

struct Run {
  int level;
  double dur;
  double start;
};

constexpr double kSilenceUs = 3000;   // a steady level longer than this ends a burst

double median(std::vector<double> v) {
  std::sort(v.begin(), v.end());
  size_t n = v.size();
  return n % 2 ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2;
}

// Optos stretch one level and shorten the other: estimate from single-half-bit pulses.
double opto_bias(const std::vector<Run>& b) {
  std::vector<double> hi, lo;
  for (const Run& r : b) {
    if (r.dur > 0.5 * kHalfUs && r.dur < 1.5 * kHalfUs) (r.level ? hi : lo).push_back(r.dur);
  }
  if (hi.size() < 3 || lo.size() < 3) return 0;
  return (median(hi) - median(lo)) / 2;
}

bool half_bits(const std::vector<Run>& b, double bias, std::vector<int>& out) {
  out.clear();
  for (const Run& r : b) {
    double d = r.level ? r.dur - bias : r.dur + bias;
    int n = int(std::lround(d / kHalfUs));
    if ((n != 1 && n != 2) || std::fabs(d - n * kHalfUs) > 0.35 * n * kHalfUs) return false;
    for (int i = 0; i < n; i++) out.push_back(r.level);
  }
  return true;
}

bool is_uart(const std::vector<Run>& b) {
  std::vector<double> d;
  for (const Run& r : b) d.push_back(r.dur);
  std::sort(d.begin(), d.end());
  return d[d.size() / 10] < 150;
}

// Try both phases, both polarities, and an extra idle-level half-bit at either end
// (the ME3's replies start with a half-bit at the idle level, which merges into the silence).
std::vector<Bytes> decode_burst(const std::vector<Run>& burst, int idle) {
  double bias = opto_bias(burst);
  int best = 0;
  std::vector<Bytes> best_frames;
  for (int pre = 0; pre < 2; pre++) {
    for (int extra = 0; extra < 2; extra++) {
      Run half_idle{idle, kHalfUs + bias * (idle ? 1 : -1), 0};
      std::vector<Run> b;
      if (pre) b.push_back(half_idle);
      b.insert(b.end(), burst.begin(), burst.end());
      if (extra) b.push_back(half_idle);
      std::vector<int> hb;
      if (!half_bits(b, bias, hb)) continue;
      for (int phase = 0; phase < 2; phase++) {
        for (int inv = 0; inv < 2; inv++) {
          std::vector<int> bits;
          bool bad = false;
          for (size_t i = phase; i + 1 < hb.size(); i += 2) {
            int x = hb[i] ^ inv, y = hb[i + 1] ^ inv;
            if (x == y) { bad = true; break; }
            bits.push_back(x == 1 ? 1 : 0);
          }
          if (bad || bits.empty()) continue;
          Bytes stream;
          for (size_t i = 0; i + 8 <= bits.size(); i += 8) {
            uint8_t v = 0;
            for (int k = 0; k < 8; k++) v = uint8_t(v << 1 | bits[i + k]);
            stream.push_back(v);
          }
          std::vector<Bytes> good;
          int found = tm2_frames(stream, good);
          int score = found + int(good.size()) +
                      (stream.size() >= 2 && stream[0] == 0xF5 && stream[1] == 0xF5 ? 1 : 0);
          if (score > best) { best = score; best_frames = good; }
        }
      }
    }
  }
  return best_frames;
}

}  // namespace

std::vector<Bytes> manchester_decode(const std::vector<Edge>& edges, double t_end_us) {
  std::vector<Bytes> out;
  if (edges.empty()) return out;
  std::vector<Run> rs;
  for (size_t i = 0; i < edges.size(); i++) {
    double nxt = i + 1 < edges.size() ? edges[i + 1].t_us : t_end_us;
    rs.push_back({edges[i].level, nxt - edges[i].t_us, edges[i].t_us});
  }
  double tot[2] = {0, 0};
  for (const Run& r : rs) tot[r.level ? 1 : 0] += r.dur;
  int before = tot[1] >= tot[0] ? 1 : 0;
  std::vector<Run> cur;
  auto flush = [&]() {
    if (cur.size() >= 6 && !is_uart(cur)) {
      for (Bytes& p : decode_burst(cur, before)) out.push_back(p);
    }
    cur.clear();
  };
  for (const Run& r : rs) {
    if (r.dur > kSilenceUs) {
      flush();
      before = r.level;
    } else {
      cur.push_back(r);
    }
  }
  flush();
  return out;
}

}  // namespace rb
