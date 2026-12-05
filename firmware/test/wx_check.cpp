// A one-off check of the real weather fetch on the Pi: build/wxcheck LAT LON (doesn't touch the module).
#include <cstdio>
#include <cstdlib>
#include <ctime>

#include "../core/weather.hpp"
#include "../net/https_get.hpp"

int main(int argc, char** argv) {
  rb::WeatherConfig c;
  c.lat = argc > 2 ? atof(argv[1]) : 51.51;
  c.lon = argc > 2 ? atof(argv[2]) : -0.13;
  for (int which = 0; which < 2; which++) {
    std::string body, err;
    rb::Forecast f;
    const char* host = which ? "api.met.no" : "api.open-meteo.com";
    std::string path = which ? rb::met_no_path(c) : rb::open_meteo_path(c);
    time_t t0 = time(nullptr);
    bool ok = rb::https_get(host, path, body, err) && (which ? rb::parse_met_no(body, f) : rb::parse_open_meteo(body, f));
    if (!ok) { printf("%s: failed after %lds: %s\n", host, long(time(nullptr) - t0), err.c_str()); continue; }
    rb::WeatherDecision d = rb::decide(c, f, time(nullptr));
    printf("%s: %zu hours, ok=%d skip=%d knows_past=%d: %s\n", host, f.t.size(), d.ok, d.skip, d.knows_past, d.reason.c_str());
  }
}
