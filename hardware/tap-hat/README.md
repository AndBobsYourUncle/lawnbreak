# Tap HAT v2: custom PCB

A Raspberry Pi HAT that sits between the ESP-Me3 accessory port and the stock
LNK2. The Pi can record both directions of the controller link, measure the
port's voltages, power-cycle the LNK2, and later drive the controller itself.
The whole board is generated from code.

| File | What |
|---|---|
| `design.py` | **Source of truth:** every part, footprint and net. `python3 design.py` checks the isolation domains |
| `build_board.py` | Placement, custom footprints, rules, keep-outs, pours (KiCad pcbnew API) |
| `build.sh` | Full rebuild: place → Freerouting → import → DRC → isolation check → renders → fab zip |
| `check_isolation.py` | Fails if any trace strays across the isolation barrier |
| `crt_check.py` | Lists courtyard overlaps after placement (`KPY crt_check.py [board]`); v1 had two hairline ones, R4/C4 and U3/K1 |
| `drc_summary.py`, `make_bom.py` | DRC report summary; `bom.csv` |
| `tap-hat.kicad_pcb` | The board. Open it in KiCad to inspect |
| `fab/tap-hat-gerbers.zip` | **Upload this to JLCPCB** (Gerbers + drill files) |
| `renders/top.png`, `renders/bottom.png` | 3D renders |
| `guide/` | The interactive build guide for v2: **[open it](https://andbobsyouruncle.github.io/lawnbreak/hardware/tap-hat/guide/v2/build-guide.html)**. How it's made: `guide/README.md` |

## Versions

- **v1** (fabricated Nov 2026, not published): built and **fully proven**. Every circuit
  has done its job, including transmitting to the controller.
- **v2** (this revision, not fabricated yet): fixes v1's two design errors, and makes assembly easier.
  - **Trimmer footprint corrected** from the Bourns 3362P drawing, and RV1/RV2 moved clear of K1 and U2.
  - **Polarity jumpers SJ1–SJ4 removed:** the polarity is hardwired to the v1 default (signal on +),
    proven on the ME3.
  - **SJ5 replaced by JP1**, a 2-pin header with a jumper cap (TX enable). No soldering to switch it.
  - **J4 threshold test pins** (A, GND, B) under the trimmers, for setting RV1/RV2 with a meter.
  - **D2 LED + R18** light while the relay is energised (LNK2 switched off).
  - **Silkscreen:** "LNK2: BUTTON DOWN", pin numbers 1/5 at J1 and J2 (they count in opposite
    directions), "1 = RED" at J1, and pin-1 dots by the chips.
  - The 100 nF capacitors in the BOM are now the 5.08 mm-lead C322 (v1 got 2.54 mm C320).

## Status (v2, 2026-11-25)

- 65 × 68 mm, 2 layers. The HAT mounting holes and 40-pin header are at the
  standard positions. The extra 12 mm overhangs the Pi's USB-C/HDMI edge.
- 42 parts, 35 nets. All routed by Freerouting.
- **KiCad DRC: no errors, 0 unconnected.** The only warnings are the same as v1's: J2 silk at the
  board edge (intended: the header hangs over it), stock-library notes, and small reference text.
- **Isolation check: 0 traces inside the other domain's area.** The only crossing is the
  DC-DC output pair, through a deliberate window between U3 and U4. There's a
  1.5 mm copper-free gap between the Pi-side GND pour and the port-side P_GND pour.
- Rules: 0.25 mm tracks (Freerouting necks to about 0.19 mm near pads),
  0.2 mm clearance, 0.7/0.35 mm vias. All well within JLCPCB's standard process.

## Ordering (JLCPCB)

**Boards:** upload `fab/tap-hat-gerbers.zip` to JLCPCB: 2 layers, 1.6 mm FR-4, quantity 5, any colour, and
**Surface Finish: LeadFree HASL** (about $1 more; plain "HASL" means leaded). That's what the v1 order used
(see the journal, 2026-11-16): easy to hand-solder and RoHS-ready for kits. No assembly service is needed:
every part is through-hole.

Lead, for kits: the boards (LeadFree HASL) and the Mouser/Adafruit parts are lead-free. The Amazon packs
(relay, headers, XH kit, 2N3904, 1N4148) are unconfirmed. The owner's 63/37 solder is leaded, so kits should
recommend lead-free solder (iron at about 350–370 °C).

**JLCPCB DFM check (v2, 2026-11-25):** 0 danger and 3 harmless warnings. The full report is
`fab/jlcdfm-report-v2.pdf`.
- *Pth without pad* ×8: the 4 mounting holes. They're unplated on purpose and counted once per side.
- *Silkscreen to pad* 0.17 mm ×1: above the 0.15 mm design minimum, and JLC trims silk off pads anyway.
- *Solder mask opening exposing trace* 0.13 mm ×1 (bottom): a trace runs close to one pad's mask
  opening. At worst a little solder creeps onto it. Normal amounts of solder are fine.

**Parts:** the Mouser order includes the v2 additions: the LED (check that
the LTL-4231 part number is in stock; any 3 mm red LED works), the header strip and the jumper caps.
`bom.csv` (here) lists every part by reference, including the ones from Amazon and the Adafruit
breakouts. A spare set of the cheap parts is worth it: the Mouser list already has spares of every chip
and 10 of each resistor.

**Build:** follow the v2 build guide, `guide/v2/build-guide.html`.

## Check before (or right after) ordering

v1 confirmed the relay contacts, the breakout pad positions and every other footprint except the
trimmer, which v2 corrects from the manufacturer's drawing. Rule from v1: **any footprint still marked
UNVERIFIED in `docs/pcb/mechanical-refs.md` blocks the order.**

## Assembly order (shortest parts first)

Parts go in from the top, and you solder on the bottom. Clamp the board by two edges in the
rotating board holder (Velleman VTHH6) and flip it without unclamping. Before flipping, put a
small blob of poster putty (Fun-Tak) on top of each tall part to hold it against the board.
For each batch of parts:

1. Insert the batch from the top.
   - **Wire-leaded parts** (resistors, diodes, caps, Q1): splay the leads about 30° on the bottom
     so they can't fall out.
   - **Short-pin parts** (sockets, headers, connectors, relay, trimmers): don't bend these. Hold them
     with masking tape, or lay a piece of card over them and flip the board and the card together.
2. **Tack one pin**, check the part sits flat, and reheat that pin to adjust if needed. Then solder the rest.
3. Trim the leads flush with the cutters.

Batches:
- Resistors and diodes.
- DIP sockets: tack two opposite corners first.
- Caps, Q1, LED D2 (flat side = cathode, matches the silk), trimmers.
- Header pins J4 (3) and JP1 (2): short pins down, tack one pin and check they stand straight.
- XH connector and right-angle header.
- Breakouts: headers into the breakout first, then the breakout into the HAT.
- Relay.
- **2×20 female header last, on the bottom.** Insert it from the bottom and solder its pins on
  the top, between the parts. To keep it square, plug it onto the powered-off Pi with the
  standoffs fitted while you tack the corner pins.

## Assembly notes

- **Solder the 2×20 female header on the BOTTOM** (the side with the "RAINBIRD
  TAP HAT" text). Everything else goes on the top.
- Use **sockets** for U2–U5 and insert the chips last. Note that U5 faces the
  opposite way from U3/U4: match the chip's dot to the silkscreen dot or the socket notch.
- Breakouts A1 (ADC) and A2 (isolator): solder male headers to the breakout,
  then the breakout to the HAT, component side up.
- Resistors stand upright (2.54 mm footprint): bend one lead over the top.
- **Trim all leads flush on the bottom.** The HAT sits about 11 mm above the Pi.
- **JP1 (TX):** leave the cap **OFF** while the LNK2 is fitted. Fit it only when the Pi
  talks to the controller itself, with the LNK2 removed.
- **J4 (THRESH):** meter black on GND, red on A to set RV1 (about 0.55 V), then on B to set
  RV2 (about 1.6 V).
- Relay logic: GPIO17 low (and the Pi's boot default) = relay off = LNK2
  powered. GPIO17 high = LNK2 off, and D2 lights.

## Rebuild

```
./build.sh
```

Needs KiCad 10 in `~/Applications/KiCad`, Java 25+ (`brew install openjdk`) and
Freerouting 2.5.0 in `~/Applications/freerouting/`. Routing isn't perfectly
deterministic, so traces can differ between runs. The DRC and isolation checks
run every time.
