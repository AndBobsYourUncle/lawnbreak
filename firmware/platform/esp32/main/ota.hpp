// Updates over Wi-Fi: POST /api/update writes the image to the spare app slot (partitions.csv has two), checks it,
// and restarts into it. The bootloader rolls back to the previous firmware if the new one doesn't call
// lbota::confirm() (main.cpp does, after a clean minute: Wi-Fi up, the server serving).
#pragma once
#include <string>

namespace lbota {
bool apply(const std::string& image, std::string& version, std::string& err);
void confirm();           // this firmware works: keep it
std::string version();
}
