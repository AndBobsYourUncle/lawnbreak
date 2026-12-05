#pragma once
#include <functional>

namespace lbdns {
void start(std::function<bool()> active);   // answers every lookup with the module while active() is true
}
