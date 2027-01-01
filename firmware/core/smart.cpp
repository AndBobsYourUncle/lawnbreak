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
namespace {
// UC turf coefficients by month (Meyer & Gibeault, as used with CIMIS), as factors of their yearly average.
const double kCoolMonth[12] = {0.61, 0.64, 0.75, 1.04, 0.95, 0.88, 0.94, 0.86, 0.74, 0.75, 0.69, 0.60};   // mean 0.7875
const double kWarmMonth[12] = {0.55, 0.54, 0.76, 0.72, 0.79, 0.68, 0.71, 0.71, 0.62, 0.54, 0.58, 0.55};   // mean 0.6458
bool is_cool(const std::string& p) {
  return p == "tall_fescue" || p == "kentucky_bluegrass" || p == "perennial_ryegrass" || p == "fine_fescue" || p == "cool_grass";
}
bool is_warm(const std::string& p) { return p == "bermuda" || p == "st_augustine" || p == "zoysia" || p == "buffalograss" || p == "warm_grass"; }
}  // namespace

double plant_kc(const std::string& p, int month) {
  double kc = plant_row(p).kc;
  if (month < 1 || month > 12) return kc;
  if (is_cool(p)) return kc * kCoolMonth[month - 1] / 0.7875;
  if (is_warm(p)) return kc * kWarmMonth[month - 1] / 0.6458;
  return kc;
}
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
double bucket_in(const SmartZone& z) { return soil_awc(z.soil) * root_in(z.plant) * z.hold_k; }
double zone_kc(const SmartZone& z, int month, double sun) {
  return plant_kc(z.plant, month) * (sun >= 0 ? sun : sun_factor(z.sun)) * z.adjust * z.use_k;
}

double sun_elevation(double lat, double lon, int64_t t, bool* morning) {
  const double r = M_PI / 180;
  double d = t / 86400.0 - 10957.5;   // days since J2000
  double g = (357.529 + 0.98560028 * d) * r, q = 280.459 + 0.98564736 * d;
  double L = (q + 1.915 * std::sin(g) + 0.020 * std::sin(2 * g)) * r, e = (23.439 - 0.00000036 * d) * r;
  double ra = std::atan2(std::cos(e) * std::sin(L), std::cos(L)), dec = std::asin(std::sin(e) * std::sin(L));
  double gmst = std::fmod(18.697374558 + 24.06570982441908 * d, 24);
  double ha = (gmst * 15 + lon) * r - ra;
  if (morning) *morning = std::sin(ha) < 0;
  return std::asin(std::sin(lat * r) * std::sin(dec) + std::cos(lat * r) * std::cos(dec) * std::cos(ha)) / r;
}

namespace {
// What shades a zone, as heights in the sky: the sun's height when the owner said the sun reached it (morning)
// and when shade reached it (afternoon), on the day they said so. -1: nothing shades that end of the day.
void shade_angles(const SmartZone& z, double lat, double lon, double& am, double& pm) {
  am = pm = -1;
  time_t tt = time_t(z.sun_at);
  struct tm lt;
  localtime_r(&tt, &lt);
  auto at = [&](int minute) {
    struct tm m = lt;
    m.tm_hour = minute / 60, m.tm_min = minute % 60, m.tm_sec = 0, m.tm_isdst = -1;
    return std::max(0.0, sun_elevation(lat, lon, int64_t(mktime(&m))));
  };
  if (z.sun_from >= 0) am = at(z.sun_from);
  if (z.sun_to >= 0) pm = at(z.sun_to);
}
}  // namespace

