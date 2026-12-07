// One HTTPS GET, for the weather (api.open-meteo.com). OpenSSL with certificate checks when built with
// RB_TLS (the Pi); without it, it says so. The ESP32 port swaps this for esp_http_client.
#pragma once
#include <string>

namespace rb {
bool https_get(const std::string& host, const std::string& path, std::string& body, std::string& err);
// A bigger GET (a firmware image): up to max_bytes, with room set aside from Content-Length so it isn't copied as it grows.
bool https_download(const std::string& host, const std::string& path, std::string& body, std::string& err, size_t max_bytes);
// A POST with a JSON body; `reply` gets the response body whatever the status, `status` the HTTP code.
bool https_post(const std::string& host, const std::string& path, const std::string& json, int& status, std::string& reply, std::string& err);
}
