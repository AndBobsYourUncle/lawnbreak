// The app's built-in demo controllers: the real module (core/) against the simulated controller
// (test/sim_link.hpp), served on this device only. For App Review and anyone trying Lawnbreak without a module.
#pragma once
#ifdef __cplusplus
extern "C" {
#endif

// Starts one of them once (later calls return the same port): 0 the home garden, 1 and 2 the demo fleet's other
// properties. `state_path`: a file of its own for its settings, so names and setup survive a relaunch. Returns the port
// it serves on at 127.0.0.1, or 0 if it couldn't start.
int lawnbreak_demo_start(int which, const char* state_path);

#ifdef __cplusplus
}
#endif
