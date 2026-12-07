# Contributing

Thanks for being here! Bug reports, build reports, questions and ideas are all welcome as issues.

## Testing on your controller

The most useful contribution needs no code: run the probe on your own controller and
[share the report](docs/compatibility.md#how-to-help). It only asks the controller questions. To go further, by hand
or with an AI agent, see [`docs/onboarding-a-controller.md`](docs/onboarding-a-controller.md).

## Pull requests

Code, docs and board changes are welcome too. Two things to know:

- **For anything big, open an issue first.** A quick chat about the approach saves you writing something that
  doesn't fit. Small fixes can go straight to a pull request.
- **Your work stays yours, under the project's licences.** There's no agreement to sign. A contribution is accepted
  under the licence of the part it changes: Apache 2.0 for software, CERN-OHL-W 2.0 for hardware, CC BY 4.0 for
  docs (see [`LICENSE.md`](LICENSE.md)). You keep the copyright on your work.

## Working on it

| Part | Check before sending |
|---|---|
| Firmware | `cd firmware && make test` passes. If you touched `platform/esp32`, `idf.py build` succeeds |
| iPhone app | It builds for the simulator, and `cd ios/LawnbreakKit && swift test` passes |
| Boards | `./build.sh` in the board's folder finishes with DRC and every check clean. Change `design.py`, not the `.kicad_pcb` |
| Guides | Edit the source (`guide-body.html`, `build-guide.template.html`), then regenerate the page |

- **Test against the simulator**, not your controller: `tools/sim-fleet.sh` and `make sim` give you controllers that
  behave like an ESP-Me3. Try a change on real hardware only once it works there.
- **Safety first on hardware.** Pins 1 and 5 of the accessory port are 24 V AC. Never connect USB to a XIAO that's
  powered from the controller.
- Keep commits small and say why in the message.

## Reporting a bug

Say which board (breadboard, kit, Pi), the firmware version (the app's Settings → About), the controller's model and
firmware, and what you saw. The module's activity log (Settings → Activity in the app) helps.
