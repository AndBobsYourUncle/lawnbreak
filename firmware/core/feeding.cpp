#include "feeding.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

namespace rb {

namespace {
// Days since 1970-01-01 for a civil date, and back (Howard Hinnant's algorithms).
int64_t days_from_civil(int y, int m, int d) {
  y -= m <= 2;
  int64_t era = (y >= 0 ? y : y - 399) / 400;
  int64_t yoe = y - era * 400;
  int64_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + doe - 719468;
}
void civil_from_days(int64_t z, int& y, int& m, int& d) {
  z += 719468;
  int64_t era = (z >= 0 ? z : z - 146096) / 146097;
  int64_t doe = z - era * 146097;
  int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  int64_t mp = (5 * doy + 2) / 153;
  d = int(doy - (153 * mp + 2) / 5 + 1);
  m = int(mp < 10 ? mp + 3 : mp - 9);
  y = int(yoe + era * 400 + (m <= 2));
}
int64_t ymd_days(int ymd) { return days_from_civil(ymd / 10000, ymd / 100 % 100, ymd % 100); }
int days_ymd(int64_t z) {
  int y, m, d;
  civil_from_days(z, y, m, d);
  return y * 10000 + m * 100 + d;
}

// The numbers of one array in Open-Meteo's "daily" object: "key":[1.2,null,...] (null as NAN).
bool numbers(const std::string& body, size_t from, const char* key, std::vector<double>& out) {
  std::string k = std::string("\"") + key + "\":[";
  size_t i = body.find(k, from);
  if (i == std::string::npos) return false;
  i += k.size();
  out.clear();
  while (i < body.size() && body[i] != ']') {
    if (body.compare(i, 4, "null") == 0) { out.push_back(NAN); i += 4; }
    else {
      char* end = nullptr;
      double v = strtod(body.c_str() + i, &end);
      if (end == body.c_str() + i) return false;
      out.push_back(v);
      i = size_t(end - body.c_str());
    }
    if (i < body.size() && body[i] == ',') i++;
  }
  return true;
}

const Species kSpecies[] = {
    // cool-season: UC IPM's ranges; typical chosen so clippings left on lands near 2.5 for tall fescue (Rutgers: 2 as good as 4)
    {"tall_fescue", false, 3, 3.3, 6},  {"kentucky_bluegrass", false, 3, 4, 6}, {"perennial_ryegrass", false, 3, 4, 6},
    {"fine_fescue", false, 1, 1.5, 2},  {"cool_grass", false, 2, 3.3, 5},
    // warm-season
    {"bermuda", true, 2, 4, 6},         {"st_augustine", true, 2, 4, 5},        {"zoysia", true, 2, 3, 4},
    {"buffalograss", true, 1, 1.5, 2},  {"warm_grass", true, 2, 3, 5},
};
}  // namespace

int add_days(int ymd, int days) { return days_ymd(ymd_days(ymd) + days); }
int days_between(int a, int b) { return int(ymd_days(b) - ymd_days(a)); }

std::string archive_path(double lat, double lon, int year) {
  char b[256];
  snprintf(b, sizeof b,
           "/v1/archive?latitude=%.2f&longitude=%.2f&start_date=%d-01-01&end_date=%d-12-31"
           "&daily=temperature_2m_mean,temperature_2m_min&timezone=auto",
           lat, lon, year, year);
  return b;
}

bool add_archive_year(const std::string& body, ClimateBuild& b) {
  size_t daily = body.find("\"daily\":{");
  if (daily == std::string::npos) return false;
  // dates: "2016-01-01" strings
  size_t t = body.find("\"time\":[", daily);
  if (t == std::string::npos) return false;
  std::vector<int> month, doy;
  size_t i = t + 8;
  while (i < body.size() && body[i] != ']') {
    if (body[i] == '"' && i + 11 < body.size()) {
      int y = atoi(body.c_str() + i + 1), m = atoi(body.c_str() + i + 6), d = atoi(body.c_str() + i + 9);
      if (m < 1 || m > 12) return false;
      month.push_back(m);
      doy.push_back(int(days_from_civil(y, m, d) - days_from_civil(y, 1, 1)) + 1);
      i = body.find('"', i + 1) + 1;
    } else i++;
  }
  std::vector<double> mean, low;
  if (!numbers(body, daily, "temperature_2m_mean", mean) || !numbers(body, daily, "temperature_2m_min", low)) return false;
  if (mean.size() != month.size() || low.size() != month.size() || month.size() < 300) return false;
  int last_spring = -1, first_fall = -1;
  for (size_t k = 0; k < month.size(); k++) {
    if (!std::isnan(mean[k])) b.sum[month[k] - 1] += mean[k], b.n[month[k] - 1]++;
    if (std::isnan(low[k]) || low[k] > 0) continue;
    if (month[k] <= 6) last_spring = doy[k];
    else if (first_fall < 0) first_fall = doy[k];
  }
  b.years++;
  if (first_fall > 0) b.firsts.push_back(first_fall);
  if (last_spring > 0) b.lasts.push_back(last_spring);
  return true;
}

Climate finish_climate(const ClimateBuild& b, int from_year, double lat, double lon, int64_t at) {
  Climate c;
  for (int m = 0; m < 12; m++) if (b.n[m] == 0) return c;   // a month with no data: not known
  for (int m = 0; m < 12; m++) c.month_c[m] = b.sum[m] / b.n[m];
  auto median = [&](std::vector<int> v) {
    if (v.empty() || int(v.size()) * 2 < b.years) return -1;   // frost in fewer than half the years: none
    std::sort(v.begin(), v.end());
    return v[v.size() / 2];
  };
  c.first_frost = median(b.firsts);
  c.last_frost = median(b.lasts);
  c.years = b.years, c.from_year = from_year, c.lat = lat, c.lon = lon, c.at = at;
  return c;
}

const Species* species(const std::string& plant) {
  for (const Species& s : kSpecies) if (plant == s.plant) return &s;
  return nullptr;
}

double growth_potential(double mean_c, bool warm) {
  double opt = warm ? 31 : 20, var = warm ? 7 : 5.5;   // PACE Turf (Gelernter & Stowell 2005), °C
  double x = (mean_c - opt) / var;
  return std::exp(-0.5 * x * x);
}

double product_lb(double dose_n, int area_sqft, double n_pct) {
  if (dose_n <= 0 || area_sqft <= 0 || n_pct <= 0) return 0;
  return dose_n * area_sqft / 1000.0 / (n_pct / 100.0);
}

FeedPlan plan_feeding(const Climate& c, const std::string& plant, const std::string& soil, const FeedSettings& s,
                      const std::vector<Fed>& log, int today, int64_t now) {
  FeedPlan p;
  const Species* sp = species(plant);
  if (!sp) { p.why = "Feeding is for lawns"; return p; }
  p.warm = sp->warm;
  if (!c.ok()) { p.why = "Learning your yard's year"; return p; }
  for (int m = 0; m < 12; m++) p.gp[m] = growth_potential(c.month_c[m], sp->warm);

  p.year_n = sp->n_typ * (s.clippings ? 0.75 : 1.0) * (s.budget < 0 ? 0.75 : s.budget > 0 ? 1.25 : 1.0);
  p.year_n = std::min(p.year_n, sp->n_hi);
  bool sandy = soil == "sand";
  p.dose_cap = (sandy || (s.bag_slow >= 0 && s.bag_slow < 30)) ? 0.5 : s.bag_slow >= 30 ? 1.0 : 0.75;

  // The months it can use food: growing (GP at least 0.3); cool-season grass not in summer heat; warm-season grass
  // done a month before the first frost.
  std::vector<int> ok;
  for (int m = 0; m < 12; m++) {
    if (p.gp[m] < 0.3) continue;
    if (!sp->warm && c.month_c[m] > 24) continue;
    if (sp->warm && c.first_frost > 0) {
      int mid = int(days_from_civil(2001, m + 1, 15) - days_from_civil(2001, 1, 1)) + 1;
      if (mid > c.first_frost - 30 && mid < c.first_frost + 120) continue;
    }
    ok.push_back(m);
  }
  if (ok.empty()) { p.why = "It doesn't grow enough here for feeding to help"; return p; }
  // As many feedings as the year needs at the dose cap, in the months it grows best.
  int want = int(std::ceil(p.year_n / p.dose_cap - 1e-9));
  std::sort(ok.begin(), ok.end(), [&](int a, int b) { return p.gp[a] > p.gp[b]; });
  if (int(ok.size()) > want) ok.resize(size_t(want));
  double dose = std::min(p.dose_cap, p.year_n / double(ok.size()));
  dose = std::round(dose * 20) / 20;   // to 0.05 lb
  bool chosen[12] = {};
  for (int m : ok) chosen[m] = true;

  int y = today / 10000, mo = today / 100 % 100;
  std::vector<bool> used(log.size(), false);
  for (int i = 0; i < 12; i++) {
    int m = (mo - 1 + i) % 12, yy = y + (mo - 1 + i) / 12;
    if (!chosen[m]) continue;
    Feeding f;
    f.date = yy * 10000 + (m + 1) * 100 + 15;
    f.n = dose;
    f.lb = s.area_sqft > 0 && s.bag_n > 0 ? std::round(product_lb(dose, s.area_sqft, s.bag_n) * 10) / 10 : 0;
    for (size_t k = 0; k < log.size(); k++) {   // a feeding logged within three weeks of it
      if (used[k] || log[k].n <= 0) continue;
      time_t tt = time_t(log[k].at);
      struct tm lt;
      localtime_r(&tt, &lt);
      int d = (lt.tm_year + 1900) * 10000 + (lt.tm_mon + 1) * 100 + lt.tm_mday;
      if (std::abs(days_between(f.date, d)) <= 21) { f.done = true, used[k] = true; break; }
    }
    p.plan.push_back(f);
  }
  for (size_t i = 0; i < p.plan.size(); i++)
    if (!p.plan[i].done && days_between(p.plan[i].date, today) <= 14) { p.next = int(i); break; }
  p.resting = p.gp[mo - 1] < 0.3 || (!sp->warm && c.month_c[mo - 1] > 24);
  for (const Fed& f : log) {
    time_t tt = time_t(f.at);
    struct tm lt;
    localtime_r(&tt, &lt);
    if (lt.tm_year + 1900 == y && f.at <= now) p.given_this_year += f.n;
  }
  p.ok = true;
  return p;
}

int local_ymd(int64_t t) {
  time_t tt = time_t(t);
  struct tm lt;
  localtime_r(&tt, &lt);
  return (lt.tm_year + 1900) * 10000 + (lt.tm_mon + 1) * 100 + lt.tm_mday;
}

}  // namespace rb
