// The watering schedule as a calendar (docs/home-assistant.md): worked out from the programs on the controller
// (days, start times, run order, pause, rain delay, the dial), plus what watered and what was skipped before,
// from the history. Served as iCalendar at /api/calendar.ics for Home Assistant's Remote Calendar, Apple or
// Google Calendar. Once the controller is claimed the feed needs its key: Basic auth (user "lawnbreak") or ?key=.
#include <algorithm>
#include <ctime>
#include <random>

#include "api.hpp"
#include "auth.hpp"
#include "crypto.hpp"
#include "json.hpp"

namespace rb {
namespace {
Response err(int code, const std::string& msg) { return {code, "application/json", "{\"ok\":false,\"error\":" + json::str(msg) + "}"}; }

std::string utc(int64_t t) {   // 20261128T143500Z
  time_t tt = time_t(t);
  struct tm g;
  gmtime_r(&tt, &g);
  char b[20];
  strftime(b, sizeof b, "%Y%m%dT%H%M%SZ", &g);
  return b;
}
std::string local_date(int64_t t) {   // 20261128
  time_t tt = time_t(t);
  struct tm l;
  localtime_r(&tt, &l);
  char b[12];
  strftime(b, sizeof b, "%Y%m%d", &l);
  return b;
}
std::string esc(const std::string& s) {   // iCalendar TEXT
  std::string o;
  for (char c : s) {
    if (c == '\\' || c == ';' || c == ',') { o += '\\'; o += c; }
    else if (c == '\n') o += "\\n";
    else if (c != '\r') o += c;
  }
  return o;
}
void line(std::string& out, const std::string& l) {   // fold at 75 octets, CRLF
  size_t i = 0;
  while (l.size() - i > 75) {
    size_t n = i == 0 ? 75 : 74;
    while (n > 1 && (uint8_t(l[i + n]) & 0xC0) == 0x80) n--;   // don't split a UTF-8 character
    out += (i ? " " : "") + l.substr(i, n) + "\r\n";
    i += n;
  }
  out += (i ? " " : "") + l.substr(i) + "\r\n";
}
}  // namespace

void Api::mqtt_event(const std::string& type, const std::string& fields_json) {
  std::lock_guard<std::mutex> g(mu_);
  if (esphome_.enabled) {
    esphome_events_.push_back({++esphome_seq_, type});
    while (esphome_events_.size() > 50) esphome_events_.pop_front();
  }
  if (!mqtt_.enabled) return;
  mqtt_events_.push_back("{\"event_type\":" + json::str(type) + (fields_json.empty() ? "" : "," + fields_json) + "}");
  while (mqtt_events_.size() > 50) mqtt_events_.pop_front();
}

std::vector<std::string> Api::take_mqtt_events() {
  std::lock_guard<std::mutex> g(mu_);
  std::vector<std::string> out(mqtt_events_.begin(), mqtt_events_.end());
  mqtt_events_.clear();
  return out;
}

std::vector<Api::Planned> Api::planned_runs(int64_t from, int days) {
  Status s = c_.status();
  std::vector<Planned> out;
  if (!s.connected || !s.dial_auto || s.programs.empty()) return out;   // dial on OFF: nothing will water
  time_t tt = time_t(from);
  struct tm today;
  localtime_r(&tt, &today);
  for (int d = 0; d < days; d++) {
    if (d < s.rain_delay_days) continue;   // the rain delay holds these days
    struct tm day = today;
    day.tm_mday += d;
    day.tm_hour = 0; day.tm_min = 0; day.tm_sec = 0; day.tm_isdst = -1;
    time_t midnight = mktime(&day);   // normalises the date too
    for (const Program& q : s.programs) {
      const Program p = as_planned(q, from);
      uint64_t secs = 0;
      std::vector<int> zones;
      for (int z = 0; z < kZoneSlots; z++) if (p.run_s[z]) { secs += p.run_s[z]; zones.push_back(z + 1); }
      if (zones.empty()) continue;
      bool runs = false;
      switch (p.mode) {
        case 0: runs = p.days[day.tm_wday]; break;
        case 1: runs = d >= p.days_left && (d - p.days_left) % std::max(p.cycle_days, 1) == 0; break;
        case 2: runs = day.tm_mday % 2 == 1 && day.tm_mday != 31; break;
        case 3: runs = day.tm_mday % 2 == 0; break;
      }
      if (!runs) continue;
      std::string title;
      {
        std::lock_guard<std::mutex> g(mu_);
        title = p.index >= 0 && p.index < 4 && !pnames_[p.index].empty() ? pnames_[p.index] : "Program " + std::string(1, char('A' + p.index));
      }
      for (int st : p.starts) {
        if (st >= kNoStart) continue;
        int64_t start = int64_t(midnight) + int64_t(st) * 60;
        // a run order's later starts are clock times like any other; a stacked one waits, which this doesn't model
        int64_t end = start + int64_t(secs * uint64_t(p.seasonal_pct) / 100);
        if (end <= from) continue;
        out.push_back({start, end, p.index, title, zones});
      }
    }
  }
  std::sort(out.begin(), out.end(), [](const Planned& a, const Planned& b) { return a.start < b.start; });
  return out;
}

std::string Api::calendar_ics(int64_t now) {
  std::string name = module_name();
  if (name.empty()) name = "Lawnbreak";
  std::string o;
  line(o, "BEGIN:VCALENDAR");
  line(o, "VERSION:2.0");
  line(o, "PRODID:-//Lawnbreak//Watering//EN");
  line(o, "CALSCALE:GREGORIAN");
  line(o, "X-WR-CALNAME:" + esc(name + " watering"));
  line(o, "X-PUBLISHED-TTL:PT1H");
  line(o, "REFRESH-INTERVAL;VALUE=DURATION:PT1H");
  std::string stamp = utc(now);
  auto zone_list = [&](const std::vector<int>& zs) {
    std::string t;
    for (int z : zs) t += (t.empty() ? "" : ", ") + zone_name(z);
    return t;
  };
  // ahead: what the programs will water in the next 14 days
  for (const Planned& p : planned_runs(now, 14)) {
    line(o, "BEGIN:VEVENT");
    line(o, "UID:" + id_ + "-" + std::string(1, char('A' + p.program)) + "-" + utc(p.start) + "@lawnbreak");
    line(o, "DTSTAMP:" + stamp);
    line(o, "DTSTART:" + utc(p.start));
    line(o, "DTEND:" + utc(std::max(p.end, p.start + 60)));
    line(o, "SUMMARY:" + esc("💧 " + p.title));
    line(o, "DESCRIPTION:" + esc("Scheduled on " + name + ": " + zone_list(p.zones) + "."));
    line(o, "CATEGORIES:Watering");
    line(o, "TRANSP:TRANSPARENT");
    line(o, "END:VEVENT");
  }
  // before: what actually watered, run by run, and weather skips (the last 14 days)
  std::vector<RunEntry> past;
  {
    std::lock_guard<std::mutex> g(mu_);
    for (const RunEntry& e : history_) if (e.t >= now - 14 * 86400) past.push_back(e);
  }
  for (size_t i = 0; i < past.size();) {
    const RunEntry& e = past[i];
    if (e.zone == 0) {   // a weather skip: an all-day note
      line(o, "BEGIN:VEVENT");
      line(o, "UID:" + id_ + "-skip-" + std::to_string(e.t) + "@lawnbreak");
      line(o, "DTSTAMP:" + stamp);
      line(o, "DTSTART;VALUE=DATE:" + local_date(e.t));
      line(o, "SUMMARY:" + esc("🌧 Watering skipped: " + e.who));
      line(o, "TRANSP:TRANSPARENT");
      line(o, "END:VEVENT");
      i++;
      continue;
    }
    size_t j = i;
    int64_t end = e.t + e.seconds;
    std::vector<int> zones{e.zone};
    while (j + 1 < past.size() && past[j + 1].zone != 0 && past[j + 1].t <= end + 120) {
      j++;
      end = past[j].t + past[j].seconds;
      zones.push_back(past[j].zone);
    }
    std::string what = e.program == "manual" ? "Manual watering" : "Program " + e.program;
    if (e.program.size() == 1) {
      std::lock_guard<std::mutex> g(mu_);
      int pi = e.program[0] - 'A';
      if (pi >= 0 && pi < 4 && !pnames_[pi].empty()) what = pnames_[pi];
    }
    std::string from = e.source == "schedule" ? "on schedule" : e.source == "app" ? (e.who.empty() ? "from the app" : "by " + e.who) : "at the controller";
    line(o, "BEGIN:VEVENT");
    line(o, "UID:" + id_ + "-ran-" + std::to_string(e.t) + "@lawnbreak");
    line(o, "DTSTAMP:" + stamp);
    line(o, "DTSTART:" + utc(e.t));
    line(o, "DTEND:" + utc(std::max(end, e.t + 60)));
    line(o, "SUMMARY:" + esc("✓ " + what));
    line(o, "DESCRIPTION:" + esc("Watered " + from + ": " + zone_list(zones) + "."));
    line(o, "CATEGORIES:Watering");
    line(o, "TRANSP:TRANSPARENT");
    line(o, "END:VEVENT");
    i = j + 1;
  }
  line(o, "END:VCALENDAR");
  return o;
}

// GET /api/calendar: the feed's address and key (anyone with access). POST /api/calendar/reset: a new key
// (manager). GET /api/calendar.ics: the feed, open while unclaimed; after that, the key.
Response Api::calendar_route(const std::string& method, const std::vector<std::string>& p, const std::string& path,
                             const std::map<std::string, std::string>& headers) {
  auto ensure = [&] {
    std::lock_guard<std::mutex> g(mu_);
    if (!cal_token_.empty()) return false;
    cal_token_ = to_hex(random_bytes(16));
    return true;
  };
  if (p[1] == "calendar.ics") {
    bool claimed;
    std::string key;
    {
      std::lock_guard<std::mutex> g(mu_);
      claimed = auth_.claimed();
      key = cal_token_;
    }
    if (claimed) {
      std::string given;
      size_t q = path.find("key=");
      if (q != std::string::npos) given = path.substr(q + 4, path.find('&', q) == std::string::npos ? std::string::npos : path.find('&', q) - q - 4);
      auto a = headers.find("authorization");
      if (given.empty() && a != headers.end() && a->second.compare(0, 6, "Basic ") == 0) {
        std::string raw;
        if (unbase64(a->second.substr(6), raw) && raw.find(':') != std::string::npos) given = raw.substr(raw.find(':') + 1);
      }
      if (key.empty() || given != key) return err(401, "this calendar needs its key: see Settings → Calendar in the Lawnbreak app");
    }
    int64_t now = clock_ ? clock_() : int64_t(time(nullptr));
    return {200, "text/calendar; charset=utf-8", calendar_ics(now)};
  }
  if (method == "GET" && p.size() == 2) {
    if (ensure()) save_state();
    std::lock_guard<std::mutex> g(mu_);
    return {200, "application/json", "{\"user\":\"lawnbreak\",\"key\":" + json::str(cal_token_) + ",\"path\":\"/api/calendar.ics\"}"};
  }
  if (method == "POST" && p.size() == 3 && p[2] == "reset") {
    {
      std::lock_guard<std::mutex> g(mu_);
      cal_token_ = to_hex(random_bytes(16));
    }
    save_state();
    std::lock_guard<std::mutex> g(mu_);
    return {200, "application/json", "{\"user\":\"lawnbreak\",\"key\":" + json::str(cal_token_) + ",\"path\":\"/api/calendar.ics\"}"};
  }
  return err(404, "not found");
}

}  // namespace rb
