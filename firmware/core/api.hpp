// The module's HTTP API, transport-agnostic: the server hands over (method, path, body) and sends back
// the Response. The web page and the iOS app are both clients of this; see docs/api.md.
#pragma once
#include <chrono>
#include <atomic>
#include <functional>
#include <map>
#include <set>
#include <mutex>
#include <string>

#include "auth.hpp"
#include "controller.hpp"
#include "weather.hpp"
#include "smart.hpp"
#include "feeding.hpp"
#include "mowing.hpp"
#include "alerts.hpp"
#include <deque>

namespace rb {
namespace json { struct Value; }

struct Response {
  int status = 200;
  std::string type = "application/json";
  std::string body;
  std::string location = {};   // a redirect (302)
};

class Api {
 public:
  // load()/save() persist module-side settings (module and zone names) as an opaque text blob.
  // `id` is this module's stable identity (survives address changes); clients key their fleet on it.
  Api(Controller& c, std::function<std::string()> load, std::function<void(const std::string&)> save,
      const char* web_page, std::string id);
  using Headers = std::map<std::string, std::string>;   // lowercase names
  // Checks who is asking (once the module is claimed), applies their role, logs changes, then serves.
  Response handle(const std::string& method, const std::string& path, const std::string& body, const Headers& headers = {});
  // 200 if these headers may open GET /api/events, otherwise the refusal to send.
  Response authorize_events(const std::string& path, const Headers& headers);
  std::string status_json();
  // Unix-seconds clock (tests set a fake one) and where the activity log lives (a file on the Pi).
  void set_clock(std::function<int64_t()> f) { clock_ = std::move(f); }
  void set_activity_store(std::function<std::string()> load, std::function<void(const std::string&)> append);
  // Watering history (docs/api.md): one line per zone run, kept beside the state file on the Pi.
  void set_history_store(std::function<std::string()> load, std::function<void(const std::string&)> append);
  // Valve box photos (core/api_valves.cpp), one small file each. Without a store, photos are refused.
  struct PhotoStore {
    std::function<std::string(int id)> load;                          // "" if there isn't one
    std::function<bool(int id, const std::string& image)> save;       // false: no room
    std::function<void(int id)> remove;
  };
  void set_photo_store(PhotoStore s) { photos_ = std::move(s); }
  static constexpr size_t kMaxPhoto = 40000;   // base64 in a tunnel frame, it stays under the relay's 64 KB
  // Looks at the live status and records zone runs as they start and finish. start_history() calls it once a
  // second on its own thread; tests call it directly.
  void history_tick();
  void start_history();
  // Weather skip: how to fetch (https_get on the Pi), and the check before the day's first watering.
  using Fetch = std::function<bool(const std::string& host, const std::string& path, std::string& body, std::string& err)>;
  void set_weather_fetch(Fetch f) { fetch_ = std::move(f); }
  // Where a smart run or preview got to, kept by the platform somewhere a restart doesn't clear; and, at boot,
  // why the module last restarted and the step it was on (shown as the smart trace until the next run).
  void set_crumb(std::function<void(const std::string&)> f) { crumb_ = std::move(f); }
  void set_trace(const std::string& t) { std::lock_guard<std::mutex> g(mu_); smart_trace_ = t; }

