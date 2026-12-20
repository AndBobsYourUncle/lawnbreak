#include "button.hpp"

#include <thread>

#include "driver/gpio.h"
#include "esp_system.h"
#include "esp_timer.h"

namespace lbbutton {
namespace {
constexpr gpio_num_t kButton = gpio_num_t(CONFIG_LB_PIN_BUTTON), kLed = gpio_num_t(CONFIG_LB_PIN_LED);
#ifdef CONFIG_LB_LED_ACTIVE_HIGH
constexpr int kOn = 1;
#else
constexpr int kOn = 0;   // the XIAO's LED lights when its pin is low
#endif
constexpr int kOff = !kOn;
constexpr int kHoldMs = 10000;
}  // namespace

void start(std::function<void()> wipe) {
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
  std::thread([wipe] {
    int64_t down_at = 0;
    for (;;) {
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
      int64_t now = esp_timer_get_time() / 1000;
      if (gpio_get_level(kButton) != 0) {   // not pressed
        if (down_at) { down_at = 0; gpio_set_level(kLed, kOff); }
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
