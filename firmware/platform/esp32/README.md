# The module on an ESP32-S3

The same module as the Pi's: `firmware/core` and `firmware/net` unchanged, with this platform layer underneath.
Board: a Seeed XIAO ESP32S3 on the module kit (`hardware/module-kit`) or the breadboard build (`hardware/breadboard`).
Boards can deliver the controller's line to D0 either way up (the PC817s invert it; an earlier board with a 6N137
didn't). The link looks at the idle line when it starts the UART and matches it, so one build runs on any of them.

| File | What |
|---|---|
| `main/main.cpp` | Starts it all: storage, identity (the chip's MAC), Wi-Fi, NTP, mDNS (`_lawnbreak._tcp`, port 80), the controller thread on core 1, the API, relay, MQTT, weather, alerts, history |
| `main/link_esp32.cpp` | The controller line: Manchester timed like the Pi's (absolute deadlines, polling), then UART1 at 9600 on the same pins |
| `main/tls_esp.cpp` | `net/tls.hpp` on mbedTLS 4, with ESP-IDF's bundle of common root certificates |
| `main/wifi.cpp` | Joins the saved network; with none, or after two minutes without it, also starts its own open "Lawnbreak-1A2B" (and keeps trying). Scans, and joins a new network from the page or the app, keeping the old one if the new one fails |
| `main/captive_dns.cpp` | While its own network is up, every DNS name is the module: a phone that joins gets the web page by itself |
| `main/ota.cpp` | Updates over Wi-Fi (`POST /api/update`, the page's Settings → About → Update the module): checks the image, writes the spare slot, restarts; rollback if the new one doesn't confirm itself after a clean minute |
| `main/button.cpp` | The last resort: BOOT held 10 s erases the module's Wi-Fi, access list, settings, logs and key, and restarts as new (the controller's programs stay on the controller). The orange LED blinks slowly while it's held, fast for the last 3 s |
| `partitions.csv` | Two 3 MB app slots (for updates over Wi-Fi), NVS, and a FAT partition at `/data` for the state, activity and history files |

## Build

```
. ~/esp/esp-idf-v6.1.1/export.sh
cd firmware/platform/esp32
idf.py build
```

Module v1 (the WROOM-1 board) is the same chip with different pins and LED polarity, built into its own folder:

```
idf.py -B build-module-v1 -D SDKCONFIG=build-module-v1/sdkconfig \
       -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.defaults.module-v1" build
```

Its modules check `website/firmware/module-v1/release.json` for updates, never the XIAO builds' file (Kconfig
`LB_BOARD`), so neither board is ever offered the other's image.

For bench testing before Wi-Fi setup exists: `idf.py menuconfig` → Lawnbreak → bench Wi-Fi network and password.
They land in `sdkconfig`, which isn't committed.

## Flash (on the bench only)

**Never with the board plugged into the controller.** The board's ground is tied to the controller's 24 VAC through
the bridge; a USB cable ties it to the computer's ground too.

```
idf.py -p /dev/cu.usbmodem* flash monitor
```

## Status (2026-11-27)

Builds for the ESP32-S3 (1.75 MB, 44% of an app slot free; 37% of internal RAM used statically, plus 8 MB PSRAM).
Not run on hardware yet: the XIAO and the boards are on their way. Wi-Fi setup works from the web page (tried in a
browser against the simulator with `LB_SIM_WIFI=1`). Updates over Wi-Fi: the route and the page work against the simulator
(`LB_SIM_UPDATE=1`, which checks a real `lawnbreak.bin` the way the chip does); the flash writing and rollback need
the hardware. The BOOT-button reset needs the hardware too. Still to do: Wi-Fi setup from the app.

Versions: `MODULE_VERSION` in `CMakeLists.txt` plus the commit, e.g. `0.1.0+4f6b733`.