double sun_k(const SmartZone& z, const Weather24& w) {
  if (z.sun_from < 0 && z.sun_to < 0) return sun_factor(z.sun);
  double am = -1, pm = -1;
  bool angles = w.has_sun && z.sun_at > 0;
  if (angles) shade_angles(z, w.lat, w.lon, am, pm);
  double total = 0, got = 0;
  for (int h = 0; h < 24; h++) {
    double e = w.et0_hour[h], lit = 0;
    for (int k = 0; k < 4; k++) {
      bool in_sun;
      if (angles) in_sun = w.elev[h][k] > (w.am[h][k] ? am : pm);   // above what shades it, on its side of the sky
      else {
        int m = h * 60 + k * 15 + 7;
        in_sun = (z.sun_from < 0 || m >= z.sun_from) && (z.sun_to < 0 || m < z.sun_to);
      }
      lit += in_sun ? 0.25 : 0;
    }
    total += e;
    got += e * (lit + 0.5 * (1 - lit));   // shade still dries about half as fast (the sky's light, the warm air)
  }
  return total > 0 ? got / total : sun_factor(z.sun);
}

double soil_intake(const std::string& s) {
  if (s == "sand") return 0.8;
  if (s == "clay") return 0.15;
  return 0.4;
}
double cycle_max_in(const SmartZone& z) {
  double k = slope_k(z.slope);
  if (z.rate_in_hr <= soil_intake(z.soil) * k) return 9;   // the soil keeps up: no need to split
  return (z.soil == "sand" ? 0.5 : z.soil == "clay" ? 0.15 : 0.25) * k;
}
double slope_k(int slope) {
  static constexpr double at[][2] = {{3, 1}, {6.5, 0.73}, {10, 0.55}, {15, 0.4}};   // percent, share (each band at its middle)
  if (slope <= at[0][0]) return 1;
  for (int i = 1; i < 4; i++)
    if (slope <= at[i][0]) return at[i - 1][1] + (at[i][1] - at[i - 1][1]) * (slope - at[i - 1][0]) / (at[i][0] - at[i - 1][0]);
  return at[3][1];
}
int soak_min(const std::string& s) {
  if (s == "sand") return 15;
  if (s == "clay") return 60;
  return 30;
}

double wind_loss(double wind10_mph) {
  double w2 = 0.75 * wind10_mph;   // FAO-56: 10 m wind to about nozzle height
  return clamp(0.02 + 0.03 * (w2 - 4), 0.02, 0.5);
}

double evap_loss(double et0_mm_hr) { return clamp(0.15 * et0_mm_hr, 0, 0.15); }

double run_loss(const Forecast& f, int64_t t) {
  double w = wind_mph_at(f, t), e = et0_at(f, t);
  return clamp(wind_loss(w < 0 ? 0 : w) + evap_loss(e < 0 ? 0 : e), 0, 0.6);
}

