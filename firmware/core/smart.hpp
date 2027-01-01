// Smart watering (docs/smart-watering.md): a daily water balance per zone, in inches, from the forecast's
// evapotranspiration (ET0) and rain, and a start time chosen for the least wind. Pure logic: the Api feeds it the
// forecast, the runs that happened and the watering rules, and writes the plan into one program on the controller.
#pragma once
#include <cmath>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "weather.hpp"

namespace rb {

// One zone as its owner describes it. Plant, soil and sun are names (tables in smart.cpp) so the app stays simple.
struct SmartZone {
  int zone = 0;                  // 1-based
  bool on = false;               // watered by a smart program (its group is one of the program's lawns); set by the Api
  double rate_in_hr = 0;         // measured with the cup test, or typical for the heads below
  std::string heads;             // spray, rotor, rotary, drip, bubbler; "measured" after a cup test ("" = not said)
  std::string plant = "cool_grass";   // a grass species (tall_fescue, bermuda, ...) or shrubs, trees, natives, vegetables
  std::string soil = "loam";     // sand, loam, clay
  std::string sun = "full";      // full, part, shade
  double adjust = 1.0;           // the owner's "a bit more / a bit less" (0.5-1.5)
  double deficit_in = 0;         // state: water used since the root zone was last full
  // Learned from the owner's looks ("dry", "fine", "soggy"; learn() below), 0.5-1.6, 1 = as the tables say:
  double use_k = 1.0;            // how fast it uses water
  double hold_k = 1.0;           // how much its roots hold
  int looks = 0;
  // In direct sun between these (minutes after local midnight; -1: no shade that end of the day), as the owner saw
  // it on the day `sun_at`. From that day's sun they become the height of what shades it (a house, a tree), and so
  // the shade times for every other day of the year. Both -1: the `sun` preset.
  int sun_from = -1, sun_to = -1;
  int64_t sun_at = 0;
  int slope = 0;                 // how steep it is, percent (rise over run x 100): shorter rounds so it soaks in before it runs off
  int64_t new_until = 0;         // a new lawn (seed or sod) until then: kept damp with short waterings, out of the morning plan
  std::string group;              // the lawn or bed it's part of ("Front lawn"), a zone setting the Api fills in; zones in one
                                 // group share all but sprinklers and sun
};

// Keep dry (core/api_dry.cpp): no watering of these zones from..to (unix seconds; the event plus its dry-before and
// after), so the planner waters around it, topping a zone up first only when it couldn't last until after.
struct DryWindow {
  int64_t from = 0, to = 0;
  std::vector<int> zones;   // empty: every zone
  std::string label;
  bool covers(int zone) const {
    if (zones.empty()) return true;
    for (int z : zones) if (z == zone) return true;
    return false;
  }
};

// What the planner sees for one smart program: the shared settings and zones, with that program's window, and `on`
// set on the zones it waters. (The Api keeps each program's smart settings with the program.)
struct SmartConfig {
  bool enabled = false;
  int program = 3;               // the controller program being planned (0 = A, 3 = D)
  int win_from = 3 * 60, win_to = 9 * 60;   // allowed start window, minutes after local midnight
  std::vector<std::pair<int, int>> busy;    // minutes another smart program already waters (from, to): no overlap
  std::vector<DryWindow> dry;               // Keep dry events
  bool check_ins = true;         // may it ask now and then how a zone looks
  bool cool = false;             // a short afternoon spray on cool-season grass when 100 °F or more is forecast
  std::vector<SmartZone> zones;
};

// The extras the module runs itself, outside the program (it holds one run time per zone for all its starts):
// a new lawn's short waterings, and cooling cool-season grass on a very hot afternoon.
constexpr int kNewLawnSlots[] = {9 * 60, 12 * 60 + 30, 16 * 60};   // minutes after local midnight; each good for 90 min
constexpr double kNewLawnIn = 0.1;       // each: enough to keep the top half inch damp
constexpr double kCoolIn = 0.08;         // a syringe: wets the blades, cools them as it dries
constexpr double kCoolAtC = 38;          // 100 °F
bool cool_season(const std::string& plant);
// Drip or bubblers: water at the roots, so nothing lost to wind or evaporation and no wet leaves.
bool at_roots(const std::string& heads);
int extra_minutes(double inches, double rate_in_hr, int lo, int hi);   // whole minutes for a light watering
struct DayWeather { double max_c = -99, min_c = 99, rain_in = 0, wind_now_mph = -1; };
DayWeather day_weather(const Forecast& f, int64_t from, int64_t to, int64_t now);
bool no_watering_at(int minute, int no_from, int no_to);

// Numbers behind the names, and the model's own constants.
bool known_plant(const std::string& plant);
// The plant's coefficient; for grasses, month by month (1-12; 0 = the year's average), from UC's turf
// coefficients (Meyer & Gibeault): cool-season grass uses relatively more in spring, less in winter.
double plant_kc(const std::string& plant, int month = 0);
double zone_kc(const SmartZone& z, int month, double sun = -1);   // plant x sun x the owner's adjust x what's been learned
double root_in(const std::string& plant);
double soil_awc(const std::string& soil);   // available water, inches per inch of soil
double sun_factor(const std::string& sun);
double bucket_in(const SmartZone& z);       // inches the root zone holds between full and wilting (x hold_k)
// Cycle and soak: how much water a cycle can put down before it runs off (inches; large when the sprinklers are
// slower than the soil soaks it up), and how long to let it soak in before the next cycle (minutes).
double soil_intake(const std::string& soil);   // inches per hour
double cycle_max_in(const SmartZone& z);
// What a slope leaves of both, against flat ground (1 down to 0.4). From the NRCS table in UC ANR 8216, whose
// maximum rates average 73% of flat's at 5-8% and 55% at 8-12% across its soils; blended between those bands.
// It has nothing steeper: 0.4 from 15% on is an estimate.
double slope_k(int slope);
int soak_min(const std::string& soil);
constexpr int kMaxCycles = 6;               // the controller's start times per program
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
double loss_over(const Forecast& f, int64_t t, int seconds);   // averaged over a run, every 10 minutes
// Hours a run ending at `end` leaves the leaves wet before the sun dries them (0 if it ends after sunrise and
// before late afternoon). Long wet spells overnight invite fungus (brown patch in tall fescue).
double wet_hours(int64_t end, int64_t sunrise);
constexpr double kFreezeC = 1;     // no watering while it's this cold or colder (34 °F): ice on grass, walks and pipes
constexpr double kWetCost = 0.01;   // in the start-time score: one hour of wet leaves ~ 1% of the water

// Daily ET0 (inches) by Hargreaves, from the day's min and max temperature, for when the forecast has no ET0.
double hargreaves_in(double tmin_c, double tmax_c, double lat_deg, int day_of_year);
// Sunrise (unix seconds) on the UTC day containing `noonish`, or 0 in polar day/night.
int64_t sunrise_utc(double lat, double lon, int64_t noonish);

// Water used (inches of ET0) and rain (inches) between two times, from the hourly forecast.
struct Weather24 {
  double et0_in = 0, rain_in = 0;
  double et0_hour[24] = {};   // the ET0 by local hour, for zones in sun only part of the day
  double elev[24][4] = {};    // the sun's height (degrees) at each quarter of each local hour
  bool am[24][4] = {};        // before solar noon (the sun in the east)
  bool has_sun = false;
  double lat = 0, lon = 0;
  bool et_known = false;
};
Weather24 sum_weather(const Forecast& f, int64_t from, int64_t to, double lat, double lon = NAN);
// The sun's height above the horizon (degrees) at `t`, and whether it's still in the eastern half of the sky.
double sun_elevation(double lat, double lon, int64_t t, bool* morning = nullptr);
// The day's sun factor: with sun hours set, each hour's ET0 counts in full in sun and half in shade, so afternoon
// shade (the hottest hours) counts for more than morning shade; otherwise the sun preset's factor.
double sun_k(const SmartZone& z, const Weather24& w);

// Update one zone's deficit: crop water use minus rain that soaks in, minus water given (already net of wind).
void update_deficit(SmartZone& z, double et0_in, double rain_in, double given_in, int month = 0, double sun = -1);
double effective_rain(double rain_in);   // what soaks in: none under 0.1 in, then 80%

// The owner looked at the zone: "dry", "fine" or "soggy". z.deficit_in must be the model's estimate right now;
// `hours_since` is the time since it was last watered (-1: unknown) and `last_given_in` how much that gave.
// Nudges use_k / hold_k a capped step, corrects the balance, and says what it learned in plain words.
std::string learn(SmartZone& z, const std::string& looks, double hours_since, double last_given_in);
// One group is one lawn: copies plant, soil, fine-tune and new-lawn date from `from` to the other zones in its
// group. What's learned from looks stays each zone's own (a hot strip on drip dries unlike the open lawn).
void share_group(SmartConfig& c, int from);

struct ZonePlan {
  int zone = 0;
  double need_in = 0;            // what it'll be given (lands on the lawn)
  int seconds = 0;               // how long it runs in all, including what wind and evaporation will take
  int cycle_seconds = 0;         // per cycle (the controller's run time for this zone)
  double wind_mph = 0, loss = 0;
  std::string why;               // "0.46 in used of 0.90", "not yet: 0.21 of 0.90"
};

struct Plan {
  bool ok = false;               // false: couldn't plan (no forecast); leave the controller as it is
  bool water = false;            // something runs in the window
  bool deferred = false;         // due, but waiting a day for calmer weather
  int64_t start = 0;             // unix seconds of the planned start (when water)
  int start_min = -1;            // the same, minutes after local midnight
  std::vector<int> starts_min;   // every cycle's start (cycle and soak), the first being start_min
  double loss = 0;               // average share lost to wind at the chosen time
  int64_t sunrise = 0;
  std::vector<ZonePlan> zones;   // every managed zone, due or not
  std::string summary;           // one line for the log
  // The waterings expected after this one, from the forecast (unix seconds of each start): the program has their
  // days on too, so the controller already shows them; each evening's plan confirms or moves them.
  std::vector<int64_t> ahead;
};

// The day to plan for: local midnight of that day (unix seconds), whether watering is allowed that day, and the
// no-watering window from the rules (minutes after midnight, -1 = none).
struct PlanDay { int64_t midnight = 0; bool allowed = true; };

// Plan the next watering. `day1` is tomorrow; `day2` the day after (for waiting out the wind); `days_to_next`
// how many days after day1 until the next allowed day (for zones that can't wait that long).
Plan make_plan(const SmartConfig& c, const Forecast& f, double lat, double lon, PlanDay day1, PlanDay day2,
               int days_to_next, int no_from, int no_to);

// The plans for the days ahead, as far as the forecast reaches: each day's plan, then the zones carried through that
// day (what the plan gives, the day's use and rain) into the next. days[k] is the day of plans[k]; days has one more
// (each plan's day after); to_next[k] as make_plan's days_to_next. Stops at the first day it can't plan.
std::vector<Plan> plan_ahead(SmartConfig c, const Forecast& f, double lat, double lon, const std::vector<PlanDay>& days,
                             const std::vector<int>& to_next, int no_from, int no_to);

}  // namespace rb
