// The app's built-in demo controller: the real module (core/) against the simulated controller
// (test/sim_link.hpp), served on this device only. For App Review and anyone trying Lawnbreak without a module.
#pragma once
#ifdef __cplusplus
extern "C" {
#endif

// Starts it once (later calls return the same port). `state_path`: a file for its settings, so names and
// programs survive a relaunch. Returns the port it serves on at 127.0.0.1, or 0 if it couldn't start.
int lawnbreak_demo_start(const char* state_path);

#ifdef __cplusplus
}
#endif