  // Wi-Fi, on platforms where the module runs it (the ESP32; on the Pi the operating system does). See api_wifi.cpp.
  struct WifiHooks {
    std::function<std::string()> status;   // JSON object: {"joined","ssid","ip","own","rssi"}
    std::function<std::string()> scan;     // JSON array: [{"ssid","rssi","secure"}]
    // Try `ssid`; keep the network it had if that fails. Slow (seconds): called on its own thread.
    std::function<bool(const std::string& ssid, const std::string& password, std::string& err)> join;
    std::function<void()> done;            // setup is over: take the module's own network down now, if it has joined another
  };
  void set_wifi(WifiHooks h) { wifi_ = std::move(h); }
  // While the module's own setup network is up: any page a phone asks for sends it to the web page, so joining it opens
  // the page by itself (iOS, Android and Windows check a known page and show the portal when it isn't what they expect).
  // A redirect, not the page: phones check several times over, and the page is 100 KB.
  // The app sets a module up itself, and iOS would open the page on top of it: so the app says it's there as soon as it
  // joins (POST /api/wifi/app), and an iPhone's check waits up to `hold_ms` for that before it's sent to the page.
  void set_captive(std::function<bool()> on, int hold_ms = 2500) { captive_ = std::move(on); captive_hold_ms_ = hold_ms; }
  // Updates over Wi-Fi, where the platform can (the ESP32: two app slots). Writes the image to the spare slot and
  // checks it; on success the platform restarts into it a moment later (and rolls back if it doesn't run cleanly).
  using Updater = std::function<bool(const std::string& image, std::string& version, std::string& err)>;
  void set_updater(Updater u) { updater_ = std::move(u); }
  // Taking on another module's backup (core/api_backup.cpp): stores the three files, then restarts a moment later.
  using Restorer = std::function<bool(const std::string& state, const std::string& history, const std::string& activity, std::string& err)>;
  void set_restorer(Restorer r) { restorer_ = std::move(r); }
  static constexpr size_t kMaxRestore = 1024 * 1024;
  // The id a module answers to: the one it took on with a backup, or its own.
  static std::string saved_id(const std::string& state, const std::string& own);
  void set_version(const std::string& v) { version_ = v; }
  // Updates from published releases (core/api_release.cpp, docs/releases.md): a small release file says the
  // latest version and where its image is; the module downloads it, checks its size and SHA-256, and installs it like an
  // uploaded one. `download` is a GET for big bodies (net/https_get's https_download).
  void set_download(Fetch download) { download_ = std::move(download); }
  struct Release {
    std::string version, host, path, sha256, notes, page;   // sha256 in hex
    size_t size = 0;
  };
  // Where the release file is (tests use their own).
  void set_release_source(const std::string& host, const std::string& path);
  bool check_release(std::string& err);                     // fetches the release file
  bool install_release(const std::string& who, std::string& err);   // downloads, checks, installs (then restarts)
  void start_release_checks();                              // a minute after starting, then every 6 hours
  Release latest_release();
  // Is release version a newer than b? Compares the dotted numbers before any "+commit" ("0.1.2+abc" > "0.1.1+def");
  // the same numbers are not newer, so a build from another commit is never offered as an update.
  static bool newer_version(const std::string& a, const std::string& b);
  bool update_available();
  bool update_busy() const { return update_busy_; }
  void weather_tick();
  void feeding_tick();             // learn the yard's year for feeding when it's wanted (core/api_feeding.cpp)
  void smart_tick();               // nightly: update the water balance, plan tomorrow, write the program (core/api_smart.cpp)
  /// The module's name on the home network ("pi-tap.local:8080"): what the app and page share instead of an IP
  /// address that the router may change.
  void set_local_name(const std::string& n) { local_name_ = n; }
  void clock_tick();                          // keeps the controller's clock right (core/api_clock.cpp)
  void start_weather();
  // Alerts: how to POST (https_post on the Pi), the per-second check for things worth telling, and the
  // background sender. alerts_tick() runs from start_history()'s thread; tests call it directly.
  using Post = std::function<bool(const std::string& host, const std::string& path, const std::string& json, int& status,
                                  std::string& reply, std::string& err)>;
  void set_alert_post(Post p) { post_ = std::move(p); }
  void alerts_tick();
  void start_alerts();
  // Home Assistant over MQTT (docs/home-assistant.md; core/api_mqtt.cpp). net/mqtt_client does the talking.
  struct MqttConfig {
    bool enabled = false;
    std::string host;
    int port = 1883;
    bool tls = false;
    std::string user, pass;
    std::string base = "lawnbreak";           // topics: <base>/<module id>/...
    std::string discovery = "homeassistant";  // Home Assistant's discovery prefix
    std::string role = "operator";            // what Home Assistant may do: viewer | operator | manager
    std::vector<int> zones;                   // empty = all
    int run_minutes = 10;                     // how long a valve opened from Home Assistant runs
  };
  MqttConfig mqtt_config();
  std::string mqtt_topic();                   // "<base>/<module id>"
  void set_mqtt_state(bool connected, const std::string& error);
  void on_mqtt_change(std::function<void()> f) { mqtt_changed_ = std::move(f); }
  std::vector<std::pair<std::string, std::string>> mqtt_discovery();   // (retained config topic, payload)
  std::string mqtt_state();                   // the retained state JSON every entity reads
  void mqtt_command(const std::string& topic, const std::string& payload);
  // Watering events for Home Assistant (started, finished, skipped): queued here, published by net/mqtt_client.
  std::vector<std::string> take_mqtt_events();
  // A valve command from Home Assistant just arrived: say "opening" / "closing" until the controller confirms
  // (a few seconds), so the toggle doesn't flick back meanwhile. Returns true if it was a valve command.
  bool mqtt_valve_pending(const std::string& topic, const std::string& payload);
  // The controller's status and programs have been read (after starting): what the module reports is real.
  // PUT /api/mqtt {"debug":true}: log each MQTT packet in and out to the journal (not saved; off at restart)
  bool mqtt_debug() { return mqtt_debug_; }
  std::atomic<bool> mqtt_debug_{false};
  bool controller_ready() { Status s = c_.status(); return s.connected && !s.programs.empty(); }

