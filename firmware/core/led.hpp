// What the module's one LED says, from across the garage (docs/module-led.md).
#pragma once
#include <cstdint>

namespace rb {

enum class Led { Setup, SetupWifi, Joining, NoController, Ok, Watering };

// Whether it's lit `ms` into the pattern.
inline bool led_on(Led s, int64_t ms) {
  switch (s) {
    case Led::Setup: return ms % 2000 < 1000;                        // slow blink: waiting for the app (Bluetooth)
    case Led::SetupWifi: { int64_t t = ms % 1000; return t < 100 || (t >= 200 && t < 300); }      // two quick pulses: its own Wi-Fi is on
    case Led::Joining: return ms % 400 < 200;                        // quick blink: trying the Wi-Fi
    case Led::NoController: { int64_t t = ms % 3000; return t < 700 && t % 300 < 100; }   // three blips
    case Led::Ok: return ms % 4000 < 100;                            // a heartbeat
    case Led::Watering: return ms % 4000 >= 200;                     // on, with a wink
  }
  return false;
}

}  // namespace rb
