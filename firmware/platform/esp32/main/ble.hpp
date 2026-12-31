// Bluetooth, for setting the module up from the app without joining its own Wi-Fi network (core/ble_setup.hpp). It's on
// only while that network is; off, it gives its memory back.
#pragma once
#include <string>

#include "ble_setup.hpp"

namespace lbble {
void begin(const std::string& name, rb::BleHandler handle);   // starts the thread that answers; the radio stays off
void set(bool on);                                             // from a thread whose stack is in internal RAM
}