// Average loss over a run of `seconds` from t, sampled every 10 minutes (a long rotor run can drift into wind).
double loss_over(const Forecast& f, int64_t t, int seconds) {
  double sum = 0;
  int n = 0;
  for (int64_t u = t; u < t + std::max(seconds, 1); u += 600) sum += run_loss(f, u), n++;
  return sum / n;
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

Weather24 sum_weather(const Forecast& f, int64_t from, int64_t to, double lat, double lon) {
  Weather24 w;
  w.lat = lat, w.lon = lon;
  if (!std::isnan(lon)) {   // the sun's path over the day, for zones that are shaded part of it
    w.has_sun = true;
    for (int64_t t = from; t < to; t += 900) {
      time_t tt = time_t(t);
      struct tm lt;
      localtime_r(&tt, &lt);
      int k = lt.tm_min / 15;
      w.elev[lt.tm_hour][k] = sun_elevation(lat, lon, t + 450, &w.am[lt.tm_hour][k]);
    }
  }
  bool has_et = f.et0_mm.size() == f.t.size();
  double tmin = 99, tmax = -99, et = 0;
  int hours = 0;
  for (size_t i = 0; i < f.t.size(); i++) {
    if (f.t[i] < from || f.t[i] >= to) continue;
    hours++;
    w.rain_in += f.rain_mm[i] / 25.4;
    if (has_et) {
      et += f.et0_mm[i];
      time_t tt = time_t(f.t[i]);
      struct tm lt;
      localtime_r(&tt, &lt);
      w.et0_hour[lt.tm_hour] += f.et0_mm[i] / 25.4;
    }
    if (f.temp_c[i] < 90) tmin = std::min(tmin, f.temp_c[i]), tmax = std::max(tmax, f.temp_c[i]);
  }
  if (hours < 1 || hours < 0.75 * double(to - from) / 3600) return w;   // the forecast doesn't cover enough of it
  w.et_known = true;
  if (has_et) w.et0_in = et / 25.4;
  else if (tmax > -99) {
    w.et0_in = hargreaves_in(tmin, tmax, lat, doy_utc((from + to) / 2)) * (to - from) / 86400.0;
    double shape = 0;   // no hourly ET0: a day's usual curve, 6 am to 8 pm, highest early afternoon
    for (int h = 6; h < 20; h++) shape += std::sin(M_PI * (h + 0.5 - 6) / 14);
    for (int h = 6; h < 20; h++) w.et0_hour[h] = w.et0_in * std::sin(M_PI * (h + 0.5 - 6) / 14) / shape;
  }
  else w.et_known = false;
  return w;
}

double effective_rain(double rain_in) { return rain_in < 0.1 ? 0 : rain_in * 0.8; }   // light rain mostly doesn't reach the roots

void update_deficit(SmartZone& z, double et0_in, double rain_in, double given_in, int month, double sun) {
  z.deficit_in = clamp(z.deficit_in + et0_in * zone_kc(z, month, sun) - effective_rain(rain_in) - given_in, 0, bucket_in(z));
}

std::string learn(SmartZone& z, const std::string& looks, double hours_since, double last_given_in) {
  double b = bucket_in(z), f = b > 0 ? z.deficit_in / b : 0;
  bool soon = hours_since >= 0 && hours_since < 48;
  char m[260];
  std::string out;
  auto bound = [](double& k) { k = clamp(k, 0.5, 1.6); };
  if (hours_since < 0 && z.looks == 0) {   // a first answer, before any watering on record: its level was a guess
    if (looks == "dry") z.deficit_in = std::max(z.deficit_in, 0.6 * b), out = "Dry, so it's due for water";
    else if (looks == "soggy") z.deficit_in = 0, out = "Soggy, so it's full for now";
    else out = "Fine, as expected";
    return out;
  }
  if (looks == "dry") {
    if (f < 0.55) {
      double step = clamp(1 + 0.3 * (0.6 / std::max(f, 0.15) - 1), 1.05, 1.25);
      if (soon) {
        z.hold_k /= step, bound(z.hold_k);
        snprintf(m, sizeof m, "Dry %.0f hours after watering, so this spot holds less than expected (sandier soil or shallower roots). It'll get less water, more often", hours_since);
      } else {
        z.use_k *= step, bound(z.use_k);
        snprintf(m, sizeof m, "Dry with only %.0f%% of its water used, so it uses water faster than expected. It'll get more", f * 100);
      }
      out = m;
    } else {
      out = "Dry, as expected: it's due for water";
    }
    z.deficit_in = std::max(z.deficit_in, 0.6 * bucket_in(z));
  } else if (looks == "fine") {
    if (f > 0.7) {
      if (!soon) z.hold_k *= 1.1, bound(z.hold_k);
      else z.use_k /= 1.1, bound(z.use_k);
      snprintf(m, sizeof m, "Still fine with %.0f%% of its water used, so %s. %s", f * 100,
               soon ? "it uses less than expected" : "it holds more than expected (deeper roots or heavier soil)",
               soon ? "It'll get a little less" : "Waterings will be a little further apart");
      out = m;
    } else {
      out = "Fine, as expected";
    }
  } else {   // soggy
    if (hours_since >= 0 && hours_since < 30 && last_given_in > 0) {
      z.hold_k /= 1.1, bound(z.hold_k);
      snprintf(m, sizeof m, "Soggy %.0f hours after %.2f in, so that was more than it can take at once. It'll get less at a time",
               hours_since, last_given_in);
    } else {
      z.use_k /= 1.15, bound(z.use_k);
      snprintf(m, sizeof m, "Soggy, so it stays wet longer than expected. It'll get less");
    }
    out = m;
    z.deficit_in = 0;
  }
  z.deficit_in = clamp(z.deficit_in, 0, bucket_in(z));
  return out;
}

namespace {
struct Slot {
  bool ok = false;
  int start_min = -1;
  std::vector<int> starts;
  double loss = 1;
  std::vector<ZonePlan> runs;
  int64_t end = 0;
  double coldest_c = 99;   // the coldest hour a start was turned down for (99: none)
};

double temp_at(const Forecast& f, int64_t t) {   // °C in the hour covering t, or 99 if not known
  for (size_t i = 0; i < f.t.size(); i++)
    if (t >= f.t[i] && t < f.t[i] + 3600) return f.temp_c[i] < 90 ? f.temp_c[i] : 99;
  return 99;
}

bool in_no_window(int m, int no_from, int no_to) {
  if (no_from < 0) return false;
  m %= 1440;
  return no_from < no_to ? (m >= no_from && m < no_to) : (m >= no_from || m < no_to);
}

bool in_busy(const SmartConfig& c, int m) {
  for (const auto& b : c.busy) if (m >= b.first && m < b.second) return true;
  return false;
}

// A Keep dry window over this zone overlapping [a, b), if any.
const DryWindow* dry_over(const SmartConfig& c, int zone, int64_t a, int64_t b) {
  for (const DryWindow& d : c.dry) if (d.covers(zone) && a < d.to && b > d.from) return &d;
  return nullptr;
}

// Kept dry through the whole of that day's start window (and an hour's running after it): no watering that day.
const DryWindow* dry_day(const SmartConfig& c, int zone, int64_t midnight) {
  int64_t a = midnight + int64_t(c.win_from) * 60, b = midnight + int64_t(c.win_to) * 60 + 3600;
  for (const DryWindow& d : c.dry) if (d.covers(zone) && d.from <= a && d.to >= b) return &d;
  return nullptr;
}

const SmartZone* find_zone(const SmartConfig& c, int zone) {
  for (const SmartZone& z : c.zones) if (z.zone == zone) return &z;
  return nullptr;
}

// The best start in the day's window for these needs: the least water lost (wind, and evaporation from the
// hourly ET0), plus a cost for each hour the leaves stay wet before the sun dries them. Zones that would run off
// are split into cycles (every zone in each, as the controller repeats the whole program at each start), with a
// soak between them.
Slot best_slot(const SmartConfig& c, const std::vector<ZonePlan>& due, const Forecast& f, int64_t midnight, int64_t sunrise,
               int no_from, int no_to, int cycles, int soak) {
  Slot best;
  double best_score = 1e9, coldest = 99;
  bool has_et = f.et0_mm.size() == f.t.size();
  for (int s = c.win_from; s <= c.win_to; s += 10) {
    // Each zone runs the same time in every cycle (one run time per zone on the controller), sized for its
    // average loss over the cycles: a first pass guesses the times, the second uses the losses it found.
    std::vector<double> avg_loss(due.size(), 0.1);
    Slot cand;
    bool ok = true;
    for (int pass = 0; pass < 2 && ok; pass++) {
      cand = Slot();
      cand.start_min = s;
      std::vector<double> sum_loss(due.size(), 0);
      std::vector<int> per(due.size());
      for (size_t i = 0; i < due.size(); i++) {
        const SmartZone* z = find_zone(c, due[i].zone);
        per[i] = int(std::ceil(due[i].need_in / cycles / (z->rate_in_hr * (1 - avg_loss[i])) * 60 - 1e-9)) * 60;   // whole minutes
      }
      int64_t t = midnight + int64_t(s) * 60;
      for (int k = 0; k < cycles && ok; k++) {
        if (k) t += int64_t(soak) * 60;
        int m0 = int((t - midnight) / 60);
        if (m0 >= 1440) { ok = false; break; }   // a cycle would start after midnight
        cand.starts.push_back(m0);
        for (size_t i = 0; i < due.size(); i++) {
          if (wind_mph_at(f, t) < 0 || wind_mph_at(f, t + per[i] - 1) < 0) { ok = false; break; }
          double cold = std::min(temp_at(f, t), temp_at(f, t + per[i] - 1));
          if (cold <= kFreezeC) { coldest = std::min(coldest, cold); ok = false; break; }
          if (dry_over(c, due[i].zone, t, t + per[i])) { ok = false; break; }   // Keep dry
          if (!at_roots(find_zone(c, due[i].zone)->heads)) sum_loss[i] += loss_over(f, t, per[i]);
          for (int m = int((t - midnight) / 60); m < int((t - midnight + per[i]) / 60); m += 5)
            if (in_no_window(m, no_from, no_to) || in_busy(c, m)) ok = false;
          t += per[i];
        }
      }
      if (!ok) break;
      cand.end = t;
      double lost = 0, given = 0;
      for (size_t i = 0; i < due.size(); i++) {
        double l = sum_loss[i] / cycles;
        if (pass == 0) { avg_loss[i] = l; continue; }
        ZonePlan r = due[i];
        r.loss = l;
        r.wind_mph = wind_mph_at(f, midnight + int64_t(s) * 60);
        r.cycle_seconds = per[i];
        r.seconds = per[i] * cycles;
        lost += r.need_in * l / (1 - l);
        given += r.need_in;
        cand.runs.push_back(r);
      }
      cand.loss = given > 0 ? lost / (given + lost) : 0;
    }
    if (!ok) continue;
    cand.ok = true;
    bool leaves = false;   // only sprinklers wet the leaves
    for (const ZonePlan& d : due) leaves |= !at_roots(find_zone(c, d.zone)->heads);
    double score = cand.loss + (leaves ? kWetCost * wet_hours(cand.end, sunrise) : 0);
    if (!has_et && sunrise) {   // no hourly ET0 (MET Norway): a little against the hours after sunrise instead
      int64_t mid = (midnight + int64_t(s) * 60 + cand.end) / 2;
      score += 0.01 * std::max<int64_t>(0, mid - sunrise) / 3600.0;
    }
    if (score < best_score - 1e-9) best_score = score, best = cand;
  }
  if (!best.ok) best.coldest_c = coldest;
  return best;
}

// The same with as many rounds as the soils and slopes call for. A slope's extra rounds take longer; when those don't
// fit the window, as many as do (never fewer than flat ground would get): watering a bit fast beats not watering.
Slot best_slot(const SmartConfig& c, const std::vector<ZonePlan>& due, const Forecast& f, int64_t midnight, int64_t sunrise,
               int no_from, int no_to) {
  int cycles = 1, flat = 1, soak = 0;
  for (const ZonePlan& d : due) {
    SmartZone z = *find_zone(c, d.zone);
    auto rounds = [&] { return std::min(int(std::ceil(d.need_in / cycle_max_in(z) - 1e-9)), kMaxCycles); };
    int n = rounds();
    if (n > 1) soak = std::max(soak, soak_min(z.soil));
    cycles = std::max(cycles, n);
    z.slope = 0;
    flat = std::max(flat, rounds());
  }
  Slot s = best_slot(c, due, f, midnight, sunrise, no_from, no_to, cycles, soak);
  while (!s.ok && s.coldest_c >= 90 && cycles > flat) s = best_slot(c, due, f, midnight, sunrise, no_from, no_to, --cycles, soak);
  return s;
}

int month_of(int64_t t) {
  time_t tt = time_t(t);
  struct tm g;
  gmtime_r(&tt, &g);
  return g.tm_mon + 1;
}

double max_temp(const Forecast& f, int64_t from, int64_t to) {
  double m = -99;
  for (size_t i = 0; i < f.t.size(); i++)
    if (f.t[i] >= from && f.t[i] < to && f.temp_c[i] < 90) m = std::max(m, f.temp_c[i]);
  return m;
}
}  // namespace

bool at_roots(const std::string& heads) { return heads == "drip" || heads == "bubbler"; }

bool cool_season(const std::string& p) {
  return p == "tall_fescue" || p == "kentucky_bluegrass" || p == "perennial_ryegrass" || p == "fine_fescue" || p == "cool_grass";
}

int extra_minutes(double inches, double rate, int lo, int hi) {
  if (rate <= 0) return lo;
  return std::max(lo, std::min(hi, int(std::lround(inches / rate * 60))));
}

DayWeather day_weather(const Forecast& f, int64_t from, int64_t to, int64_t now) {
  DayWeather d;
  for (size_t i = 0; i < f.t.size(); i++) {
    if (f.t[i] < from || f.t[i] >= to) continue;
    if (f.temp_c[i] < 90) d.max_c = std::max(d.max_c, f.temp_c[i]), d.min_c = std::min(d.min_c, f.temp_c[i]);
    d.rain_in += f.rain_mm[i] / 25.4;
  }
  d.wind_now_mph = wind_mph_at(f, now);
  return d;
}

bool no_watering_at(int m, int no_from, int no_to) { return in_no_window(m, no_from, no_to); }

void share_group(SmartConfig& c, int from) {
  const SmartZone* src = nullptr;
  for (const SmartZone& z : c.zones) if (z.zone == from) src = &z;
  if (!src || src->group.empty()) return;
  SmartZone s = *src;
  for (SmartZone& z : c.zones)
    if (z.zone != from && z.group == s.group)
      z.plant = s.plant, z.soil = s.soil, z.adjust = s.adjust, z.new_until = s.new_until;
}

Plan make_plan(const SmartConfig& c, const Forecast& f, double lat, double lon, PlanDay day1, PlanDay day2, int days_to_next,
               int no_from, int no_to) {
  Plan p;
  Weather24 w1 = sum_weather(f, day1.midnight, day1.midnight + 86400, lat, lon);
  if (!w1.et_known) { p.summary = "No forecast for tomorrow, so the program is unchanged"; return p; }
  p.ok = true;
  p.sunrise = sunrise_utc(lat, lon, day1.midnight + 12 * 3600);
  int month = month_of(day1.midnight + 12 * 3600);
  // rain from this evening through tomorrow, and the heat over the next two days
  double rain_next = 0;
  for (size_t i = 0; i < f.t.size(); i++)
    if (f.t[i] >= day1.midnight - 6 * 3600 && f.t[i] < day1.midnight + 86400) rain_next += f.rain_mm[i] / 25.4;
  double eff_rain = effective_rain(rain_next);
  double heat_c = max_temp(f, day1.midnight, day1.midnight + 2 * 86400);
  std::vector<ZonePlan> due;
  bool all_can_wait = true;
  for (const SmartZone& z : c.zones) {
    if (!z.on || z.rate_in_hr <= 0 || z.new_until > 0) continue;   // a new lawn gets its short waterings instead
    ZonePlan zp;
    zp.zone = z.zone;
    double b = bucket_in(z);
    double use1 = w1.et0_in * zone_kc(z, month, sun_k(z, w1));   // tomorrow's use
    bool trigger = z.deficit_in >= kTrigger * b;
    bool cant_wait = z.deficit_in + use1 * std::max(1, days_to_next) > kHardLimit * b;
    bool heat = heat_c >= 38 && z.deficit_in >= 0.3 * b;   // 100 °F or more coming: start it full
    bool can_wait_a_day = z.deficit_in + use1 <= kHardLimit * b;
    // Keep dry: kept dry tomorrow, nothing runs; kept dry from the day after, top it up tomorrow, but only if it
    // couldn't last until the first morning after the window.
    const DryWindow* kept = dry_day(c, z.zone, day1.midnight);
    const DryWindow* soon = kept ? nullptr : dry_day(c, z.zone, day1.midnight + 86400);
    int free_in = 2;
    if (soon) while (free_in < 14 && dry_day(c, z.zone, day1.midnight + int64_t(free_in) * 86400)) free_in++;
    bool topup = soon && z.deficit_in >= 0.15 * b && z.deficit_in + use1 * free_in > kHardLimit * b;
    if (topup) can_wait_a_day = false;
    char why[160];
    if (day1.allowed && kept) {
      snprintf(why, sizeof why, "keeping it dry for %s; %s of %s used", kept->label.c_str(), inches(z.deficit_in).c_str(),
               inches(b).c_str());
      zp.why = why;
      p.zones.push_back(zp);
      continue;
    }
    if (!day1.allowed) {
      snprintf(why, sizeof why, "%s of %s used", inches(z.deficit_in).c_str(), inches(b).c_str());
    } else if ((trigger || cant_wait) && can_wait_a_day && !heat && eff_rain >= 0.5 * std::min(z.deficit_in, kMaxPerRun)) {
      snprintf(why, sizeof why, "waiting for %s of rain; %s of %s used", inches(rain_next).c_str(), inches(z.deficit_in).c_str(),
               inches(b).c_str());
    } else if (trigger || cant_wait || heat || topup) {
      zp.need_in = std::min(z.deficit_in + use1 * 0.25, kMaxPerRun);   // what's used, plus the morning so far
      if (topup && !cant_wait)
        snprintf(why, sizeof why, "topping up before %s; %s of %s used", soon->label.c_str(), inches(z.deficit_in).c_str(),
                 inches(b).c_str());
      else if (heat && !trigger && !cant_wait)
        snprintf(why, sizeof why, "topping up before %.0f °F; %s of %s used", heat_c * 9 / 5 + 32, inches(z.deficit_in).c_str(),
                 inches(b).c_str());
      else
        snprintf(why, sizeof why, "due; %s of %s used", inches(z.deficit_in).c_str(), inches(b).c_str());
      if (!can_wait_a_day || heat) all_can_wait = false;
      due.push_back(zp);
    } else {
      snprintf(why, sizeof why, "not yet; %s of %s used", inches(z.deficit_in).c_str(), inches(b).c_str());
    }
    zp.why = why;
    p.zones.push_back(zp);
  }
  if (!day1.allowed) { p.summary = "Tomorrow isn't one of your watering days, so nothing runs"; return p; }
  // A group waters together: when one of its zones is due, the others that are at least a quarter used go
  // too, so the lawn stays even.
  bool added = false;
  for (ZonePlan& zp : p.zones) {
    const SmartZone* z = find_zone(c, zp.zone);
    if (zp.need_in > 0 || !z || z->group.empty() || zp.why.compare(0, 12, "waiting for ") == 0 ||
        zp.why.compare(0, 16, "keeping it dry f") == 0) continue;
    bool group_due = false;
    for (const ZonePlan& d : due) {
      const SmartZone* o = find_zone(c, d.zone);
      group_due |= o && o->group == z->group;
    }
    double b = bucket_in(*z);
    if (!group_due || z->deficit_in < 0.25 * b) continue;
    zp.need_in = std::min(z->deficit_in + w1.et0_in * zone_kc(*z, month, sun_k(*z, w1)) * 0.25, kMaxPerRun);
    char why[160];
    snprintf(why, sizeof why, "with the rest of %s; %s of %s used", z->group.c_str(), inches(z->deficit_in).c_str(), inches(b).c_str());
    zp.why = why;
    due.push_back(zp);
    added = true;
  }
  if (added) std::sort(due.begin(), due.end(), [](const ZonePlan& a, const ZonePlan& b) { return a.zone < b.zone; });
  if (due.empty()) {
    bool rain = false;
    for (const ZonePlan& z : p.zones) rain |= z.why.compare(0, 12, "waiting for ") == 0;
    bool dry = false;
    for (const ZonePlan& z : p.zones) dry |= z.why.compare(0, 16, "keeping it dry f") == 0;
    p.summary = rain ? "Rain is forecast, so no watering tomorrow"
              : dry  ? "Keeping it dry tomorrow, and nothing else needs water"
                     : "Nothing needs water tomorrow";
    return p;
  }

  Slot s1 = best_slot(c, due, f, day1.midnight, p.sunrise, no_from, no_to);
  if (!s1.ok && s1.coldest_c < 90) {   // freezing all through the window: wait for a warmer morning
    char b[160];
    snprintf(b, sizeof b, "Too cold to water tomorrow (%.0f °F)", s1.coldest_c * 9 / 5 + 32);
    p.summary = b;
    for (ZonePlan& z : p.zones) if (z.need_in > 0) z.why += ", waiting out the cold";
    return p;
  }
  if (!s1.ok) { p.ok = false; p.summary = "The watering doesn't fit in the window and your rules, so the program is unchanged. A wider window would help"; return p; }

  // Waiting out the wind: only when every due zone can go another day, the day after is allowed, and it's
  // clearly calmer then.
  if (s1.loss > 0.10 && all_can_wait && day2.allowed) {
    int64_t sr2 = sunrise_utc(lat, lon, day2.midnight + 12 * 3600);
    Slot s2 = best_slot(c, due, f, day2.midnight, sr2, no_from, no_to);
    if (s2.ok && s2.loss + 0.05 < s1.loss) {
      p.deferred = true;
      char b[260];
      snprintf(b, sizeof b, "Waiting a day for calmer weather: tomorrow's best time (%s) would lose about %.0f%% to wind and evaporation, the day after about %.0f%%",
               hhmm(s1.start_min).c_str(), s1.loss * 100, s2.loss * 100);
      p.summary = b;
      for (ZonePlan& z : p.zones) if (z.need_in > 0) z.why += ", waiting a day for calmer wind";
      return p;
    }
  }

  p.water = true;
  p.start_min = s1.start_min;
  p.starts_min = s1.starts;
  p.start = day1.midnight + int64_t(s1.start_min) * 60;
  p.loss = s1.loss;
  for (ZonePlan& z : p.zones)
    for (const ZonePlan& r : s1.runs)
      if (r.zone == z.zone) z.seconds = r.seconds, z.cycle_seconds = r.cycle_seconds, z.wind_mph = r.wind_mph, z.loss = r.loss, z.need_in = r.need_in;
  double total = 0;
  for (const ZonePlan& r : s1.runs) total += r.need_in;
  char b[260], cyc[48] = "";
  if (s1.starts.size() > 1) snprintf(cyc, sizeof cyc, " in %zu rounds to soak in", s1.starts.size());
  snprintf(b, sizeof b, "Watering %zu zone%s at %s, %s in all%s. About %.0f%% lost to wind and evaporation, the least in your window",
           s1.runs.size(), s1.runs.size() == 1 ? "" : "s", hhmm(s1.start_min).c_str(), inches(total).c_str(), cyc, s1.loss * 100);
  p.summary = b;
  for (const ZonePlan& z : p.zones)
    if (z.seconds > 0 && z.why.compare(0, 18, "topping up before ") == 0) {
      size_t semi = z.why.find(';');
      p.summary = "Topping up before " + z.why.substr(18, semi - 18) + ". " + p.summary;
      break;
    }
  return p;
}

std::vector<Plan> plan_ahead(SmartConfig c, const Forecast& f, double lat, double lon, const std::vector<PlanDay>& days,
                             const std::vector<int>& to_next, int no_from, int no_to) {
  std::vector<Plan> out;
  for (size_t k = 0; k + 1 < days.size() && k < to_next.size(); k++) {
    Plan p = make_plan(c, f, lat, lon, days[k], days[k + 1], to_next[k], no_from, no_to);
    if (!p.ok) break;
    Weather24 w = sum_weather(f, days[k].midnight, days[k].midnight + 86400, lat, lon);
    out.push_back(p);
    if (!w.et_known) break;
    int month = month_of(days[k].midnight + 12 * 3600);
    for (SmartZone& z : c.zones) {
      if (!z.on) continue;
      double given = 0;
      if (p.water)
        for (const ZonePlan& r : p.zones) if (r.zone == z.zone && r.seconds > 0) given = r.need_in;
      update_deficit(z, w.et0_in, w.rain_in, given, month, sun_k(z, w));
    }
  }
  return out;
}

}  // namespace rb
