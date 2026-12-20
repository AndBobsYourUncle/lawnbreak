#include "smart.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>

namespace rb {

namespace {
constexpr double kPi = 3.14159265358979323846;
double rad(double d) { return d * kPi / 180; }
double clamp(double v, double lo, double hi) { return std::max(lo, std::min(hi, v)); }
int doy_utc(int64_t t) {
  time_t tt = time_t(t);
  struct tm g;
  gmtime_r(&tt, &g);
  return g.tm_yday + 1;
}
// The forecast hour covering t (wind in mph), or -1 if the forecast doesn't reach it.
double wind_mph_at(const Forecast& f, int64_t t) {
  for (size_t i = 0; i < f.t.size(); i++)
    if (t >= f.t[i] && t < f.t[i] + 3600) return f.wind_kmh[i] / 1.609344;
  return -1;
}
double et0_at(const Forecast& f, int64_t t) {   // mm in the hour covering t, or -1
  if (f.et0_mm.size() != f.t.size()) return -1;
  for (size_t i = 0; i < f.t.size(); i++)
    if (t >= f.t[i] && t < f.t[i] + 3600) return f.et0_mm[i];
  return -1;
}
std::string inches(double v) {
  char b[16];
  snprintf(b, sizeof b, "%.2f in", v);
  return b;
}
std::string hhmm(int m) {
  char b[8];
  snprintf(b, sizeof b, "%d:%02d", (m / 60) % 24, m % 60);
  return b;
}
}  // namespace

// Plants: grass species first (the lawn is most of the water), then general kinds. Kc from UC/extension turf
// tables (cool-season 0.8, warm-season 0.6, averaged over the season); root depth is the zone that irrigation
// should refill, not the deepest root: tall fescue roots deepest of the cool-season grasses, bluegrass and
// ryegrass shallowest.
namespace {
struct PlantRow { const char* name; double kc, root; };
const PlantRow kPlants[] = {
    {"tall_fescue", 0.8, 8},       {"kentucky_bluegrass", 0.8, 6}, {"perennial_ryegrass", 0.8, 6}, {"fine_fescue", 0.75, 6},
    {"cool_grass", 0.8, 6},        {"bermuda", 0.6, 8},            {"st_augustine", 0.65, 6},      {"zoysia", 0.6, 6},
    {"buffalograss", 0.5, 10},     {"warm_grass", 0.6, 6},         {"shrubs", 0.5, 12},            {"trees", 0.5, 24},
    {"natives", 0.3, 12},          {"vegetables", 0.9, 8},
};
const PlantRow& plant_row(const std::string& p) {
  for (const PlantRow& r : kPlants) if (p == r.name) return r;
  return kPlants[4];   // cool_grass
}
}  // namespace

bool known_plant(const std::string& p) {
  for (const PlantRow& r : kPlants) if (p == r.name) return true;
  return false;
}
double plant_kc(const std::string& p) { return plant_row(p).kc; }
double root_in(const std::string& p) { return plant_row(p).root; }
double soil_awc(const std::string& s) {
  if (s == "sand") return 0.06;
  if (s == "clay") return 0.17;
  return 0.15;  // loam
}
double sun_factor(const std::string& s) {
  if (s == "part") return 0.8;
  if (s == "shade") return 0.6;
  return 1.0;
}
double bucket_in(const SmartZone& z) { return soil_awc(z.soil) * root_in(z.plant); }

double wind_loss(double wind10_mph) {
  double w2 = 0.75 * wind10_mph;   // FAO-56: 10 m wind to about nozzle height
  return clamp(0.02 + 0.03 * (w2 - 4), 0.02, 0.5);
}

double evap_loss(double et0_mm_hr) { return clamp(0.15 * et0_mm_hr, 0, 0.15); }

double run_loss(const Forecast& f, int64_t t) {
  double w = wind_mph_at(f, t), e = et0_at(f, t);
  return clamp(wind_loss(w < 0 ? 0 : w) + evap_loss(e < 0 ? 0 : e), 0, 0.6);
}

double wet_hours(int64_t end, int64_t sunrise) {
  if (!sunrise) return 0;
  if (end <= sunrise) return (sunrise - end) / 3600.0;                // before dawn: wet until the sun's up
  int64_t since = end - sunrise;
  if (since > 9 * 3600) return (sunrise + 86400 - end) / 3600.0;    // late afternoon or evening: wet all night
  return 0;
}

double hargreaves_in(double tmin_c, double tmax_c, double lat_deg, int j) {
  double phi = rad(lat_deg);
  double dr = 1 + 0.033 * std::cos(2 * kPi * j / 365);
  double dec = 0.409 * std::sin(2 * kPi * j / 365 - 1.39);
  double ws = std::acos(clamp(-std::tan(phi) * std::tan(dec), -1, 1));
  double ra = 24 * 60 / kPi * 0.082 * dr * (ws * std::sin(phi) * std::sin(dec) + std::cos(phi) * std::cos(dec) * std::sin(ws));
  double mm = 0.0023 * ((tmin_c + tmax_c) / 2 + 17.8) * std::sqrt(std::max(0.0, tmax_c - tmin_c)) * 0.408 * ra;
  return std::max(0.0, mm) / 25.4;
}

int64_t sunrise_utc(double lat, double lon, int64_t noonish) {
  int64_t day0 = noonish - ((noonish % 86400) + 86400) % 86400;
  double g = 2 * kPi / 365 * (doy_utc(noonish) - 1);
  double eq = 229.18 * (0.000075 + 0.001868 * std::cos(g) - 0.032077 * std::sin(g) - 0.014615 * std::cos(2 * g) - 0.040849 * std::sin(2 * g));
  double dec = 0.006918 - 0.399912 * std::cos(g) + 0.070257 * std::sin(g) - 0.006758 * std::cos(2 * g) + 0.000907 * std::sin(2 * g) -
               0.002697 * std::cos(3 * g) + 0.00148 * std::sin(3 * g);
  double c = std::cos(rad(90.833)) / (std::cos(rad(lat)) * std::cos(dec)) - std::tan(rad(lat)) * std::tan(dec);
  if (c < -1 || c > 1) return 0;
  double ha = std::acos(c) * 180 / kPi;
  double m = 720 - 4 * (lon + ha) - eq;
  return day0 + int64_t(std::lround(m * 60));
}

Weather24 sum_weather(const Forecast& f, int64_t from, int64_t to, double lat) {
  Weather24 w;
  bool has_et = f.et0_mm.size() == f.t.size();
  double tmin = 99, tmax = -99, et = 0;
  int hours = 0;
  for (size_t i = 0; i < f.t.size(); i++) {
    if (f.t[i] < from || f.t[i] >= to) continue;
    hours++;
    w.rain_in += f.rain_mm[i] / 25.4;
    if (has_et) et += f.et0_mm[i];
    if (f.temp_c[i] < 90) tmin = std::min(tmin, f.temp_c[i]), tmax = std::max(tmax, f.temp_c[i]);
  }
  if (hours < 18) return w;   // not enough of the day to say
  w.et_known = true;
  if (has_et) w.et0_in = et / 25.4;
  else if (tmax > -99) w.et0_in = hargreaves_in(tmin, tmax, lat, doy_utc((from + to) / 2)) * (to - from) / 86400.0;
  else w.et_known = false;
  return w;
}

void update_deficit(SmartZone& z, double et0_in, double rain_in, double given_in) {
  double use = et0_in * plant_kc(z.plant) * sun_factor(z.sun) * z.adjust;
  double rain = rain_in < 0.1 ? 0 : rain_in * 0.8;   // light rain mostly doesn't reach the roots
  z.deficit_in = clamp(z.deficit_in + use - rain - given_in, 0, bucket_in(z));
}

namespace {
struct Slot { bool ok = false; int start_min = -1; double loss = 1; std::vector<ZonePlan> runs; int64_t end = 0; };

bool in_no_window(int m, int no_from, int no_to) {
  if (no_from < 0) return false;
  m %= 1440;
  return no_from < no_to ? (m >= no_from && m < no_to) : (m >= no_from || m < no_to);
}

// The best start in the day's window for these needs: the least water lost (wind, and evaporation from the
// hourly ET0), plus a cost for each hour the leaves stay wet before the sun dries them.
Slot best_slot(const SmartConfig& c, const std::vector<ZonePlan>& due, const Forecast& f, int64_t midnight, int64_t sunrise,
               int no_from, int no_to) {
  Slot best;
  double best_score = 1e9;
  bool has_et = f.et0_mm.size() == f.t.size();
  for (int s = c.win_from; s <= c.win_to; s += 10) {
    Slot cand;
    cand.start_min = s;
    int64_t t = midnight + int64_t(s) * 60;
    double lost = 0, given = 0;
    bool ok = true;
    for (const ZonePlan& d : due) {
      double w = wind_mph_at(f, t);
      if (w < 0) { ok = false; break; }
      const SmartZone* z = nullptr;
      for (const SmartZone& zz : c.zones) if (zz.zone == d.zone) z = &zz;
      double l = run_loss(f, t);
      ZonePlan r = d;
      r.wind_mph = w, r.loss = l;
      r.seconds = int(std::ceil(d.need_in / (z->rate_in_hr * (1 - l)) * 3600 / 60.0)) * 60;   // whole minutes
      for (int m = int((t - midnight) / 60); m < int((t - midnight + r.seconds) / 60); m += 5)
        if (in_no_window(m, no_from, no_to)) ok = false;
      t += r.seconds;
      lost += d.need_in * l / (1 - l);
      given += d.need_in;
      cand.runs.push_back(r);
    }
    if (!ok) continue;
    cand.ok = true;
    cand.end = t;
    cand.loss = given > 0 ? lost / (given + lost) : 0;
    double score = cand.loss + kWetCost * wet_hours(t, sunrise);
    if (!has_et && sunrise) {   // no hourly ET0 (MET Norway): a little against the hours after sunrise instead
      int64_t mid = (midnight + int64_t(s) * 60 + t) / 2;
      score += 0.01 * std::max<int64_t>(0, mid - sunrise) / 3600.0;
    }
    if (score < best_score - 1e-9) best_score = score, best = cand;
  }
  return best;
}
}  // namespace

Plan make_plan(const SmartConfig& c, const Forecast& f, double lat, double lon, PlanDay day1, PlanDay day2, int days_to_next,
               int no_from, int no_to) {
  Plan p;
  Weather24 w1 = sum_weather(f, day1.midnight, day1.midnight + 86400, lat);
  if (!w1.et_known) { p.summary = "No forecast for tomorrow, so the program stays as it is"; return p; }
  p.ok = true;
  p.sunrise = sunrise_utc(lat, lon, day1.midnight + 12 * 3600);
  std::vector<ZonePlan> due;
  bool all_can_wait = true;
  for (const SmartZone& z : c.zones) {
    if (!z.on || z.rate_in_hr <= 0) continue;
    ZonePlan zp;
    zp.zone = z.zone;
    double b = bucket_in(z);
    double use1 = w1.et0_in * plant_kc(z.plant) * sun_factor(z.sun) * z.adjust;   // tomorrow's use
    bool trigger = z.deficit_in >= kTrigger * b;
    bool cant_wait = z.deficit_in + use1 * std::max(1, days_to_next) > kHardLimit * b;
    char why[96];
    if (day1.allowed && (trigger || cant_wait)) {
      zp.need_in = std::min(z.deficit_in + use1 * 0.25, kMaxPerRun);   // what's used, plus the morning so far
      snprintf(why, sizeof why, "%s used of %s", inches(z.deficit_in).c_str(), inches(b).c_str());
      if (z.deficit_in + use1 > kHardLimit * b) all_can_wait = false;
      due.push_back(zp);
    } else {
      snprintf(why, sizeof why, "not yet: %s used of %s", inches(z.deficit_in).c_str(), inches(b).c_str());
    }
    zp.why = why;
    p.zones.push_back(zp);
  }
  if (!day1.allowed) { p.summary = "Tomorrow isn't a watering day under your rules"; return p; }
  if (due.empty()) { p.summary = "Nothing needs water tomorrow"; return p; }

  Slot s1 = best_slot(c, due, f, day1.midnight, p.sunrise, no_from, no_to);
  if (!s1.ok) { p.ok = false; p.summary = "No start time fits the window and the rules, so the program stays as it is"; return p; }

  // Waiting out the wind: only when every due zone can go another day, the day after is allowed, and it's
  // clearly calmer then.
  if (s1.loss > 0.10 && all_can_wait && day2.allowed) {
    int64_t sr2 = sunrise_utc(lat, lon, day2.midnight + 12 * 3600);
    Slot s2 = best_slot(c, due, f, day2.midnight, sr2, no_from, no_to);
    if (s2.ok && s2.loss + 0.05 < s1.loss) {
      p.deferred = true;
      char b[160];
      snprintf(b, sizeof b, "Waiting a day: tomorrow's calmest start (%s) would lose about %.0f%% to wind and evaporation; the day after, about %.0f%%",
               hhmm(s1.start_min).c_str(), s1.loss * 100, s2.loss * 100);
      p.summary = b;
      for (ZonePlan& z : p.zones) if (z.need_in > 0) z.why += ", waiting for calmer wind";
      return p;
    }
  }

  p.water = true;
  p.start_min = s1.start_min;
  p.start = day1.midnight + int64_t(s1.start_min) * 60;
  p.loss = s1.loss;
  for (ZonePlan& z : p.zones)
    for (const ZonePlan& r : s1.runs)
      if (r.zone == z.zone) z.seconds = r.seconds, z.wind_mph = r.wind_mph, z.loss = r.loss, z.need_in = r.need_in;
  double total = 0;
  for (const ZonePlan& r : s1.runs) total += r.need_in;
  char b[160];
  snprintf(b, sizeof b, "Watering %zu zone%s at %s (%s in all), the best start in the window: about %.0f%% lost to wind and evaporation",
           s1.runs.size(), s1.runs.size() == 1 ? "" : "s", hhmm(s1.start_min).c_str(), inches(total).c_str(), s1.loss * 100);
  p.summary = b;
  return p;
}

}  // namespace rb
