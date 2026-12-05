// The module's brain: opens and keeps the session with the ME3, polls it like the LNK2 does, keeps a
// model of the controller's state, and runs commands. Portable: all hardware goes through Link.
//
// Threading: run() loops on its own thread. status() and submit() are safe from any thread.
#pragma once
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "link.hpp"
#include "objects.hpp"
#include "proto.hpp"

namespace rb {

struct QueueEntry {
  int program = 0;   // 0 = manual, 1 = A, 2 = B ...
  int zone = 0;
  int remaining_s = 0;
};

constexpr int kPrograms = 4;      // A-D
constexpr int kZoneSlots = 22;    // object arrays are sized for 22 zones; this ME3 has 13
constexpr int kStarts = 6;
constexpr int kNoStart = 1440;    // start-time slot unused

// One program as the controller stores it (objects 18, 13, 12, 11, 10, 1D, 15).
struct Program {
  int index = 0;            // 0 = A
  int seasonal_pct = 100;   // 18
  int mode = 0;             // 13: 0 custom days, 2 odd days (confirmed); 1 and 3 unconfirmed (cyclic / even?)
  int cycle_days = 1;       // 12
  int days_left = 0;        // 11 (cyclic countdown, maintained by the controller)
  bool days[7] = {};        // 10: Sunday first
  int starts[kStarts] = {kNoStart, kNoStart, kNoStart, kNoStart, kNoStart, kNoStart};   // 1D: minutes after midnight
  uint32_t run_s[kZoneSlots] = {};   // 15: seconds per zone slot (slot 0 = zone 1)
};

struct Status {
  bool connected = false;
  std::string state = "starting";   // starting, handshake, connected, retrying
  std::string last_error;
  int model = 0;
  std::string protocol, firmware;
  std::string time, date;            // controller's clock, "HH:MM:SS" and "YYYY-MM-DD"
  bool dial_auto = true;             // 48: dial on AUTO (false = OFF)
  int rain_delay_days = 0;
  int rain_sensor = 0;               // 3E raw value
  int queue_status = 0;              // 3B 00 status byte: 0 idle, 1 dial off, 4 running
  std::vector<int> zones;            // available zone numbers (03 00)
  std::vector<int> active;           // zones running now (3F 00)
  std::vector<QueueEntry> queue;     // 3B 01: first entry is the running zone
  std::vector<Program> programs;     // empty until the first successful read
  uint64_t programs_read_ms = 0;
  uint64_t updated_ms = 0;
  uint64_t version = 0;              // bumps on every change
};

enum class CmdType { RunZone, Stop, RunProgram, Advance, RainDelay, WriteProgram, SetClock };

struct Command {
  CmdType type;
  int a = 0, b = 0;            // RunZone: zone, minutes. RunProgram: program (0 = A). RainDelay: days.
                               // SetClock: seconds since midnight, yyyymmdd
  Program prog;                // WriteProgram
  // filled in by the controller thread:
  bool done = false, ok = false;
  std::string error;
};

class Controller {
 public:
  explicit Controller(Link& link) : link_(link) {}
  void run();      // never returns unless stop() is called
  void stop();

  Status status();
  // Queue a command and wait (up to timeout_ms) for the controller to acknowledge it.
  bool submit(std::shared_ptr<Command> cmd, int timeout_ms);
  // Block until the status version differs from `seen` or timeout. Returns the current version.
  uint64_t wait_change(uint64_t seen, int timeout_ms);
  // Ask for a fresh read of all programs (e.g. after an edit on the controller's front panel).
  void refresh_programs() { refresh_ = true; }
  // Wake event streams after a module-side change (a rename) that isn't controller state.
  void touch() {
    std::lock_guard<std::mutex> g(mu_);
    changed();
  }

 private:
  bool handshake();
  bool probe_uart();
  void read_identity();
  void poll_next();
  bool request(const Bytes& req, Bytes& reply);
  bool read_programs();
  bool write_program(const Program& p, std::string& err);
  void execute(Command& c);
  void apply(const Bytes& reply);
  void changed();
  void set_state(const std::string& s, const std::string& err = "");

  Link& link_;
  std::mutex mu_;
  std::condition_variable cv_;
  Status st_;
  std::deque<std::shared_ptr<Command>> cmds_;
  bool stop_ = false;
  size_t poll_i_ = 0;
  int timeouts_ = 0;
  std::atomic<bool> refresh_{false};
  uint64_t last_prog_try_ = 0;
  int fail_streak_ = 0;   // connection attempts without an answer, in a row
  void rest(int ms);      // leave the line quiet, as if unplugged
};

}  // namespace rb
