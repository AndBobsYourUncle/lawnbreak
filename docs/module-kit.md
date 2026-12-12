# Module kit: the one you solder yourself

A single-sided, all through-hole board that powers itself from the controller and carries a XIAO ESP32S3 in
sockets. It has about 15 parts, nothing surface-mount, and nothing to adjust. It lives in a small case near the
controller, on a cable to the accessory port. The board files are in [`hardware/module-kit/`](../hardware/module-kit/).
The first one is built and running an ESP-Me3. **[The build guide](https://andbobsyouruncle.github.io/lawnbreak/hardware/module-kit/guide/build-guide.html)** takes you through it step by step.

If you'd rather not handle the controller's 24 VAC at all, the [breadboard build](../hardware/breadboard/) uses
the same two optocouplers and runs from a USB charger.

## How it works

```
 controller port                  ┌──────── module side (ground = bridge minus) ────────┐
 pin 1 ~ ── F1 ── D1 bridge ── VRAW ~41 V ── U1 R-78HB ── 5 V ── D2 ── XIAO 5V
 pin 5 ~ ─────────┘                                                    XIAO 3V3 ── R1, R2, R3
 pin 2 TX ── U2 LED ── pin 3 COM          U2 transistor ── D0 (RX, inverted), R1 pull-up
 pin 4 RX ── U3 transistor ── pin 3 COM   U3 LED ◄── R2 ◄── 3V3, D1 (TX) pulls it low; R3 boot pull-up
```

- **Listening:** the controller's TX (pin 2) lights U2's LED directly. It's about 3.2 V behind roughly 600 Ω, so it
  needs no resistor. U2's transistor pulls D0 low while the line is high, so the XIAO sees the signal upside down,
  and the firmware notices and flips it.
- **Talking:** the XIAO pulls D1 low to light U3's LED through R2. U3's transistor then pulls the controller's RX
  (pin 4) down against its weak pull-up. R3 keeps the LED off while the XIAO boots.
- **Power:** the bridge rectifies the 24 VAC on pins 1 and 5. The RECOM switching regulator makes 5 V, which
  feeds the XIAO's 5V pin through D2. F1 is a resettable fuse.
- **Isolation:** the controller side (left) and the module side (right) share no ground. Only the two optos and
  the bridge cross the gap.

## Parts (15)

The full list with part numbers and sources is in [`bom.csv`](../hardware/module-kit/bom.csv).

| | Part | Notes |
|---|---|---|
| J1 | JST XH 5-pin header | to the controller |
| F1, D1 | RXEF030 PTC, DF04M bridge | the bridge's square pad is + |
| C1, C2, C3 | 100 µF 63 V, 10 µF 63 V ×2 | long lead is + |
| U1, D2 | RECOM R-78HB5.0-0.5, 1N5819 | U1's pin 1 in the square pad; D2's band toward the K |
| U2, U3 | PC817C (or Vishay VO617A) | dot to the dot; DIP-4 sockets optional |
| R1, R3 | 4.7k | R1: RX pull-up. R3: holds D1 high while the XIAO boots |
| R2 | 470 | about 4 mA through U3's LED |
| J3, J4 | 1×7 female headers | the XIAO's sockets |

## The board

`./build.sh` in `hardware/module-kit/` regenerates everything from `design.py`: placement, Freerouting
(single-sided), DRC, the isolation and silkscreen checks, renders, and the Gerbers and drill files
(`fab/module-kit-gerbers.zip`, ready for JLCPCB).

- **55 × 36 mm**, with four M2.5 holes in the corners.
- **Single-sided:** every part sits on top and every track runs on the bottom, with no vias. It's made as a
  2-layer board, so the holes are plated, and a first-timer's joints hold better.
- **Silkscreen for a first-timer:** pin-1 dots on every chip, the bridge's + − ~ ~ by its pins, J1's 1 and 5, and
  the XIAO's outline with D0, D1, 5V, GND, 3V3 and "USB" at the top. The resistors lie flat so their bands can be
  read.
- **The tallest part is U1**, at 17.5 mm. Allow about 19 mm above the board for a case.

## Firmware

The standard ESP32 module build (`firmware/platform/esp32`). It works out by itself that the PC817 delivers the
controller's line upside down.

**Never connect USB to the XIAO while it's plugged into the controller.** Flash it on the bench, then fit it.
