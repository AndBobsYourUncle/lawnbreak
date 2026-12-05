// Keeping the controller's clock right (docs/api.md, Clock). The ESP-Me3 keeps its own time, which drifts and
// doesn't know about daylight saving; a wrong clock waters at the wrong hour. Every ten minutes the module compares
// the controller's time and date (read on every poll) with its own, and if they differ by 90 s or more it sets them
// (SetCurrentTime 0x11, SetCurrentDate 0x13), reads them back, and says so in the activity log. Not while watering,
// not around midnight, and not again within the hour.
#include <cstdio>
#include <ctime>

#include <cstdlib>

#include "api.hpp"
#include "json.hpp"
#include "tz.hpp"

namespace rb {

namespace {
Response error(int code, const std::string& msg) {
  return {code, "application/json", "{\"ok\":false,\"error\":" + json::str(msg) + "}"};
}
// The controller's "HH:MM:SS" and "YYYY-MM-DD" as local seconds since 1970; -1 if they don't parse.
int64_t controller_epoch(const std::string& t, const std::string& d) {
  std::tm tm{};
  if (sscanf(t.c_str(), "%d:%d:%d", &tm.tm_hour, &tm.tm_min, &tm.tm_sec) != 3) return -1;
  if (sscanf(d.c_str(), "%d-%d-%d", &tm.tm_year, &tm.tm_mon, &tm.tm_mday) != 3) return -1;
  tm.tm_year -= 1900;
  tm.tm_mon -= 1;
  tm.tm_isdst = -1;
  return int64_t(mktime(&tm));
}
// What the module's clock calls the zone right now ("PDT", "PST", "+0530")
std::string zone_now(int64_t now) {
  std::time_t tt = std::time_t(now);
  std::tm lt{};
  localtime_r(&tt, &lt);
  char z[16];
  strftime(z, sizeof z, "%Z", &lt);
  return z;
}
std::string drift_text(int64_t s) {
  int64_t a = s < 0 ? -s : s;
  std::string n = a < 90 ? std::to_string(a) + " s" : a < 5400 ? std::to_string((a + 30) / 60) + " min"
                         : a < 172800 ? std::to_string((a + 1800) / 3600) + " h" : std::to_string((a + 43200) / 86400) + " days";
  return n + (s > 0 ? " slow" : " fast");
}
}  // namespace

void Api::clock_tick() {
  int64_t now = clock_ ? clock_() : int64_t(time(nullptr));
  {
    std::lock_guard<std::mutex> g(mu_);
    if (!clock_sync_ || now - clock_checked_ < 600 || now - clock_set_ < 3600) return;
#ifdef ESP_PLATFORM
    // The ESP32 has no zone of its own: with none set its "local" time is UTC, and syncing would put the controller
    // hours out (the first module v0 did: 8 h ahead). Leave the clock alone until the owner's zone is set.
    if (tz_.empty()) return;
#endif
  }
  Status s = c_.status();
  if (!s.connected || s.time.empty() || s.date.empty()) return;   // not yet: look again next second, not in ten minutes
  {
    std::lock_guard<std::mutex> g(mu_);
    clock_checked_ = now;
  }
  if (!s.active.empty()) return;   // never mid-run
  int64_t theirs = controller_epoch(s.time, s.date);
  if (theirs < 0) return;
  int64_t drift = now - theirs;
  if (drift > -90 && drift < 90) return;
  std::time_t tt = std::time_t(now);
  std::tm lt{};
  localtime_r(&tt, &lt);
  int secs = lt.tm_hour * 3600 + lt.tm_min * 60 + lt.tm_sec;
  if (secs < 180 || secs > 86400 - 180) return;   // around midnight the date and time could disagree
  auto cmd = std::make_shared<Command>();
  cmd->type = CmdType::SetClock;
  cmd->a = secs;
  cmd->b = (lt.tm_year + 1900) * 10000 + (lt.tm_mon + 1) * 100 + lt.tm_mday;
  {
    std::lock_guard<std::mutex> g(mu_);
    clock_set_ = now;   // tried: not again within the hour, whatever happens
  }
  if (!c_.submit(cmd, 8000)) {
    log("Lawnbreak", "Couldn't set the controller's clock (" + drift_text(drift) + "): " + cmd->error);
    return;
  }
  char hm[16];
  strftime(hm, sizeof hm, "%H:%M", &lt);
  log("Lawnbreak", "Set the controller's clock to " + std::string(hm) + " (it was " + drift_text(drift) + ")");
}

// The module's local time follows the owner's zone (its POSIX rule, so daylight saving needs no zoneinfo), or,
// with none set, the device's own (the Pi's). Process-wide: called at start and when the zone changes.
void Api::apply_tz() {
  const char* rule = tz_.empty() ? nullptr : tz_rule(tz_);
  if (rule) setenv("TZ", rule, 1); else unsetenv("TZ");
  tzset();
}

// GET /api/clock: the setting, the zone and both clocks. PUT /api/clock {"sync": bool, "tz": "America/Los_Angeles"}
// (manager; either field). "tz": "" goes back to the device's own zone.
Response Api::clock_route(const std::string& method, const std::string& body) {
  if (method == "PUT") {
    bool on, has_sync = json::get_bool(body, "sync", on);
    std::string tz;
    bool has_tz = json::get_string(body, "tz", tz);
    if (!has_sync && !has_tz) return error(400, "body needs {\"sync\": true or false} and/or {\"tz\": \"America/Los_Angeles\"}");
    if (has_tz && !tz.empty() && !tz_rule(tz)) return error(400, "unknown time zone " + tz);
    {
      std::lock_guard<std::mutex> g(mu_);
      if (has_sync) clock_sync_ = on;
      if (has_tz) { tz_ = tz; apply_tz(); }
      clock_checked_ = clock_set_ = 0;   // check straight away
    }
    save_state();
  } else if (method != "GET") {
    return error(405, "use GET or PUT");
  }
  int64_t now = clock_ ? clock_() : int64_t(time(nullptr));
  Status s = c_.status();
  int64_t theirs = controller_epoch(s.time, s.date);
  std::lock_guard<std::mutex> g(mu_);
  return {200, "application/json",
          "{\"sync\":" + std::string(clock_sync_ ? "true" : "false") + ",\"tz\":" + json::str(tz_) + ",\"zone_now\":" + json::str(zone_now(now)) +
              ",\"controller\":" + json::str(s.date + " " + s.time) +
              ",\"drift_s\":" + (theirs < 0 ? std::string("null") : std::to_string(now - theirs)) +
              ",\"last_set\":" + std::to_string(clock_set_) + "}"};
}

}  // namespace rb
