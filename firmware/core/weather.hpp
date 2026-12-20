// Weather skip (docs/api.md): before the day's first scheduled watering, the module asks Open-Meteo
// (free, no account) for the weather at a rough location and decides whether to skip. Pure logic here;
// the fetch is injected (net/https_get on the Pi, a fixture in tests).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace rb {

struct WeatherConfig {
  bool enabled = false;
  double lat = 0, lon = 0;     // rounded to 2 decimals (about 1 km) before anything is sent
  double rain_mm = 6;          // skip at this much rain in the last 24 h, or forecast in the next 24 h
  double freeze_c = 2;         // skip if it will be this cold or colder in the next 6 h
  double wind_kmh = 0;         // skip if this windy in the next 3 h; 0 = don't check wind
  bool configured() const { return lat != 0 || lon != 0; }
};

struct Forecast {               // hourly, from Open-Meteo (past and future) or MET Norway (future only)
  std::vector<int64_t> t;       // unix seconds, start of each hour
  std::vector<double> rain_mm, temp_c, wind_kmh;
  std::vector<double> et0_mm;   // Open-Meteo only (FAO-56 reference evapotranspiration per hour); empty otherwise
  std::string source = "Open-Meteo";
};

struct WeatherDecision {
  bool ok = false;              // false: couldn't tell (no data); water as scheduled
  bool skip = false;
  std::string reason;           // "9 mm of rain in the last day", "down to -1 °C", "wind up to 35 km/h"
  double rain_past = 0, rain_next = 0, min_temp = 0, max_wind = 0;
  bool knows_past = false;      // MET Norway has no observations: rain that already fell is unknown
  std::string source;
};

std::string open_meteo_path(const WeatherConfig& c);   // path on api.open-meteo.com
bool parse_open_meteo(const std::string& body, Forecast& out);
// The fallback: api.met.no/weatherapi/locationforecast/2.0/compact. Its terms ask for an identifying User-Agent.
std::string met_no_path(const WeatherConfig& c);
bool parse_met_no(const std::string& body, Forecast& out);
WeatherDecision decide(const WeatherConfig& c, const Forecast& f, int64_t now);

}  // namespace rb
