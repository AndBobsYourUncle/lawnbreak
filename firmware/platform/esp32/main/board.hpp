// Which board the module is on, and its pins. One firmware runs on all of them: module v1 ties GPIO42 to ground
// (its board ID), and the XIAO builds (the module kit, the breadboard) leave it unconnected, so it reads high.
#pragma once
#include "driver/gpio.h"

namespace lbboard {

struct Pins {
  const char* name;
  gpio_num_t rx;       // the controller's line in (an optocoupler's output, pulled up; either way up, see link_esp32)
  gpio_num_t tx;       // drives the send optocoupler's LED: low lights it and pulls the controller's pin 4 low
  gpio_num_t button;   // reset to defaults, to ground (the internal pull-up holds it high)
  gpio_num_t led;      // the status LED
  int led_on;          // the LED pin's level when lit
};

// Looks once (GPIO42 with its pull-up on), then returns the same answer.
const Pins& pins();

}  // namespace lbboard
