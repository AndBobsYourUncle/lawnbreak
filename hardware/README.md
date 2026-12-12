# Hardware

Every board here is generated from code: `design.py` holds the parts and nets, and `./build.sh` places, routes
(Freerouting), checks and writes the Gerbers. Each build needs KiCad 9 and Freerouting.

## Which one to build

| | You get | Soldering | Power | Guide |
|---|---|---|---|---|
| [**Breadboard**](breadboard/) | A working module, on a breadboard | none (unless your XIAO has no pins) | a USB charger near the controller | [open the guide](https://andbobsyouruncle.github.io/lawnbreak/hardware/breadboard/guide.html) |
| [**Module kit**](module-kit/) | A working module on a small board, for a case | through-hole, about 15 parts | from the controller | [open the guide](https://andbobsyouruncle.github.io/lawnbreak/hardware/module-kit/guide/build-guide.html) |
| [**Tap HAT**](tap-hat/) | A Raspberry Pi HAT that records the controller's link | through-hole and a few SMD parts | the Pi | [open the guide](https://andbobsyouruncle.github.io/lawnbreak/hardware/tap-hat/guide/v2/build-guide.html) |

Start with the **breadboard**: it needs no soldering, every part is on Amazon, and it never touches the
controller's 24 V AC. The **module kit** is the same circuit, soldered, and powered by the controller. The **tap HAT**
is for protocol work, not for running your controller day to day.

Tested on the ESP-Me3; other controllers are in [`docs/compatibility.md`](../docs/compatibility.md).
All three run the same firmware ([`firmware/`](../firmware/)).

## The one rule

Pins 1 and 5 of the controller's accessory port carry 24 V AC. On the breadboard build nothing connects to them. On
the kit, never connect USB to the XIAO while the board is plugged into the controller.
