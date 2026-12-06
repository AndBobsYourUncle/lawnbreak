# Lawnbreak: notes for AI agents

A replacement for Rain Bird's LNK2 Wi-Fi module: firmware (`firmware/`), an iPhone app (`ios/`), a relay (`relay/`)
and boards (`hardware/`). Start with `README.md`.

## Checks

- Firmware: `cd firmware && make test` (any machine, C++17). Run it after any change under `firmware/`.
- ESP32 build: `cd firmware/platform/esp32 && idf.py build` (ESP-IDF 6.1).
- App: `xcodebuild -project ios/Lawnbreak.xcodeproj -scheme Lawnbreak -destination 'generic/platform=iOS Simulator' CODE_SIGNING_ALLOWED=NO build`.
- Boards: change `design.py`, then `./build.sh` in the board's folder. Never edit `.kicad_pcb` by hand.

## Working out someone's controller

If you're asked to figure out a controller Lawnbreak doesn't support, follow
[`docs/onboarding-a-controller.md`](docs/onboarding-a-controller.md). It talks to the module's debug API over Wi-Fi.
Its ground rules are not optional:

- Ask questions (reads) freely. Ask the person before sending anything else, and say what it does.
- A zone run is 1 minute at most, followed by `40` (stop).
- Don't try to get round the firmware-update block.
- Finish with `POST /api/debug/end`.

## Safety at the hardware

Pins 1 and 5 of the controller's accessory port carry 24 V AC. Never tell anyone to connect USB to a XIAO that's
powered from the controller (the module kit). The breadboard build is isolated and safe on USB.
