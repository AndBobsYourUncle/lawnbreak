// The module's own Wi-Fi (docs/api.md, "Wi-Fi"), where the platform runs it (the ESP32):
//   GET  /api/wifi        {"managed":true, ...the platform's status, "note"} (or "managed":false on the Pi)
//   GET  /api/wifi/scan   the networks it can see
//   PUT  /api/wifi        {"ssid","sealed"}: the password sealed to the module's key (core/seal.hpp), because the
//                         module's setup network is open. Owner only once claimed (a neighbour can't move it).
//   POST /api/wifi/done   the phone has seen how it went: take the setup network down (only once it has joined another)
//   POST /api/wifi/app    the app is setting it up: an iPhone's internet check is told all is well for the next minute,
//                         so the setup page doesn't open on top of the app
// The change happens on its own thread: the module tries the new network and keeps the old one if that fails,
// so the reply comes before the move (the phone asking may be about to lose it).
#include <chrono>
#include <thread>

#include "api.hpp"
#include "json.hpp"
#include "seal.hpp"

namespace rb {

namespace {
Response error(int code, const std::string& msg) {
  return {code, "application/json", "{\"ok\":false,\"error\":" + json::str(msg) + "}"};
}
int64_t now_ms() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count() + 1;
}
}  // namespace

bool Api::app_here() const { return app_here_ms_ && now_ms() - app_here_ms_ < 60000; }

// Any page asked for on the setup network, other than the module's own.
Response Api::portal(const std::vector<std::string>& p) {
  bool iphone = p.back() == "hotspot-detect.html" || (p.size() == 3 && p[0] == "library" && p[2] == "success.html");
  if (iphone) {   // answered at once: a wait here (for the app to say hello) may have kept the page from opening by itself
    if (app_here()) return {200, "text/html", "<HTML><HEAD><TITLE>Success</TITLE></HEAD><BODY>Success</BODY></HTML>"};   // word for word what iOS expects
  }
  // iOS wants something in the body too: with an empty redirect the page didn't open by itself (ESP-IDF's captive_portal
  // example says so as well)
  return {302, "text/html", "<html><head><title>Lawnbreak</title></head><body><a href=\"http://192.168.4.1/\">Set up your Lawnbreak module</a></body></html>", "http://192.168.4.1/"};
}

Response Api::wifi_route(const std::string& method, const std::vector<std::string>& p, const std::string& body, const std::string& who) {
  if (!wifi_.status) {
    if (method == "GET" && p.size() == 2) return {200, "application/json", "{\"managed\":false}"};
    return error(404, "this module's Wi-Fi is set up by its operating system");
  }
  if (method == "GET" && p.size() == 2) {
    std::string s = wifi_.status(), note;
    {
      std::lock_guard<std::mutex> g(mu_);
      note = wifi_note_;
    }
    if (s.size() < 2 || s.back() != '}') s = "{}";
    s.pop_back();
    return {200, "application/json", s + (s.size() > 1 ? "," : "") + "\"managed\":true,\"note\":" + json::str(note) + "}"};
  }
  if (method == "GET" && p.size() == 3 && p[2] == "scan") return {200, "application/json", "{\"networks\":" + wifi_.scan() + "}"};
  if (method == "PUT" && p.size() == 2) {
    std::string ssid, sealed, password;
    if (!json::get_string(body, "ssid", ssid) || ssid.empty() || ssid.size() > 32) return error(400, "body needs {\"ssid\", \"sealed\"}");
    if (json::get_string(body, "sealed", sealed)) {
      std::string priv, pub;
      {
        std::lock_guard<std::mutex> g(mu_);
        priv = box_priv_;
        pub = box_pub_;
      }
      if (!open_sealed(priv, pub, sealed, password)) return error(400, "the password didn't open: was it sealed to this module's key?");
    }
    if (password.size() > 63) return error(400, "a Wi-Fi password is 63 characters at most");
    {
      std::lock_guard<std::mutex> g(mu_);
      wifi_note_ = "Joining " + ssid + "...";
    }
    std::thread([this, ssid, password, who] {
      std::this_thread::sleep_for(std::chrono::milliseconds(800));   // let the reply reach the phone first
      std::string err;
      bool ok = wifi_.join(ssid, password, err);
      {
        std::lock_guard<std::mutex> g(mu_);
        wifi_note_ = ok ? "Joined " + ssid : "Couldn't join " + ssid + (err.empty() ? "" : ": " + err) + ". Still on the network it had.";
      }
      log(who, ok ? "Moved to the Wi-Fi network " + ssid : "Tried the Wi-Fi network " + ssid + " and couldn't join it");
    }).detach();
    return {200, "application/json", "{\"ok\":true,\"joining\":" + json::str(ssid) + ",\"local\":" + json::str(local_name_) + "}"};
  }
  if (method == "POST" && p.size() == 3 && p[2] == "app") {
    app_here_ms_ = now_ms();
    return {200, "application/json", "{\"ok\":true}"};
  }
  if (method == "POST" && p.size() == 3 && p[2] == "done") {
    if (wifi_.done) wifi_.done();
    return {200, "application/json", "{\"ok\":true}"};
  }
  return error(405, "GET /api/wifi, GET /api/wifi/scan, PUT /api/wifi, POST /api/wifi/done");
}

// POST /api/update (owner): the body is a firmware image (lawnbreak.bin from an ESP-IDF build).
Response Api::update_route(const std::string& method, const std::vector<std::string>& p, const std::string& body, const std::string& who) {
  if (!updater_) return error(404, "this module is updated another way (on the Pi: deploy/install.sh)");
  // the published release (core/api_release.cpp): what's installed, what's latest, and installing it
  if (method == "GET" && p.size() == 2) {
    Release r = latest_release();
    bool avail = update_available();
    std::lock_guard<std::mutex> g(mu_);
    return {200, "application/json",
            "{\"current\":" + json::str(version_) + ",\"latest\":" + json::str(r.version) + ",\"notes\":" + json::str(r.notes) +
                ",\"page\":" + json::str(r.page) + ",\"available\":" + (avail ? "true" : "false") +
                ",\"checked\":" + std::to_string(release_checked_) + ",\"error\":" + json::str(release_error_) +
                ",\"busy\":" + (update_busy_ ? "true" : "false") + "}"};
  }
  if (method == "POST" && p.size() == 3 && p[2] == "check") {
    std::string err;
    if (!check_release(err)) return error(502, err);
    return update_route("GET", {"api", "update"}, "", who);
  }
  if (method == "POST" && p.size() == 3 && p[2] == "install") {
    if (update_busy_) return error(409, "already updating");
    std::thread([this, who] {   // a minute or so: the reply goes now, the page follows GET /api/update
      std::string err;
      install_release(who, err);
    }).detach();
    return {202, "application/json", "{\"ok\":true,\"started\":true}"};
  }
  if (method != "POST" || p.size() != 2) return error(405, "POST /api/update with the firmware image as the body");
  if (body.size() < 1024) return error(400, "that's not a firmware image");
  std::string version, err;
  if (!updater_(body, version, err)) {
    log(who, "Tried to update the firmware: " + err);
    return error(400, err);
  }
  log(who, "Updated the firmware to " + version + " (restarting)");
  return {200, "application/json", "{\"ok\":true,\"version\":" + json::str(version) + ",\"restarting\":true}"};
}

}  // namespace rb
