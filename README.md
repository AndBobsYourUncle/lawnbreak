# Lawnbreak

A local-first replacement for Rain Bird's LNK2 Wi-Fi module, and a lot more than a replacement. A small board
plugs into the controller's accessory port, where the LNK2 goes, and runs the controller over your own network:
from an iPhone, iPad, Mac or Apple Watch app, from any browser, from Home Assistant, or from your own scripts.
There's no Rain Bird account, no cloud in the middle, and nothing to subscribe to.

The controller still drives the valves and keeps its schedules and front panel. Unplug the module and the
controller carries on as before.

How it was built, from sniffing a real LNK2 to the App Store: [I Replaced My Sprinkler Controller's Cloud
Dongle, With Claude](https://blog.nickpage.tech/post/2026-12-06-replaced-my-sprinkler-controllers-cloud-dongle-with-claude).

<p align="center">
  <img src="docs/images/app/today-watering.png" width="230" alt="Today: Front lawn watering, with Stop and Next zone, rain delay, Keep the lawn dry, and the zones">
  <img src="docs/images/app/programs.png" width="230" alt="Programs: named programs with their start times, days and zones">
  <img src="docs/images/app/history.png" width="230" alt="History: every watering, and the water used">
</p>
<p align="center">
  <img src="docs/images/watch-1-watering.png" width="150" alt="Apple Watch: watering now">
  <img src="docs/images/watch-2-zones.png" width="150" alt="Apple Watch: the zones">
  <img src="docs/images/watch-3-minutes.png" width="150" alt="Apple Watch: choosing minutes">
</p>
<p align="center"><sub>The built-in demo garden, on iPhone and Apple Watch.</sub></p>

## Features

### Local first

- **No account, no cloud.** The app finds the module on your Wi-Fi and talks to it directly. Your schedules,
  history and settings live on the module and in the controller, not on anyone's server.
- **Keeps working when things go down.** The controller keeps watering on its own schedule if the app, the
  module, your Wi-Fi or the internet is down.
- **Built-in web page.** The module serves its own page, so any phone, tablet or computer (Android included) can
  water, edit programs and change settings in a browser, with no app.
- **Set up over Bluetooth.** Plug it in and the app finds it: pick your home Wi-Fi, done. No app? Press its button
  twice and it puts up its own `Lawnbreak-` network, with a page to do the same.
- **Updates over Wi-Fi.** The app carries the module's firmware and updates it in about a minute.
- **A demo garden.** Try the whole app on a simulated controller before you build anything.

### Watering, from anywhere on your wrist or Lock Screen

- **Water a zone, run a program, skip to the next zone, or stop**, from the app, widgets, the Apple Watch, or Siri
  and Shortcuts ("Water a zone", "Run a program", "Stop watering", "Set a rain delay", "What's watering").
- **A live Lock Screen card** while it waters: which zone, what's next, when it's done. It
  ends on its own when watering finishes.
- **Home Screen and Lock Screen widgets**, and **Apple Watch complications**.
- **Several controllers at once.** Every controller at a glance, grouped by site, with actions across any
  selection: stop everything, rain delay a whole site.

### Smarter schedules

- **Programs with real names**, run times per zone, start times, days, and seasonal adjustment, all written to
  the controller itself.
- **Run order:** chain programs back to back, so B starts when A ends. Change A's run times and B moves with it.
- **Overlap warnings in plain words**, like "Back lawn and Program D overlap on Mondays", with a one-tap fix.
- **Local watering rules:** set your area's allowed days and no-watering hours once. Programs flags anything that
  breaks them and offers the fix, and the rules copy to your other controllers at the same site.
- **Fleet programs:** one schedule shared across several controllers.

### Weather and the unexpected

- **Weather skips**, decided by the module itself before the day's first watering: after rain, before forecast rain, in a freeze, or
  in high wind. Forecasts from Open-Meteo, no API key needed. It works with every phone switched off.
- **Rain delay** for up to 14 days.
- **Keep the lawn dry:** "There's a party on Saturday." Say when, how long before it must be dry, and which zones;
  the module skips just that watering and touches no schedule, so there's nothing to put back.

### Knowing what happened

- **History of every watering**: scheduled, from the app, or started at the controller, and who started it. Kept on
  the module (the last 4,000 zone runs).
- **Water use:** give each zone a flow rate (rough presets by head type, or measured at your water meter) and see
  how much water each run, each zone and the whole garden uses.
- **Alerts** on your phone, through your own iCloud and end-to-end encrypted, with no Lawnbreak server: watering
  started and finished, nothing ran when it should have, the dial left on OFF, the controller unreachable, a weather
  skip.
- **Zone walk test:** each zone runs for a couple of minutes while you walk the yard and mark it good or flag a
  problem, with a note and a photo. Notes are shared; photos stay on your phone.
- **Activity log:** every change, and who made it.
- **A calendar feed** of the schedule, ahead and behind, for Apple Calendar, Google Calendar or Home Assistant.

### Sharing, properly

- **Invite people with a link**, as owner, manager, operator or viewer.
- **Limit someone to some zones**, like a gardener who only needs the front beds, and **set how long their access lasts**.
- **Phones are the keys.** Each phone holds its own signing key; there are no passwords to leak. Remove a phone and
  its access ends.
- **iCloud sharing** to family, and an optional password for the web page.

### Remote access you own

- **End-to-end encrypted remote access** through a relay you choose. The app can set up your own on your free
  Cloudflare account in a few taps, or use Tailscale. The relay only ever passes ciphertext, and nothing at home is
  opened to the internet.

### Open to everything else

- **Home Assistant, automatically:** Home Assistant discovers the module through its ESPHome integration and asks
  for its key, no broker needed (or use MQTT). The controller appears as a device with a valve per zone, program buttons, rain delay, what's watering, next watering, events for automations, and water use in the
  **Energy dashboard**.
- **A documented HTTP API** with a live event stream, and **API keys** with roles, zones and expiry, for Homebridge,
  Node-RED or your own scripts. A command-line client, [`tools/lb.py`](tools/lb.py), is included.
- **A debug API and a one-button probe** for working out controllers Lawnbreak doesn't support yet, by hand or with
  an AI agent ([`docs/onboarding-a-controller.md`](docs/onboarding-a-controller.md)).

### Hardware anyone can build

- **The breadboard build:** no soldering, Amazon parts, USB powered, about 30 minutes.
- **The module kit:** a small through-hole board powered by the controller itself.
- **Open designs:** boards generated from code, with Gerbers, BOMs and step-by-step guides.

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
| [`firmware/`](firmware/) | The module's firmware, in portable C++17. `core/` covers the controller protocol, the API, schedules and history. `net/` covers the relay, Home Assistant (ESPHome API and MQTT) and HTTPS. `platform/esp32/` targets the XIAO ESP32S3 module, and `platform/linux/` targets a Raspberry Pi. `web/` is the page the module serves |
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

Lawnbreak is open source: software under Apache 2.0, hardware designs under CERN-OHL-W 2.0, and documentation under
CC BY 4.0. Anyone may build, change and sell it. The Lawnbreak name and logo aren't licensed, so only the project's
own boards and kits are sold as Lawnbreak. See [`LICENSE.md`](LICENSE.md).

Lawnbreak isn't affiliated with or endorsed by Rain Bird. "Rain Bird" and "ESP-Me3" are Rain Bird Corporation's
trademarks, used only to say what this works with.
