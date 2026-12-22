// Feeding (docs/feeding.md): when to feed a lawn and how much, from its grass and its own yard's climate.
//
// Each grass grows fastest at a temperature of its own (cool-season about 20 °C, warm-season about 31 °C). The PACE
// Turf growth potential turns a month's mean temperature into 0..1: how well the grass can use food then. The
// module learns its yard's year once (ten years of daily temperatures from Open-Meteo's archive, one year per
// request), so Bakersfield fescue gets its spring and fall peaks and Phoenix bermuda its summer hump, with no climate
// zones. The year's nitrogen (a per-species table, less when clippings stay on the lawn) is split into feedings in the
// months it grows best, at most a safe dose each (less on sand), and the bag's numbers turn a dose into pounds.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace rb {

// The yard's year: monthly mean air temperature and the usual frost dates, from the last ten full years.
struct Climate {
  int years = 0;            // years averaged; 0 = not known yet
  int from_year = 0;
  double lat = 0, lon = 0;  // where it's for (rounded, as the weather uses)
  int64_t at = 0;           // when it was worked out
  double month_c[12] = {};  // mean air temperature, °C
  int first_frost = -1;     // usual first fall frost, day of the year (1-366); -1 = none most years
  int last_frost = -1;      // usual last spring frost
  bool ok() const { return years > 0; }
};

// Gathers one year at a time (each an archive request), then finish() averages them.
struct ClimateBuild {
  double sum[12] = {};
  int n[12] = {};
  std::vector<int> firsts, lasts;   // each year's first fall and last spring frost (day of year), when it had one
  int years = 0, frost_years = 0;
};

std::string archive_path(double lat, double lon, int year);   // on archive-api.open-meteo.com
bool add_archive_year(const std::string& body, ClimateBuild& b);
Climate finish_climate(const ClimateBuild& b, int from_year, double lat, double lon, int64_t at);

struct Species {
  const char* plant;
  bool warm;
  double n_lo, n_typ, n_hi;   // lb N per 1,000 sq ft a year (UC IPM, UF/IFAS, Purdue; reports/Lawn feeding schedules)
};
const Species* species(const std::string& plant);   // nullptr: not a lawn (shrubs, trees...): no feeding
double growth_potential(double mean_c, bool warm);   // 0..1

struct FeedSettings {
  int area_sqft = 0;      // 0: not set up
  bool clippings = true;  // left on the lawn (feeds it: a quarter less)
  int budget = 0;         // -1 lighter, 0 normal, +1 heavier
  double bag_n = 0, bag_p = 0, bag_k = 0;   // the bag's three numbers (%), 0 = no bag yet
  int bag_slow = -1;      // % of its N slow-release, -1 = not known
};

struct Fed {
  int64_t at = 0;
  double n = 0;           // lb N per 1,000 sq ft (0 for iron)
  double lb = 0;          // pounds of product weighed out
  std::string what;       // "32-0-10", "iron"
};

struct Feeding {
  int date = 0;           // yyyymmdd, local
  double n = 0;           // lb N per 1,000 sq ft
  double lb = 0;          // of the bag, for the lawn (0: no bag or size yet)
  bool done = false;      // a feeding was logged near it
};

struct FeedPlan {
  bool ok = false;                // false: not a lawn, or the climate isn't known yet
  std::string why;                // when not ok, or a note
  bool warm = false;
  double gp[12] = {};
  double year_n = 0;              // the year's nitrogen
  double dose_cap = 0;            // the most in one feeding
  std::vector<Feeding> plan;      // the next twelve months, in order
  int next = -1;                  // index in plan of the next feeding not done
  bool resting = false;           // growing too little right now to use food
  double given_this_year = 0;     // lb N per 1,000 logged since January 1
};

// `today` is yyyymmdd and `month` its month (1-12), local.
FeedPlan plan_feeding(const Climate& c, const std::string& plant, const std::string& soil, const FeedSettings& s,
                      const std::vector<Fed>& log, int today, int64_t now);

// Pounds of a bag with n_pct % nitrogen for a dose (lb N per 1,000) over area_sqft.
double product_lb(double dose_n, int area_sqft, double n_pct);

int add_days(int yyyymmdd, int days);   // calendar arithmetic on yyyymmdd
int days_between(int a, int b);         // b - a, in days
int local_ymd(int64_t t);              // yyyymmdd

}  // namespace rb
