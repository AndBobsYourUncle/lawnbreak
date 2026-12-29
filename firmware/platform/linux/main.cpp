// rbmod: the Rain Bird module, running on a Pi with the tap HAT.
//   rbmod [--port 8080] [--state ~/.rbmod/state.txt] [--verbose]
// Opens and keeps the controller session, polls like the LNK2, and serves the HTTP API + web page.
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <sys/stat.h>
#include <unistd.h>

#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>

#include "../../core/api.hpp"
#include "../../net/https_get.hpp"
#include "../../net/mqtt_client.hpp"
#include "../../net/relay_client.hpp"
#include "../../core/controller.hpp"
#include "../../net/http_server.hpp"
#include "link_linux.hpp"

extern const char* kWebPage;

namespace {


std::string read_file(const std::string& p) {
  std::ifstream f(p);
  std::stringstream s;
  s << f.rdbuf();
  return s.str();
}

void write_file(const std::string& p, const std::string& data) {
  std::string tmp = p + ".tmp";
  {
    std::ofstream f(tmp, std::ios::trunc);
    f << data;
  }
  rename(tmp.c_str(), p.c_str());
}

}  // namespace

int main(int argc, char** argv) {
  int port = 8080;
  const char* home = getenv("HOME");
  std::string state = std::string(home ? home : ".") + "/.rbmod/state.txt";
  bool verbose = false;
  for (int i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "--port") && i + 1 < argc) port = atoi(argv[++i]);
    else if (!strcmp(argv[i], "--state") && i + 1 < argc) state = argv[++i];
    else if (!strcmp(argv[i], "--verbose")) verbose = true;
    else { fprintf(stderr, "usage: %s [--port N] [--state FILE] [--verbose]\n", argv[0]); return 2; }
  }
  mkdir(state.substr(0, state.rfind('/')).c_str(), 0755);

  static rb::LinuxLink link;
  link.verbose = verbose;
  std::string err;
  if (!link.open_all(err)) {
    fprintf(stderr, "rbmod: %s\n", err.c_str());
    return 1;
  }
  signal(SIGPIPE, SIG_IGN);
  // Handle SIGTERM/SIGINT on one thread (blocked everywhere else), so a stop or deploy ends the session
  // between messages instead of cutting a frame in half: the controller once went deaf after a day of
  // abrupt restarts (2026-11-25).
  static sigset_t stop_signals;
  sigemptyset(&stop_signals);
  sigaddset(&stop_signals, SIGTERM);
  sigaddset(&stop_signals, SIGINT);
  pthread_sigmask(SIG_BLOCK, &stop_signals, nullptr);   // inherited by every thread started below

  static rb::Controller ctl(link);
  static std::atomic<bool> session_done{false};
  std::thread([] {
    int sig = 0;
    sigwait(&stop_signals, &sig);
    link.log("rbmod: stopping; finishing the current exchange");
    ctl.stop();
    for (int i = 0; i < 40 && !session_done; i++) usleep(50 * 1000);   // up to 2 s
    link.release();   // leave the line quiet, as an unplugged module would
    _exit(0);
  }).detach();
  std::thread session([] {
    // Manchester is bit-banged with busy waits: keep this thread on the last core.
    cpu_set_t cs;
    CPU_ZERO(&cs);
    CPU_SET(3, &cs);
    pthread_setaffinity_np(pthread_self(), sizeof cs, &cs);
    ctl.run();
    session_done = true;
  });

  // Stable identity: derived from the OS install's machine-id (the ESP32 will use its eFuse MAC).
  std::string mid = read_file("/etc/machine-id");
  std::string id = "lb-";
  for (char ch : mid)
    if (isxdigit((unsigned char)ch) && id.size() < 15) id += char(tolower(ch));
  static rb::Api api(ctl, [&] { return read_file(state); }, [&](const std::string& s) { write_file(state, s); }, kWebPage, id);
  // Who did what, kept beside the state file (the API keeps the last 200 in memory)
  static std::string activity_file = state.substr(0, state.rfind('/')) + "/activity.log";
  api.set_activity_store([] { return read_file(activity_file); }, [](const std::string& line) {
    std::ofstream f(activity_file, std::ios::app);
    f << line;
  });
  static std::string photo_base = state.substr(0, state.rfind('/')) + "/valve";   // valve box photos: valve3.jpg
  auto photo_file = [](int n) { return photo_base + std::to_string(n) + ".jpg"; };
  rb::Api::PhotoStore ps;
  ps.load = [photo_file](int n) { return read_file(photo_file(n)); };
  ps.save = [photo_file](int n, const std::string& image) {
    std::string p = photo_file(n), tmp = p + ".tmp";
    std::ofstream f(tmp, std::ios::trunc | std::ios::binary);
    f << image;
    f.close();
    return bool(f) && rename(tmp.c_str(), p.c_str()) == 0;
  };
  ps.remove = [photo_file](int n) { remove(photo_file(n).c_str()); };
  api.set_photo_store(ps);
  // remote access: dial out to the owner's relay, if one is set (docs/relay.md)
  static rb::RelayClient relay(api, id, [] { return ctl.status().version; });
  api.on_relay_change([] { relay.restart(); });
  api.start_order_keeper();
  static std::string history_file = state.substr(0, state.rfind('/')) + "/history.log";
  api.set_history_store([] { return read_file(history_file); }, [](const std::string& line) {
    std::ofstream f(history_file, std::ios::app);
    f << line;
  });
  api.start_history();
  api.set_weather_fetch(rb::https_get);
  api.start_weather();
  api.set_alert_post(rb::https_post);
  api.start_alerts();
  // Home Assistant: the owner's MQTT broker, if set (docs/home-assistant.md)
  static rb::MqttClient mqtt(api, id, [] { return ctl.status().version; });
  api.on_mqtt_change([] { mqtt.restart(); });
  mqtt.start();
  relay.start();
  rb::HttpServer::Handlers h;
  h.request = [](const std::string& m, const std::string& p, const std::string& b, const std::map<std::string, std::string>& hd) {
    return api.handle(m, p, b, hd);
  };
  h.authorize_events = [](const std::string& p, const std::map<std::string, std::string>& hd) { return api.authorize_events(p, hd); };
  h.snapshot = [] { return api.status_json(); };
  h.wait_change = [](uint64_t seen, int ms) { return ctl.wait_change(seen, ms); };
  {   // avahi publishes <hostname>.local: a name that survives the router handing out a new address
    char hn[256] = {0};
    if (gethostname(hn, sizeof hn - 1) == 0 && hn[0]) api.set_local_name(std::string(hn) + ".local:" + std::to_string(port));
  }
  rb::HttpServer server(port, h);
  link.log("rbmod: serving on port " + std::to_string(port) + ", settings in " + state);
  if (!server.serve()) {
    fprintf(stderr, "rbmod: can't listen on port %d\n", port);
    link.release();
    return 1;
  }
}
