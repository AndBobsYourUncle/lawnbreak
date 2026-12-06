# Lawnbreak

A local-first replacement for Rain Bird's LNK2 Wi-Fi module. A small board plugs into the ESP-Me3's accessory
port, where the LNK2 goes, and an iPhone app runs the controller over your own network. There's no cloud
account and no Rain Bird app.

The controller still drives the valves and keeps its schedules and front panel. Unplug the module and the
controller carries on as before.

## Compatibility

**Works on the Rain Bird ESP-Me3.** The other controllers that take an LNK2 (ESP-TM2, TRU, ESP-RZXe, ESP-Me,
ESP-2Wire, and the commercial ESP-LXME2 and ESP-LXIVM) are untested or need firmware work. See [`docs/compatibility.md`](docs/compatibility.md) for the list,
and for the probe: a read-only test, one button on the module's page, whose report helps add support
for your controller. With an AI agent on your laptop you can go further: see
[`docs/onboarding-a-controller.md`](docs/onboarding-a-controller.md).

## Build one

Start with the **breadboard build**: no soldering, every part on Amazon, about 30 minutes.
**[Open the breadboard guide](https://andbobsyouruncle.github.io/lawnbreak/hardware/breadboard/guide.html)**. The other boards, and which to pick, are in
[`hardware/`](hardware/).

Then build the iPhone app (below) and set the module up from it.

## What's here

| Path | What |
|---|---|
| [`firmware/`](firmware/) | The module's firmware, in portable C++17. `core/` covers the controller protocol, the API, schedules and history. `net/` covers the relay, MQTT and HTTPS. `platform/esp32/` targets the XIAO ESP32S3 module, and `platform/linux/` targets a Raspberry Pi. `web/` is the page the module serves |
| [`ios/`](ios/) | The iPhone app (SwiftUI), with its widgets, Apple Watch app and notification extension. `LawnbreakKit/` is the shared Swift package |
| [`relay/`](relay/) | An optional relay for remote access, as a Cloudflare Worker you run on your own account. It's end-to-end encrypted, so the relay can't read or change anything |
| [`hardware/breadboard/`](hardware/breadboard/) | **The breadboard build:** no soldering, Amazon parts, powered by a USB charger. A step-by-step guide with the breadboard drawn hole by hole |
| [`hardware/module-kit/`](hardware/module-kit/) | **The module kit:** a single-sided, through-hole board for a XIAO ESP32S3, powered from the controller. Generated from code (KiCad + Freerouting); Gerbers in `fab/` |
| [`hardware/tap-hat/`](hardware/tap-hat/) | The tap HAT: a Raspberry Pi HAT that sits between the controller and an LNK2 and records both directions of the link. It's for protocol work, with an interactive build guide |
| [`research/`](research/) | How the accessory port and the protocol work: the hardware, the two link layers, and prior art |
| [`docs/`](docs/) | The API, Home Assistant, the relay, alerts, and how the module kit works |
| [`tools/`](tools/) | `lb.py` (a command-line client), a simulated fleet for testing, and the tap HAT's capture tools |

Each folder has a README that introduces it.

## Building

- **Firmware tests:** `cd firmware && make test`. More in [`firmware/`](firmware/).
- **ESP32 module:** in `firmware/platform/esp32`, with ESP-IDF 6.1, run `idf.py build`, then
  `idf.py -p /dev/cu.usbmodem* flash`. The same build runs on every module board, because it detects how the
  board delivers the controller's signal.
- **iPhone app:** open `ios/Lawnbreak.xcodeproj` in Xcode, set your own signing team, and run.
- **Boards:** in each `hardware/<board>/`, run `./build.sh`. It needs KiCad 9 and Freerouting, and regenerates
  the board, runs DRC and the board's own checks, and writes the Gerbers.

## Contributing

Help is very welcome, from a probe report on your controller to code. See [`CONTRIBUTING.md`](CONTRIBUTING.md).

## Credits

The protocol work builds on [adidoo/rainbird-esp-me3](https://github.com/adidoo/rainbird-esp-me3) and
[sjwright/rainbird-esphome](https://github.com/sjwright/rainbird-esphome), and on the community thread both came
from. See [`docs/references.md`](docs/references.md) for who found what.

## Licence

Lawnbreak is source-available: it's free to read, build and change for your own home or other noncommercial use.
Selling kits, modules or devices, or running a paid service, needs a commercial licence. See
[`LICENSE.md`](LICENSE.md).

Lawnbreak isn't affiliated with or endorsed by Rain Bird. "Rain Bird" and "ESP-Me3" are Rain Bird Corporation's
trademarks, used only to say what this works with.
