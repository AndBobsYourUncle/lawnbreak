#include "weather.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "jsonv.hpp"

namespace rb {

std::string open_meteo_path(const WeatherConfig& c) {
  char b[256];
  snprintf(b, sizeof b,
           "/v1/forecast?latitude=%.2f&longitude=%.2f&hourly=precipitation,temperature_2m,wind_speed_10m,et0_fao_evapotranspiration"
           "&past_days=1&forecast_days=8&timeformat=unixtime&timezone=UTC",
           c.lat, c.lon);
  return b;
}

std::string met_no_path(const WeatherConfig& c) {
  char b[160];
  snprintf(b, sizeof b, "/weatherapi/locationforecast/2.0/compact?lat=%.2f&lon=%.2f", c.lat, c.lon);
  return b;
}

namespace {
// "2026-11-26T07:00:00Z" -> unix seconds
int64_t iso_utc(const std::string& s) {
  int y, mo, d, h, mi, se = 0;
  if (sscanf(s.c_str(), "%d-%d-%dT%d:%d:%d", &y, &mo, &d, &h, &mi, &se) < 5) return 0;
  // days from civil (Howard Hinnant), so no timezone games with mktime
  y -= mo <= 2;
  int64_t era = (y >= 0 ? y : y - 399) / 400;
  int64_t yoe = y - era * 400;
  int64_t doy = (153 * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  int64_t days = era * 146097 + doe - 719468;
  return days * 86400 + h * 3600 + mi * 60 + se;
}
}  // namespace

bool parse_met_no(const std::string& body, Forecast& out) {
  json::Value v;
  if (!json::parse(body, v)) return false;
  const json::Value* props = v.get("properties");
  const json::Value* ts = props ? props->get("timeseries") : nullptr;
  if (!ts || ts->type != json::Value::Array) return false;
  out = {};
  out.source = "MET Norway";
  for (const json::Value& e : ts->arr) {
    const json::Value* t = e.get("time");
    const json::Value* data = e.get("data");
    const json::Value* inst = data ? data->get("instant") : nullptr;
    const json::Value* det = inst ? inst->get("details") : nullptr;
    const json::Value* n1 = data ? data->get("next_1_hours") : nullptr;
    const json::Value* n1d = n1 ? n1->get("details") : nullptr;
    if (!t || !det || !n1d) continue;   // past 2 days or so, only 6-hourly steps: stop at the hourly part's end
    const json::Value* temp = det->get("air_temperature");
    const json::Value* wind = det->get("wind_speed");
    const json::Value* rain = n1d->get("precipitation_amount");
    out.t.push_back(iso_utc(t->str));
    out.temp_c.push_back(temp && temp->type == json::Value::Number ? temp->num : 99);
    out.wind_kmh.push_back(wind && wind->type == json::Value::Number ? wind->num * 3.6 : 0);   // m/s
    out.rain_mm.push_back(rain && rain->type == json::Value::Number ? rain->num : 0);
  }
  return !out.t.empty();
}

bool parse_open_meteo(const std::string& body, Forecast& out) {
  json::Value v;
  if (!json::parse(body, v)) return false;
  const json::Value* h = v.get("hourly");
  if (!h) return false;
  const json::Value *t = h->get("time"), *r = h->get("precipitation"), *tc = h->get("temperature_2m"), *w = h->get("wind_speed_10m");
  if (!t || !r || !tc || !w || t->type != json::Value::Array) return false;
  size_t n = t->arr.size();
  if (r->arr.size() != n || tc->arr.size() != n || w->arr.size() != n) return false;
  out = {};
  for (size_t i = 0; i < n; i++) {
    out.t.push_back(int64_t(t->arr[i].num));
    // a missing hour (null) counts as no rain, mild, calm: it never causes a skip by itself
    out.rain_mm.push_back(r->arr[i].type == json::Value::Number ? r->arr[i].num : 0);
    out.temp_c.push_back(tc->arr[i].type == json::Value::Number ? tc->arr[i].num : 99);
    out.wind_kmh.push_back(w->arr[i].type == json::Value::Number ? w->arr[i].num : 0);
  }
  const json::Value* et = h->get("et0_fao_evapotranspiration");   // optional: smart watering's water use
  if (et && et->type == json::Value::Array && et->arr.size() == n)
    for (size_t i = 0; i < n; i++) out.et0_mm.push_back(et->arr[i].type == json::Value::Number ? et->arr[i].num : 0);
  return n > 0;
}

WeatherDecision decide(const WeatherConfig& c, const Forecast& f, int64_t now) {
  WeatherDecision d;
  bool past = false, next = false;
  d.min_temp = 99;
  for (size_t i = 0; i < f.t.size(); i++) {
    int64_t h = f.t[i];
    if (h >= now - 24 * 3600 && h < now) d.rain_past += f.rain_mm[i];
    if (h >= now - 24 * 3600 && h <= now - 20 * 3600) past = true;   // the data reaches back most of a day
    if (h >= now - 3600 && h < now + 24 * 3600) { if (h >= now) d.rain_next += f.rain_mm[i]; next = true; }
    if (h >= now - 3600 && h < now + 6 * 3600) d.min_temp = std::min(d.min_temp, f.temp_c[i]);
    if (h >= now - 3600 && h < now + 3 * 3600) d.max_wind = std::max(d.max_wind, f.wind_kmh[i]);
  }
  if (!next) return d;   // the data doesn't cover now: can't tell
  d.ok = true;
  d.knows_past = past;
  d.source = f.source;
  char b[96];
  if (c.rain_mm > 0 && past && d.rain_past >= c.rain_mm) {
    snprintf(b, sizeof b, "%.0f mm of rain in the last day", d.rain_past);
    d.skip = true, d.reason = b;
  } else if (c.rain_mm > 0 && d.rain_next >= c.rain_mm) {
    snprintf(b, sizeof b, "%.0f mm of rain on the way", d.rain_next);
    d.skip = true, d.reason = b;
  } else if (d.min_temp <= c.freeze_c) {
    snprintf(b, sizeof b, "down to %.0f °C", d.min_temp);
    d.skip = true, d.reason = b;
  } else if (c.wind_kmh > 0 && d.max_wind >= c.wind_kmh) {
    snprintf(b, sizeof b, "wind up to %.0f km/h", d.max_wind);
    d.skip = true, d.reason = b;
  } else {
    if (past) snprintf(b, sizeof b, "%.0f mm of rain in the last day, %.0f mm forecast, low of %.0f °C", d.rain_past, d.rain_next, d.min_temp);
    else snprintf(b, sizeof b, "%.0f mm forecast, low of %.0f °C (rain already fallen unknown)", d.rain_next, d.min_temp);
    d.reason = b;
  }
  return d;
}

}  // namespace rb
