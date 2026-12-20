#include "board.hpp"

#include <cstdio>

#include "esp_rom_sys.h"

namespace lbboard {
namespace {
// the XIAO ESP32S3: D0, D1, BOOT, the orange user LED (lit when low)
constexpr Pins kXiao{"XIAO ESP32S3", GPIO_NUM_1, GPIO_NUM_2, GPIO_NUM_0, GPIO_NUM_21, 0};
// module v1 (ESP32-S3-WROOM-1): U2's output, U3's LED, S1, D3 through R8 to ground (lit when high)
constexpr Pins kModuleV1{"module v1", GPIO_NUM_14, GPIO_NUM_10, GPIO_NUM_16, GPIO_NUM_6, 1};
constexpr gpio_num_t kBoardId = GPIO_NUM_42;   // v1: tied to ground. XIAO: only the Sense board's mic clock (an input)

const Pins& detect() {
  gpio_config_t c{};
  c.pin_bit_mask = 1ull << kBoardId;
  c.mode = GPIO_MODE_INPUT;
  c.pull_up_en = GPIO_PULLUP_ENABLE;
  gpio_config(&c);
  esp_rom_delay_us(100);
  bool grounded = gpio_get_level(kBoardId) == 0;
  gpio_set_pull_mode(kBoardId, GPIO_FLOATING);   // no current into v1's ground tie
  const Pins& p = grounded ? kModuleV1 : kXiao;
  printf("board: %s (GPIO42 %s)\n", p.name, grounded ? "grounded" : "high");
  return p;
}
}  // namespace

const Pins& pins() {
  static const Pins& p = detect();
  return p;
}

}  // namespace lbboard
