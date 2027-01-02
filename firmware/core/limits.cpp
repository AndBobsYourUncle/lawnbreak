#include "limits.hpp"

#include <algorithm>
#include <cstdio>

namespace rb {
namespace {
std::string span(int seconds) {
  int m = (seconds + 59) / 60;
  return m < 120 ? std::to_string(m) + " min" : std::to_string(m / 60) + " h" + (m % 60 ? " " + std::to_string(m % 60) + " min" : "");
}
}  // namespace

int day_seconds(const Program& p, int zone) {
  if (zone < 1 || zone > kZoneSlots) return 0;
  int starts = 0;
  for (int s : p.starts) starts += s >= 0 && s < kNoStart;
  double v = double(p.run_s[zone - 1]) * starts * std::max(0, p.seasonal_pct) / 100;
  return int(std::min(v, 7 * 86400.0));
}

std::vector<Held> limit_program(Program& p, const std::vector<SmartZone>& zones, const std::vector<int>& wday,
                                const std::map<int, int>& before) {
  std::vector<Held> held;
  auto on_days = [&] { return int(std::count(p.days, p.days + 7, true)); };
  const bool soon = wday.size() > 1 && (p.days[wday[0]] || p.days[wday[1]]);   // today or tomorrow
  for (int n = 1; n <= kZoneSlots; n++) {
    int day = day_seconds(p, n);
    if (!day || !on_days()) continue;
    SmartZone z;   // not one of ours: the cautious side of every limit but the inches
    for (const SmartZone& o : zones) if (o.zone == n) z = o;
    const bool spray = z.heads == "spray";
    const double more = std::min(1.5, std::max(1.0, z.adjust));
    const int day_max = (spray ? kDayMinSpray : kDayMinOther) * 60;
    const double week_max = (spray ? kWeekMinSpray : kWeekMinOther) * 60 * more;
    auto b = before.find(n);
    const double week = soon ? day + (b == before.end() ? 0 : b->second) : 0;
    std::string why;
    if (day > day_max) {
      why = span(day) + " in a day is too long. Check its sprinkler rate";
    } else if (double(day) * on_days() > week_max || week > week_max) {
      why = span(int(std::max(double(day) * on_days(), week))) + " in a week is too long. Check its sprinkler rate";
    } else if (z.rate_in_hr > 0 && week / 3600 * z.rate_in_hr > kWeekIn * more) {
      char t[120];
      snprintf(t, sizeof t, "it would pass %.1f inches in 7 days. Is that lawn really that dry?", kWeekIn * more);
      why = t;
    }
    if (why.empty()) continue;
    p.run_s[n - 1] = 0;
    held.push_back({n, why});
  }
  bool any = false;
  for (uint32_t s : p.run_s) any |= s > 0;
  if (!any && !held.empty()) std::fill(p.days, p.days + 7, false);
  // Repeated every week, the days left must fit too: the furthest ones go first, and a later evening can add them back.
  for (const SmartZone& z : zones) {
    const double in = day_seconds(p, z.zone) / 3600.0 * z.rate_in_hr, most = kWeekIn * std::min(1.5, std::max(1.0, z.adjust));
    for (size_t k = wday.size(); k-- > 2 && in * on_days() > most;) p.days[wday[k]] = false;
  }
  return held;
}
}  // namespace rb
