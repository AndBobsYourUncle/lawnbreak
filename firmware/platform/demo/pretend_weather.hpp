// The demo's weather, made up on the spot in the shape Open-Meteo sends, so smart watering, feeding, mowing and the
// weather skip all have something to work with and nothing leaves the device. A dry inland place: hot summers, cool
// winters with a little frost and rain, calm mornings and breezy afternoons. Made from the date alone, so the same
// hour always has the same weather.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <string>

namespace pretend {
inline double chance(int64_t day, int salt) {   // 0 to 1, the same every time for a day
  uint64_t x = uint64_t(day) * 0x9E3779B97F4A7C15ull + uint64_t(salt) * 0xBF58476D1CE4E5B9ull;
  x ^= x >> 30; x *= 0xBF58476D1CE4E5B9ull; x ^= x >> 27; x *= 0x94D049BB133111EBull; x ^= x >> 31;
  return double(x % 100000) / 100000;
}
inline double season(int yday) { return std::cos(2 * 3.14159265 * (yday - 200) / 365.25); }   // 1 in mid July, -1 in January
inline double mean_c(int64_t day, int yday) { return 19 + 10 * season(yday) + 5 * (chance(day, 1) - 0.5); }
inline bool rainy(int64_t day, int yday) { return season(yday) < 0 && chance(day, 2) < 0.16; }

struct Hour { double rain_mm, temp_c, wind_kmh, et0_mm; };
inline Hour hour_at(int64_t t) {
  time_t tt = time_t(t);
  struct tm lt;
  localtime_r(&tt, &lt);   // its mornings are this device's mornings
  int64_t day = lt.tm_year * 366 + lt.tm_yday;
  double h = lt.tm_hour, s = season(lt.tm_yday);
  Hour o;
  bool wet = rainy(day, lt.tm_yday);
  o.rain_mm = wet && h >= 2 && h < 8 ? 1 + 2 * chance(day, 3) : 0;
  o.temp_c = mean_c(day, lt.tm_yday) + (wet ? 3 : 6 + season(lt.tm_yday)) * std::cos(2 * 3.14159265 * (h - 15) / 24);   // warmest at 3 pm
  o.wind_kmh = 4 + 3 * chance(day, 4) + (h > 9 ? (8 + 12 * chance(day, 5)) * std::max(0.0, std::sin(3.14159265 * (h - 9) / 13)) : 0);
  double half = 6 + 1.2 * s, sun = std::cos(3.14159265 / 2 * (h - 12.5) / half);   // light: about 9.6 hours in winter, 14.4 in summer
  o.et0_mm = std::fabs(h - 12.5) < half ? std::max(0.0, sun) * (wet ? 0.1 : 0.55 + 0.4 * s) : 0;
  return o;
}

inline std::string forecast(int64_t now) {
  int64_t from = now / 86400 * 86400 - 86400;
  std::string t, r, c, w, e;
  char b[32];
  for (int i = 0; i < 9 * 24; i++) {
    Hour h = hour_at(from + i * 3600);
    const char* sep = i ? "," : "";
    snprintf(b, sizeof b, "%s%lld", sep, (long long)(from + i * 3600)); t += b;
    snprintf(b, sizeof b, "%s%.1f", sep, h.rain_mm); r += b;
    snprintf(b, sizeof b, "%s%.1f", sep, h.temp_c); c += b;
    snprintf(b, sizeof b, "%s%.1f", sep, h.wind_kmh); w += b;
    snprintf(b, sizeof b, "%s%.2f", sep, h.et0_mm); e += b;
  }
  return "{\"hourly\":{\"time\":[" + t + "],\"precipitation\":[" + r + "],\"temperature_2m\":[" + c + "],\"wind_speed_10m\":[" + w +
         "],\"et0_fao_evapotranspiration\":[" + e + "]}}";
}

inline std::string year(int y) {
  std::string t, m, l;
  char b[32];
  static const int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  int yday = 0;
  for (int mo = 0; mo < 12; mo++)
    for (int d = 1; d <= days[mo]; d++, yday++) {
      int64_t day = (y - 1900) * 366 + yday;
      const char* sep = yday ? "," : "";
      snprintf(b, sizeof b, "%s\"%04d-%02d-%02d\"", sep, y, mo + 1, d); t += b;
      snprintf(b, sizeof b, "%s%.1f", sep, mean_c(day, yday)); m += b;
      snprintf(b, sizeof b, "%s%.1f", sep, mean_c(day, yday) - 8); l += b;
    }
  return "{\"daily\":{\"time\":[" + t + "],\"temperature_2m_mean\":[" + m + "],\"temperature_2m_min\":[" + l + "]}}";
}

// Stands in for the internet: the forecast and the past years' archive, and nothing else.
inline bool fetch(const std::string& host, const std::string& path, std::string& body, std::string& err) {
  if (host == "api.open-meteo.com") { body = forecast(time(nullptr)); return true; }
  size_t i = path.find("start_date=");
  if (host == "archive-api.open-meteo.com" && i != std::string::npos) { body = year(atoi(path.c_str() + i + 11)); return true; }
  err = "the demo doesn't use the internet";
  return false;
}
}  // namespace pretend