  // Home Assistant through the ESPHome native API (docs/home-assistant.md; core/api_esphome.cpp): Home Assistant finds
  // the module by itself and asks for its key. No broker. The same entities, access (role, zones, run length, shared
  // with MQTT's settings) and commands as MQTT; net/esphome_server does the talking.
  struct EsphomeConfig {
    bool enabled = true;
    std::string key;   // 32 random bytes, made on first start; Home Assistant asks for it (base64)
  };
  EsphomeConfig esphome_config();
  void set_esphome_clients(int n);
  void on_esphome_change(std::function<void()> f) { esphome_changed_ = std::move(f); }
  // ListEntities*Response messages (type, protobuf), then the current state of each (keyed by entity, for sending
  // only what changed), from what Home Assistant may see.
  std::vector<std::pair<uint16_t, std::string>> esphome_list();
  std::map<uint32_t, std::pair<uint16_t, std::string>> esphome_states();
  // A *CommandRequest from Home Assistant. For a valve, `pending` runs once it reads "opening", before the controller is asked.
  void esphome_command(uint16_t type, const std::string& pb, const std::function<void()>& pending = {});
  // Watering events (started, finished, skipped) after `seq`; moves `seq` on. Each connection keeps its own.
  std::vector<std::string> esphome_events(uint64_t& seq);
  std::string friendly_name();                // the owner's name for the controller, or "Lawnbreak"
  const std::string& version() const { return version_; }

  // The schedule, worked out from the programs (core/api_calendar.cpp): what will water in the next `days` days.
  struct Planned {
    int64_t start = 0, end = 0;   // unix seconds
    int program = 0;              // 0 = A
    std::string title;            // "Back lawn" or "Program A"
    std::vector<int> zones;
  };
  std::vector<Planned> planned_runs(int64_t from, int days);
  std::string calendar_ics(int64_t now);   // the feed: planned waterings ahead, what watered (and skips) before
  int send_alerts();   // sends what's queued now; returns how many went (the sender thread calls it)

  // Remote access (docs/relay.md): the module's static tunnel key, and the relay it dials out to.
  const std::string& box_priv() const { return box_priv_; }
  const std::string& box_pub() const { return box_pub_; }
  std::string relay_url();
  std::string relay_token();
  void set_relay_state(bool connected, const std::string& error);
  void on_relay_change(std::function<void()> f) { relay_changed_ = std::move(f); }

 private:
  Response serve(const std::string& method, const std::string& path, const std::string& body);   // no access checks
  Response access_route(const std::string& method, const std::vector<std::string>& p, const std::string& body, const Grant* who);
  void log(const std::string& who, const std::string& what);
  std::string describe(const std::string& method, const std::vector<std::string>& p, const std::string& body);
  void watch_claim();
  Response command(CmdType t, int a, int b);
  std::string programs_json();
 public:
  // Brings the later programs in the run order in line with the first; returns false if it couldn't.
  bool reconcile_order();
  // Runs reconcile_order() whenever the module re-reads the programs (every minute, and after writes),
  // so front-panel edits to the first program carry through. For a long-lived Api (main, the sim).
  void start_order_keeper();
 private:
  Response put_program(int index, const std::string& body);
  std::string zone_name(int z);
  std::string module_name();
  void save_state();
  std::string info_json();
  std::string features_json();

