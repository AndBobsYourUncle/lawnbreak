// Smart watering (docs/smart-watering.md): a daily water balance per zone, in inches, from the forecast's
// evapotranspiration (ET0) and rain, and a start time chosen for the least wind. Pure logic: the Api feeds it the
// forecast, the runs that happened and the watering rules, and writes the plan into one program on the controller.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "weather.hpp"

namespace rb {

// One zone as its owner describes it. Plant, soil and sun are names (tables in smart.cpp) so the app stays simple.
struct SmartZone {
  int zone = 0;                  // 1-based
  bool on = false;               // managed by smart watering
  double rate_in_hr = 0;         // measured with the cup test
  std::string plant = "cool_grass";   // a grass species (tall_fescue, bermuda, ...) or shrubs, trees, natives, vegetables
  std::string soil = "loam";     // sand, loam, clay
  std::string sun = "full";      // full, part, shade
  double adjust = 1.0;           // the owner's "a bit more / a bit less" (0.5-1.5)
  double deficit_in = 0;         // state: water used since the root zone was last full
};

struct SmartConfig {
  bool enabled = false;
  int program = 3;               // the controller program smart watering manages (0 = A, 3 = D)
  int win_from = 3 * 60, win_to = 9 * 60;   // allowed start window, minutes after local midnight
  std::vector<SmartZone> zones;
};

// Numbers behind the names, and the model's own constants.
bool known_plant(const std::string& plant);
double plant_kc(const std::string& plant);
double root_in(const std::string& plant);
double soil_awc(const std::string& soil);   // available water, inches per inch of soil
double sun_factor(const std::string& sun);
double bucket_in(const SmartZone& z);       // inches the root zone holds between full and wilting
constexpr double kTrigger = 0.5;            // water when half the bucket is used (management allowed depletion)
constexpr double kHardLimit = 0.65;         // never let it get past this while waiting out the wind
constexpr double kMaxPerRun = 1.0;          // inches in one watering, at most

// Share of the water that doesn't land where it should, at a 10 m forecast wind (mph). An estimate from
// sprinkler uniformity studies (UC Salinas Valley: DU 0.72 at 6.6 mph, 0.55 at 12.5 mph); the owner's own cup
// tests on a calm and a windy day will replace it.
double wind_loss(double wind10_mph);

// Share lost to evaporation while spraying, from the forecast's hourly ET0 at that hour (mm/hour): next to
// nothing at night, about an eighth in the early-afternoon peak. An estimate, like wind_loss.
double evap_loss(double et0_mm_hr);
// Everything a run starting at t loses (wind + evaporation), from the hourly forecast; capped at 60%.
double run_loss(const Forecast& f, int64_t t);
// Hours a run ending at `end` leaves the leaves wet before the sun dries them (0 if it ends after sunrise and
// before late afternoon). Long wet spells overnight invite fungus (brown patch in tall fescue).
double wet_hours(int64_t end, int64_t sunrise);
constexpr double kWetCost = 0.01;   // in the start-time score: one hour of wet leaves ~ 1% of the water

// Daily ET0 (inches) by Hargreaves, from the day's min and max temperature, for when the forecast has no ET0.
double hargreaves_in(double tmin_c, double tmax_c, double lat_deg, int day_of_year);
// Sunrise (unix seconds) on the UTC day containing `noonish`, or 0 in polar day/night.
int64_t sunrise_utc(double lat, double lon, int64_t noonish);

// Water used (inches of ET0) and rain (inches) between two times, from the hourly forecast.
struct Weather24 { double et0_in = 0, rain_in = 0; bool et_known = false; };
Weather24 sum_weather(const Forecast& f, int64_t from, int64_t to, double lat);

// Update one zone's deficit: crop water use minus rain that soaks in, minus water given (already net of wind).
void update_deficit(SmartZone& z, double et0_in, double rain_in, double given_in);

struct ZonePlan {
  int zone = 0;
  double need_in = 0;            // what it'll be given (lands on the lawn)
  int seconds = 0;               // how long it runs, including what the wind will take
  double wind_mph = 0, loss = 0;
  std::string why;               // "0.46 in used of 0.90", "not yet: 0.21 of 0.90"
};

struct Plan {
  bool ok = false;               // false: couldn't plan (no forecast); leave the controller as it is
  bool water = false;            // something runs in the window
  bool deferred = false;         // due, but waiting a day for calmer weather
  int64_t start = 0;             // unix seconds of the planned start (when water)
  int start_min = -1;            // the same, minutes after local midnight
  double loss = 0;               // average share lost to wind at the chosen time
  int64_t sunrise = 0;
  std::vector<ZonePlan> zones;   // every managed zone, due or not
  std::string summary;           // one line for the log
};

// The day to plan for: local midnight of that day (unix seconds), whether watering is allowed that day, and the
// no-watering window from the rules (minutes after midnight, -1 = none).
struct PlanDay { int64_t midnight = 0; bool allowed = true; };

// Plan the next watering. `day1` is tomorrow; `day2` the day after (for waiting out the wind); `days_to_next`
// how many days after day1 until the next allowed day (for zones that can't wait that long).
Plan make_plan(const SmartConfig& c, const Forecast& f, double lat, double lon, PlanDay day1, PlanDay day2,
               int days_to_next, int no_from, int no_to);

}  // namespace rb
