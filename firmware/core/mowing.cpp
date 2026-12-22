#include "mowing.hpp"

#include <algorithm>
#include <cmath>

namespace rb {

namespace {
constexpr double kRest = 0.1;         // growth potential under this: hardly growing
constexpr double kHeatC = 24;         // months averaging over this are summer heat (as for feeding)
constexpr double kWateredFloor = 0.6; // a watered cool-season lawn keeps growing in the heat (our estimate)

// The usual temperature on a date: between the middles of the months.
double temp_on(const Climate& c, int date) {
  int m = date / 100 % 100 - 1;
  double x = (date % 100 - 15.5) / 30.4;
  int o = x < 0 ? (m + 11) % 12 : (m + 1) % 12;
  return c.month_c[m] + (c.month_c[o] - c.month_c[m]) * std::fabs(x);
}

double potential(const Climate& c, bool warm, bool watered, int date) {
  double t = temp_on(c, date), gp = growth_potential(t, warm);
  return !warm && watered && t > 20 ? std::max(gp, kWateredFloor) : gp;
}

double height_on(const Climate& c, const MowGrass& g, bool warm, bool watered, const MowSettings& s, int today, bool& raised) {
  auto hot = [&](int d) { return c.month_c[d / 100 % 100 - 1] > kHeatC; };
  raised = !warm && watered && (hot(today) || hot(add_days(today, 14)));   // up two weeks ahead
  double r = raised ? std::min(g.target + 0.5, g.top) : g.target;
  return s.height > 0 ? s.height : r;
}
}  // namespace

const MowGrass* mow_grass(const std::string& plant) {
  static const MowGrass k[] = {
      {"tall_fescue", 2.5, 3.5, 4, 0.2},       {"kentucky_bluegrass", 2, 3, 3.5, 0.2}, {"perennial_ryegrass", 2, 2.5, 3.5, 0.2},
      {"fine_fescue", 2.5, 3, 3.5, 0.15},      {"cool_grass", 2.5, 3, 4, 0.2},         {"bermuda", 1, 1.5, 2, 0.2},
      {"st_augustine", 2.5, 3.5, 4, 0.2},      {"zoysia", 1, 1.5, 2.5, 0.07},          {"buffalograss", 2, 3, 4, 0.1},
      {"warm_grass", 1, 2, 3, 0.15},
  };
  for (const MowGrass& g : k) if (plant == g.plant) return &g;
  return nullptr;
}

double mow_growth(const Climate& c, const MowGrass& g, bool warm, bool watered, double k, int date) {
  return g.peak * k * potential(c, warm, watered, date);
}

MowPlan plan_mowing(const Climate& c, const std::string& plant, bool watered, const MowSettings& s,
                    const std::vector<Mowed>& log, int today) {
  MowPlan p;
  const MowGrass* g = mow_grass(plant);
  const Species* sp = species(plant);
  if (!g || !sp) { p.why = "Mowing is for lawns"; return p; }
  if (!c.ok()) { p.why = "Learning your yard's year"; return p; }
  p.ok = true;
  p.low = g->low, p.top = g->top;
  MowSettings rec = s;
  rec.height = 0;
  p.recommended = height_on(c, *g, sp->warm, watered, rec, today, p.raised);
  p.height = s.height > 0 ? s.height : p.recommended;
  p.mow_at = 1.5 * p.height;
  double room = p.mow_at - p.height;
  // days from a date until that much has grown (400: not this year)
  auto until = [&](int from, double inches) {
    double sum = 0;
    for (int d = 1; d <= 400; d++) {
      sum += mow_growth(c, *g, sp->warm, watered, s.k, add_days(from, d));
      if (sum >= inches) return d;
    }
    return 400;
  };
  p.days = until(today, room);
  bool resting = potential(c, sp->warm, watered, today) < kRest;
  if (log.empty()) { p.state = resting ? "resting" : "unknown"; return p; }
  int64_t at = 0;
  for (const Mowed& m : log) at = std::max(at, m.at);
  p.last = local_ymd(at);
  double grown = 0;
  for (int d = add_days(p.last, 1), n = 0; days_between(d, today) >= 0 && n < 400; d = add_days(d, 1), n++)
    grown += mow_growth(c, *g, sp->warm, watered, s.k, d);
  p.now_in = p.height + grown;
  p.from = add_days(p.last, until(p.last, 0.8 * room));   // a fifth either way: it's a rough estimate
  p.to = add_days(p.last, until(p.last, 1.2 * room));
  p.state = days_between(p.to, today) > 0 ? "late" : days_between(p.from, today) >= 0 ? "due" : resting ? "resting" : "wait";
  return p;
}

double learn_mowing(const Climate& c, const std::string& plant, bool watered, const MowSettings& s, int before, int date,
                    const std::string& cut) {
  const MowGrass* g = mow_grass(plant);
  const Species* sp = species(plant);
  int n = days_between(before, date);
  if (!g || !sp || !c.ok() || n < 3 || n > 60) return s.k;
  double grown = 0;
  for (int d = 1; d <= n; d++) grown += mow_growth(c, *g, sp->warm, watered, s.k, add_days(before, d));
  if (grown < 0.2) return s.k;   // barely growing: the cut says nothing about its pace
  bool raised;
  double share = grown / height_on(c, *g, sp->warm, watered, s, date, raised);   // 0.5 = a third comes off
  double was = cut == "tips" ? std::min(share, 0.3) : cut == "third" ? std::clamp(share, 0.4, 0.6) : cut == "more" ? std::max(share, 0.75) : share;
  return std::clamp(s.k * std::clamp(std::sqrt(was / share), 0.7, 1.4), 0.4, 3.0);   // half way there each time
}

}  // namespace rb
