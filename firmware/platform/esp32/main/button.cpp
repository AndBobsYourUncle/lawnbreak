#include "button.hpp"

#include <thread>

#include "board.hpp"
#include "driver/gpio.h"
#include "esp_system.h"
#include "esp_timer.h"

namespace lbbutton {
namespace {
constexpr int kHoldMs = 10000;
}  // namespace

void start(std::function<void()> wipe, std::function<rb::Led()> status, std::function<void()> twice) {
  const gpio_num_t kButton = lbboard::pins().button, kLed = lbboard::pins().led;
  const int kOn = lbboard::pins().led_on, kOff = !kOn;
  gpio_config_t b{};
  b.pin_bit_mask = 1ull << kButton;
  b.mode = GPIO_MODE_INPUT;
  b.pull_up_en = GPIO_PULLUP_ENABLE;
  gpio_config(&b);
  gpio_config_t l{};
  l.pin_bit_mask = 1ull << kLed;
  l.mode = GPIO_MODE_OUTPUT;
  gpio_config(&l);
  gpio_set_level(kLed, kOff);
  std::thread([wipe, status, twice, kButton, kLed, kOn, kOff] {
    int64_t down_at = 0, asked = 0, since = 0, last_tap = 0;
    rb::Led led = rb::Led::Joining;
    for (;;) {
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
      int64_t now = esp_timer_get_time() / 1000;
      if (gpio_get_level(kButton) != 0) {   // not pressed
        if (down_at && now - down_at < 600) {   // a tap, just let go
          bool second = last_tap && now - last_tap < 1000;
          last_tap = second ? 0 : now;
          if (second) twice();
        }
        down_at = 0;
        if (now - asked >= 500) {
          asked = now;
          rb::Led s = status();
          if (s != led) { led = s; since = now; }   // each pattern from its start
        }
        gpio_set_level(kLed, rb::led_on(led, now - since) ? kOn : kOff);
        continue;
      }
      if (!down_at) down_at = now;
      int64_t held = now - down_at;
      int period = held > kHoldMs - 3000 ? 100 : 500;   // the last 3 s: fast
      gpio_set_level(kLed, (held / period) % 2 ? kOn : kOff);
      if (held >= kHoldMs) {
        gpio_set_level(kLed, kOn);
        printf("button: held 10 s: factory reset\n");
        wipe();
        esp_restart();
      }
    }
  }).detach();
}

}  // namespace lbbutton
