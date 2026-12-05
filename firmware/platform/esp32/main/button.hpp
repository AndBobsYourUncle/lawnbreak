// The XIAO's BOOT button (GPIO0) as the last-resort factory reset: held for 10 s, the module
// forgets its Wi-Fi, its access list, its settings and logs, and its own key, and restarts as new. The controller's
// programs live on the controller and are left alone. The user LED (GPIO21, lit when low) blinks slowly while it's
// held, fast for the last 3 s, so it can be let go in time.
#pragma once
#include <functional>

namespace lbbutton {
void start(std::function<void()> wipe);   // wipe() erases the module's state; then it restarts
}