  Controller& c_;
  std::function<void(const std::string&)> save_;
  const char* web_;
  std::mutex mu_;
  std::map<int, std::string> names_;
  std::set<int> hidden_;                // zones the owner doesn't use: the apps leave them out (the controller still has them)
  std::map<int, std::string> kinds_;   // what a zone waters: "lawn", "beds", "drip"… or the owner's own ("Veggie patch"); Keep dry's "the lawn"
  struct ZoneNote { int64_t at = 0; std::string text; };   // "leak at the head", from a walk test or by hand
  std::map<int, ZoneNote> notes_;
  std::string id_;
  std::string name_;   // the owner's name for this controller, e.g. "Front yard"
  // Fleet metadata per program (A-D), kept on the module so every phone sees it:
  // tag = what the program waters ("Lawn"); applied = the schedule the fleet last wrote, so a client
  // can tell a program that still follows its fleet schedule from one changed locally.
  std::string tags_[4], applied_[4];
  std::string pnames_[4];   // the owner's name for each program ("Back lawn"); the controller only has A-D
  // A paused program (docs/api.md): its start times are kept here and cleared on the controller, so it
  // doesn't run until resumed. Rain Bird has no pause; without this you delete the times and try to remember them.
  struct Pause { bool on = false; std::vector<int> starts; int64_t since = 0; std::string note; };
  Pause pauses_[4];
  // Run order (docs/api.md): programs run back to back from the first one's start times. The module
  // works out the later programs' start times (and copies the first one's days) and writes them to the
  // controller, so the controller still runs it all on its own.
  std::vector<int> order_;
  int own_days_ = 0;   // bit i: program i is in the order but keeps its own days (only its start time is set)
  std::string order_problem_;
  std::mutex reconcile_mu_;
  Response put_order(const std::string& body);
  Response pause_program(int index, const std::string& body);
  Response resume_program(int index, const std::string& body);
  bool write_starts(int index, const std::vector<int>& starts, std::string& err);
  Auth auth_;
  std::string box_priv_, box_pub_, relay_url_, relay_token_, relay_error_;
  // the relay address relay_token_ was made for. The token outlives turning remote access off (relay_url_ ""), so
  // turning it back on with the same relay reuses it: a relay accepts only the first token a module id shows it.
  std::string relay_token_url_;
  // the relay remote access was on before it was turned off, so the app can offer to turn it back on ("" after an
  // ownership reset: a new owner shouldn't be offered the last owner's relay)
  std::string relay_last_;
  bool relay_connected_ = false;
  std::function<void()> relay_changed_;
  Response relay_route(const std::string& method, const std::string& body);
  std::deque<Activity> activity_;
  std::function<void(const std::string&)> activity_append_;
  struct RunEntry {
    int64_t t = 0;          // when it started (unix seconds)
    int seconds = 0;        // how long it actually ran
    int zone = 0;
    std::string program;    // "manual" or "A"-"D"
    std::string source;     // "schedule", "app", "controller" (started at the controller itself)
    std::string who;        // for "app": the person's name
  };
  std::deque<RunEntry> history_;
  std::function<void(const std::string&)> history_append_;
  RunEntry open_run_;       // the zone running now (zone 0 = none)
  bool in_run_ = false;     // a run (one or more zones back to back) is going
  std::string run_source_, run_who_;
  int64_t last_cmd_t_ = 0;  // the last run started through the API, and by whom
  std::string last_cmd_who_;
  std::map<int, double> flow_lpm_;   // litres per minute per zone, for water use (0/absent = unknown)
  std::string history_json(int days);
  MqttConfig mqtt_;
  bool mqtt_connected_ = false;
  std::string mqtt_error_;
  std::function<void()> mqtt_changed_;
  Response mqtt_route(const std::string& method, const std::string& body);
  // The web page's login (core/api_web.cpp): a password for a "Web page" member of the access list, and sessions.
  std::string web_pw_;                          // salt hex \t iterations \t PBKDF2-SHA256 hex ("" = none)
  std::map<std::string, int64_t> web_sessions_; // sha256(token) hex -> expiry
  int web_fails_ = 0;
  int64_t web_locked_until_ = 0;
  int64_t web_login_logged_ = 0;
  std::string local_name_;
  std::string tz_;                            // the owner's time zone by name; "" = the device's own (the Pi's)
  void apply_tz();
  bool clock_sync_ = true;                    // keep the controller's clock right (PUT /api/clock)
  int64_t clock_checked_ = 0, clock_set_ = 0;
  Response clock_route(const std::string& method, const std::string& body);
  // Keep dry (core/api_dry.cpp): times when some or all of the lawn must stay dry (a party), with hours before
  // for the grass to dry and maybe some after. The module skips scheduled watering of those zones as it starts.
  struct DryEvent {
    std::string id, label;
    int64_t start = 0, end = 0;   // the event itself, unix seconds
    int before_s = 8 * 3600, after_s = 0;
    std::vector<int> zones;       // empty: every zone
    int64_t from() const { return start - before_s; }
    int64_t until() const { return end + after_s; }
    bool covers(int zone) const;
    bool active(int64_t now) const { return now >= from() && now < until(); }
  };
  std::vector<DryEvent> dry_;
  int64_t dry_acted_ = 0;         // the last skip (so one start isn't skipped twice while the controller catches up)
  int dry_acted_zone_ = 0;
 public:
  void dry_tick();                // every second: skip scheduled watering of protected zones (core/api_dry.cpp)
 private:
  Response dry_route(const std::string& method, const std::vector<std::string>& p, const std::string& body);
  Response wifi_route(const std::string& method, const std::vector<std::string>& p, const std::string& body, const std::string& who);
  Response debug_route(const std::string& method, const std::vector<std::string>& p, const std::string& body, const std::string& who);
  std::string debug_backup(bool uart);   // core/api_debug.cpp
  std::mutex debug_mu_;
  std::string debug_backup_;
  WifiHooks wifi_;
  std::function<bool()> captive_;
  int captive_hold_ms_ = 0;
  std::atomic<int64_t> app_here_ms_{0};   // when the app last said it's setting this module up
  bool app_here() const;
  Response portal(const std::vector<std::string>& p);
  Updater updater_;
  std::string version_;
  Fetch download_;
  Release latest_;
  int64_t release_checked_ = 0;
  std::string release_error_, release_host_, release_path_;
  std::atomic<bool> update_busy_{false};
  Response update_route(const std::string& method, const std::vector<std::string>& p, const std::string& body, const std::string& who);
  std::string wifi_note_;   // how the last change went: "Joined Home", "Couldn't join Home: wrong password?"
  std::string dry_json(const DryEvent& e, int64_t now);
  std::string dry_status(int64_t now);   // for /api/status: the event keeping things dry right now, or ""   // the activity log gets one "Logged in" per 12 hours, not one per login
  Response web_route(const std::string& method, const std::vector<std::string>& p, const std::string& body, const Grant* who,
                     const std::map<std::string, std::string>& headers);
  const Grant* web_session(const std::string& path, const std::map<std::string, std::string>& headers, int64_t now);   // mu_ held
  const Grant* api_key(const std::string& path, const std::map<std::string, std::string>& headers, int64_t now);       // mu_ held
  void set_web_password(const std::string& stretched, int64_t now);   // mu_ held: password + the Web page member, sessions cleared
  std::deque<std::string> mqtt_events_;
  EsphomeConfig esphome_;
  int esphome_clients_ = 0;
  std::function<void()> esphome_changed_;
  std::deque<std::pair<uint64_t, std::string>> esphome_events_;   // (sequence, event type)
  uint64_t esphome_seq_ = 0;
  Response esphome_route(const std::string& method, const std::string& body);
  std::map<int, std::pair<bool, int64_t>> valve_pending_;   // zone -> (opening?, since)
  void mqtt_event(const std::string& type, const std::string& fields_json);   // fields: "\"zone\":3,..." (no braces)
  std::string cal_token_;
  double water_total_l_ = 0;   // litres ever measured by flow rate x run time: Home Assistant's water meter                    // the calendar's key: the password for Home Assistant, or ?key= in a link
  Response calendar_route(const std::string& method, const std::vector<std::string>& p, const std::string& path,
                          const std::map<std::string, std::string>& headers);
  // ---- alerts
  std::vector<AlertDest> dests_;
  Post post_;
  struct Pending { std::string dest; AlertMsg msg; int64_t at; int tries = 0; };
  std::deque<Pending> outbox_;
  std::deque<std::pair<int64_t, AlertMsg>> recent_alerts_;   // the last few, for the app's Alerts screen
  int64_t dial_off_since_ = 0, unreachable_since_ = 0;
  bool dial_alerted_ = false, unreachable_alerted_ = false;
  int missed_checked_day_ = 0, missed_checked_start_ = -1;
  int64_t last_run_start_ = 0;
  void alert(const std::string& kind, const std::string& title, const std::string& body, int64_t ends = 0,
             const std::map<std::string, std::string>& extra = {});   // a visible notification
  void tick_card(const Status& s, bool running, bool skipped = false);                                         // a silent card update
  void enqueue(const AlertMsg& m);
  Response alerts_route(const std::string& method, const std::vector<std::string>& p, const std::string& body, const std::string& who_id);
  std::string run_source(const std::string& prog, int64_t started, const Status& s);
  // Local watering rules (docs/api.md): kept here so every phone sees them; the app checks programs against them.
  struct Rules {
    std::string label;          // "Hillsboro summer rules"
    std::string days = "any";   // any | weekdays | odd | even
    int weekdays = 0;           // bit 0 = Sunday, for "weekdays"
    int no_from = -1, no_to = -1;   // no watering between these (minutes after midnight); -1 = no window
  };
  Rules rules_;
  std::string rules_json();
  Response rules_route(const std::string& method, const std::string& body);
  WeatherConfig weather_;
  SmartConfig smart_;               // shared: check-ins, cooling and every zone's ground (zones' `on` and group unused here)
  // Smart watering is a setting on a program: on, its start window, and the lawns (groups) it waters. A group is
  // in one smart program at most.
  struct SmartProg { bool on = false; int win_from = 3 * 60, win_to = 9 * 60; std::vector<std::string> groups; };
  SmartProg sprogs_[4];
  std::map<int, std::string> groups_;   // zone -> the lawn or bed it's part of ("Back lawn"), a zone setting
  SmartConfig smart_view(int prog) const;   // with mu_ held: what the planner sees for program `prog` (-1: all of them)
  bool smart_on() const;                    // with mu_ held: any smart program on
  void set_group(int zone, const std::string& group);
  void group_kinds();   // with mu_ held: a zone in a group with no kind takes the group's (what it waters, for Keep dry)   // with mu_ held: joins it, taking the group's ground settings
  std::string sprog_json(int index) const;  // with mu_ held
  Response put_program_smart(int index, const std::string& body);   // PUT /api/programs/{A-D}/meta {"smart": {...}}
  // Nothing due: the controller would blink its alarm ("NO WATER DAYS") at a program with no day on, so one day well
  // ahead stays on, moved along before it comes. `day` is that weekday, or -1; `at` is the plan that kept it.
  struct Standby { int day = -1; int64_t at = 0; };
  Standby standby_[4];
  Program as_planned(Program p, int64_t now);   // the program without a standby day: what's really going to water
  Plan smart_plans_[4];
  int64_t smart_plan_at_ = 0;
  int64_t smart_from_ = 0;          // the water balance is up to date to here
  int smart_day_ = 0;               // yyyymmdd of the last nightly run
  // The extras the module runs itself (smart.hpp): what's done today, and the zones waiting their turn
  int smart_cool_day_ = 0;          // yyyymmdd the afternoon cooling was decided
  int smart_new_slot_ = 0;          // yyyymmdd * 10 + the new-lawn slot last decided
  std::vector<std::pair<int, int>> extra_queue_;   // {zone, minutes}, one at a time when the controller is idle
  Forecast fc_;                     // the last forecast fetched, and when (the extras reuse it for 6 hours)
  int64_t fc_at_ = 0;
  void smart_extras_tick(int64_t now, const struct tm& lt);
  int64_t smart_try_ = 0;
  std::string smart_error_;
  std::function<void(const std::string&)> crumb_;
  std::string smart_trace_;   // the last run or preview: each step and the ms it took (finding slow steps on a module)
  std::map<int, double> smart_use_;      // each zone's forecast water use for the day being planned (for check-ins)
  std::map<int, int64_t> smart_asked_;   // when each zone was last asked how it looks
  struct SmartAsk { int zone = 0; int64_t at = 0; std::string reason; };
  SmartAsk smart_ask_;                   // the question waiting for an answer (zone 0: none)
  int smart_ask_day_ = 0;
  void smart_ask_tick(int64_t now);
  bool fetch_forecast(Forecast& f, std::string& err);
  bool run_smart(int64_t now, bool write, std::vector<std::pair<int, Plan>>& plans, std::string& err);
  // Bring every managed zone's balance in `c` up to `now` from the forecast and the run history; false if the
  // forecast doesn't cover the stretch.
  bool smart_advance(int64_t now, const Forecast& f, SmartConfig& c, int64_t from);
  Response smart_report(const std::string& body);
  std::string smart_json(const std::vector<std::pair<int, Plan>>* preview = nullptr, int64_t preview_at = 0);
  std::string smart_line();         // for save_state
  void smart_load(const std::string& line);
  // Feeding (core/api_feeding.cpp)
  Climate climate_;
  bool climate_want_ = false;      // something asked for feeding: learn the yard's year
  int64_t climate_try_ = 0;
  std::string climate_error_;
  std::map<std::string, FeedSettings> feed_;     // by zone group
  std::map<std::string, std::vector<Fed>> fed_;  // feedings log, by zone group
  bool group_ground(const std::string& group, std::string& plant, std::string& soil) const;
  std::set<std::string> group_names() const;
  std::string feeding_json();
  Response feeding_route(const std::string& method, const std::vector<std::string>& p, const std::string& body);
  std::string feeding_line();
  void feeding_load(const std::string& line);
  // Mowing (core/api_mowing.cpp)
  std::map<std::string, MowSettings> mow_;           // by zone group
  std::map<std::string, std::vector<Mowed>> mowed_;  // mowing log, oldest first
  bool group_watered(const std::string& group) const;
  std::string mowing_json();
  Response mowing_route(const std::string& method, const std::vector<std::string>& p, const std::string& body);
  std::string mowing_line();
  void mowing_load(const std::string& line);
  // Valve boxes (core/api_valves.cpp)
  struct ValveBox { int id = 0; std::vector<int> zones; bool placed = false; double lat = 0, lon = 0, accuracy_m = 0; int64_t at = 0; int64_t photo = 0; std::string note, source, point; };   // photo: when it was taken (0: none); source: phone, map or survey; point: its id in the survey
  std::vector<ValveBox> valves_;
  ValveBox spot_;   // the controller's own place (placed: it has one; no zones, id or photo)
  Response backup_route(const std::string& method, const std::vector<std::string>& p, const std::string& body, const Grant* who);
  std::string state_blob();
  Restorer restorer_;
  std::mutex store_mu_;            // held while settings and logs are written
  bool restored_ = false;          // a backup is in place: nothing else is written until the restart
  bool adopted_ = false;           // id_ came with a backup
  std::string valves_json(const std::vector<int>& only);
  Response valves_route(const std::string& method, const std::vector<std::string>& p, const std::string& body, const std::vector<int>& only);
  static std::string read_place(const json::Value& v, ValveBox& b);
  Response controller_place(const std::string& method, const std::string& body, const std::vector<int>& only);
  void place_load(const std::string& line);
  std::string valves_line();
  void valves_load(const std::string& line);
  Response valve_photo(const std::string& method, int id, const std::string& body, const std::vector<int>& only);
  PhotoStore photos_;
  Response smart_route(const std::string& method, const std::vector<std::string>& p, const std::string& body);
  Fetch fetch_;
  WeatherDecision last_wx_;
  int64_t last_wx_at_ = 0;
  std::string last_wx_error_, last_wx_action_;
  int last_wx_day_ = 0;            // yyyymmdd of the last daily check
  int64_t last_wx_try_ = 0;         // when a failed check last tried (retries every 5 minutes)
  bool check_weather(WeatherDecision& d, std::string& err);
  std::string weather_json();
  Response weather_route(const std::string& method, const std::vector<std::string>& p, const std::string& body);
  int first_start_today(int64_t now, int& day);
  std::function<int64_t()> clock_;
  // stage 0: wait OFF, 1: wait AUTO. A first claim needs one OFF->AUTO turn; an ownership reset (the
  // owner lost their phone) needs three, and then replaces every grant and invite with the new owner.
  struct Claim {
    std::string key, name;
    int64_t deadline = 0;     // claim_time(), not the time of day: a new module hears that partway through
    int stage = 0, need = 1, done = 0;
    bool reset = false;
    int web = 0;              // 0: a phone claiming; 1: the web page claiming with a password; 2: resetting the web password
    std::string web_pw;       // the new password, already salted and stretched (salt \t iterations \t hash)
  };
  Claim claim_;
  static int64_t claim_time() {   // seconds that only ever count up; never 0
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now().time_since_epoch()).count() + 1;
  }
  std::string claim_result_;   // "", "claimed", "expired"
  Response put_program_meta(int index, const std::string& body);
};

}  // namespace rb
