// Wi-Fi for the module: join the saved network; with none, or when it can't be joined for a
// couple of minutes, also start the module's own open "Lawnbreak-1A2B" (a setup portal: any page is the web page),
// while it keeps trying the saved one. A router reboot needs nothing from anyone.
#pragma once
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

void setup_done();                // the phone is finished with the setup network: down now, if another is joined

}  // namespace lbwifi
