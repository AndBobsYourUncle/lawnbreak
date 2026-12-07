# Firmware

The module's firmware: it replaces the LNK2. It opens and keeps the session with the ESP-Me3, polls it the way the
LNK2 does, and serves the API ([`docs/api.md`](../docs/api.md)) and a built-in web page. The same portable C++17
core runs on three platforms.

| Folder | What |
|---|---|
| [`core/`](core/) | The controller protocol (both link layers, Manchester and UART), the session and polling (`Controller`), the API, access keys, schedules, history, weather skip, alerts, and the probe and debug API (`debug.cpp`, `api_debug.cpp`). No OS calls |
| [`net/`](net/) | A small HTTP server with Server-Sent Events, the relay client, Home Assistant (its ESPHome API, and MQTT), HTTPS fetches, and TLS behind one interface |
| [`web/`](web/) | The page the module serves, embedded at build time |
| [`platform/esp32/`](platform/esp32/) | **The module:** a XIAO ESP32S3 on the breadboard build or the module kit. ESP-IDF 6.1. [Its README](platform/esp32/README.md) covers building, flashing and how it boots |
| [`platform/linux/`](platform/linux/) | `rbmod` on a Raspberry Pi with the [tap HAT](../hardware/tap-hat/), for protocol work |
| [`platform/demo/`](platform/demo/) | The iPhone app's built-in demo controller: the whole module against a simulated ESP-Me3, on 127.0.0.1 |
| [`test/`](test/) | A simulated ESP-Me3 (`sim_link.hpp`), the core tests, and the full module against the simulator |
| [`deploy/`](deploy/) | The Pi's systemd unit, Bonjour advert and `install.sh` |
| [`third_party/`](third_party/) | micro-ecc, for the P-256 signatures that access keys use |

## Build and test (any Mac or Linux machine)

```
make test          # the core tests against the simulated controller
make test-seal     # the page's JavaScript encryption against the C++ (needs Node)
make test-esphome  # the ESPHome API against Home Assistant's client library (needs aioesphomeapi)
make sim && ./build/rbmod-sim 8099      # the full module and its web page, against the simulator
../tools/sim-fleet.sh                    # five simulated controllers, advertised over Bonjour for the app
```

`make test` is the check to run before any change goes in. It needs only a C++17 compiler.

## The ESP32 module

```
. ~/esp/esp-idf-v6.1.1/export.sh
cd platform/esp32
idf.py build
idf.py -p /dev/cu.usbmodem* flash
```

One build runs on every board. Build settings live in `sdkconfig.defaults`; `sdkconfig` is generated and not
committed. **Never connect USB to a XIAO that's powered from the controller.** Flash it on the bench.

## On a Raspberry Pi (tap HAT)

```
./deploy/install.sh        # on the Pi: build, install, start at boot (port 8080)
journalctl -u rbmod -f     # its log
```

The tap HAT needs its TX path enabled (the jumper cap on JP1) and **the LNK2 unplugged from J2**: only one thing may
talk to the controller. `install.sh` stops the capture tools; `sudo systemctl stop rbmod` frees the link for them
again.
