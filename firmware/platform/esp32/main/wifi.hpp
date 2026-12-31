// Wi-Fi for the module: join the saved network. With none, or when it can't be joined for a couple of minutes, it waits
// to be set up over Bluetooth (ble.hpp), while it keeps trying the saved one: a router reboot needs nothing from anyone.
// Its own open "Lawnbreak-1A2B" network (a setup portal: any page is the web page) is for people without the app, and
// only comes on when the button is pressed twice.
#pragma once
#include <functional>
#include <string>

namespace lbwifi {

bool start(const std::string& own_name, int wait_ms);   // true when joined
std::string address();
bool on();                        // on the home network
bool trying();                    // joining one now
bool own_on();                    // the setup network is up
std::string status_json();        // for GET /api/wifi
std::string scan_json();          // for GET /api/wifi/scan
// Try a network; on success save it (and take the setup network down a little later), else go back to the old one.
bool join(const std::string& ssid, const std::string& password, std::string& err);

void own_please();                // the button: put its own network up, if it isn't on yours
// Runs join()'s NVS work somewhere with its stack in internal RAM (main.cpp's flash task).
void use_flash_task(std::function<void(std::function<void()>)> f);
void on_waiting(std::function<void(bool)> f);   // told when it starts waiting to be set up (now, if it is) and stops
void setup_done();                // the phone is finished with the setup network: down now, if another is joined

}  // namespace lbwifi
