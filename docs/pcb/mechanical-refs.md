# Mechanical / footprint reference data — Rainbird Pi HAT

Compiled 2026-11-15. All dimensions in mm. "VERIFIED" = taken directly from a manufacturer
CAD file / datasheet that was downloaded and read. "UNVERIFIED" = could not be confirmed from a
primary source; check before drilling.

Conventions used below:
- **Eagle coordinates** (Adafruit boards): origin (0,0) = lower-left corner of the board outline,
  +X right, +Y **up**, viewed from the top (component side). KiCad uses +Y **down**, so to
  convert: `x_kicad = x_eagle`, `y_kicad = H - y_eagle` (H = board height), or simply mirror Y.
- When a breakout is mounted component-side-up on the HAT via pins, its pad pattern on the HAT
  is the same top-view pattern given here (no mirroring).

---

## 1. Adafruit ISO1540 Bidirectional I2C Isolator — STEMMA QT (product 4903)

Sources:
- Board file: https://github.com/adafruit/Adafruit-ISO1540-PCB — `Adafruit ISO1540.brd`
  (Eagle 9.x XML; parsed directly, `main` branch).
  Raw: https://raw.githubusercontent.com/adafruit/Adafruit-ISO1540-PCB/main/Adafruit%20ISO1540.brd
- Product page: https://www.adafruit.com/product/4903

### Outline (VERIFIED, .brd layer 20)
- **25.40 x 17.78** (1.0" x 0.7"), all four corners rounded **R = 2.54**.
- Origin = lower-left corner; outline spans x 0…25.40, y 0…17.78.

### Mounting holes (VERIFIED) — 4x `MOUNTINGHOLE_2.5_PLATED`
Drill **2.5**, plated pad Ø 3.2 (M2.5).

| Hole | X | Y |
|---|---|---|
| LL | 2.54 | 2.54 |
| LR | 22.86 | 2.54 |
| UL | 2.54 | 15.24 |
| UR | 22.86 | 15.24 |

### Through-hole header pads (VERIFIED)
All pads: drill **1.0**, round pad Ø 1.778, pitch 2.54. Two 1x4 rows.

**Side 1 — JP1, bottom row, y = 2.54** (Eagle part `1X04_ROUND`, rot R180, so pad 1 is on the right)

| X | Y | Eagle pad # | Net | Silk |
|---|---|---|---|---|
| 8.89 | 2.54 | 4 | VCC1 | VCC |
| 11.43 | 2.54 | 3 | SCL1 | SCL |
| 13.97 | 2.54 | 2 | SDA1 | SDA |
| 16.51 | 2.54 | 1 | GND1 | GND |

**Side 2 — JP2, top row, y = 15.24** (rot R0, pad 1 on the left)

| X | Y | Eagle pad # | Net | Silk |
|---|---|---|---|---|
| 8.89 | 15.24 | 1 | VCC2 | VCC |
| 11.43 | 15.24 | 2 | SCL2 | SCL |
| 13.97 | 15.24 | 3 | SDA2 | SDA |
| 16.51 | 15.24 | 4 | GND2 | GND |

Left-to-right order is the same on both rows: **VCC, SCL, SDA, GND**. Row-to-row spacing
12.70 (5 x 2.54).

### Side identification (VERIFIED)
- **Side 1** = bottom row (y = 2.54) + left STEMMA QT (CONN3 at x = 2.54). ISO1540 pins 1–4
  (VCC1, SDA1, SCL1, GND1). The Pi / controller connects here.
- **Side 2** = top row (y = 15.24) + right STEMMA QT (CONN4 at x = 22.86). ISO1540 pins 5–8.
  The isolated I2C devices connect here.
- Product page: "Side 1 is the bottom row of pins and the left STEMMA QT connector" (text
  reading normally). Both sides must be powered separately; 3.0–5.5 V each.

### Pull-ups (VERIFIED, .brd nets + product page)
- **Side 1:** R1 (10K 4x0603 array) — SDA1 and SCL1 each pulled up 10K to VCC1.
- **Side 2:** R2 (10K 4x0603 array) — SDA2 and SCL2 each pulled up 10K to VCC2.
- The 4th resistor in each array drives that side's green power LED (D2 on side 1, D1 on side 2).
- The board file has **no solder jumpers** to disconnect the pull-ups or LEDs (cut traces if needed).
- Note: Pi GPIO2/3 already have ~1.8K pull-ups on the Pi, in parallel with the 10K on side 1.

---

## 2. Adafruit ADS1115 16-bit ADC — STEMMA QT (product 1085)

Sources:
- Board file: https://github.com/adafruit/ADS1X15-Breakout-Board-PCBs —
  `Adafruit ADS1115 ADC STEMMA QT.brd` (last commit 2022-06-29), parsed directly.
  Raw: https://raw.githubusercontent.com/adafruit/ADS1X15-Breakout-Board-PCBs/master/Adafruit%20ADS1115%20ADC%20STEMMA%20QT.brd
- Product page: https://www.adafruit.com/product/1085 — "As of June 22, 2022 - we've updated this
  breakout to be STEMMA QT compatible"; a Jan 2023 change was silkscreen-only ("both are identical
  other than the fancy silkscreen"). Product dimensions 25.4 x 17.8 x 4.6.
- Pinout guide: https://learn.adafruit.com/adafruit-4-channel-adc-breakouts/pinouts

> **The current 1085 does NOT have a single 10-pin header.** The STEMMA QT revision has
> **two 1x6 rows (12 pins)**. The 10-pin legacy layout is given below only for reference.

### Outline (VERIFIED) — same as ISO1540
- **25.40 x 17.78**, corners **R = 2.54**, origin lower-left.

### Mounting holes (VERIFIED) — 4x drill **2.5**, plated pad Ø 3.2
(2.54, 2.54), (22.86, 2.54), (2.54, 15.24), (22.86, 15.24). Identical to ISO1540.

### Header pads (VERIFIED) — drill **1.0**, pad Ø 1.778, pitch 2.54

**Digital side — JP2, bottom row, y = 2.54**

| X | Y | Pad # | Net | Silk |
|---|---|---|---|---|
| 6.35 | 2.54 | 1 | VCC | VIN (2–5 V) |
| 8.89 | 2.54 | 2 | GND | GND |
| 11.43 | 2.54 | 3 | SCL | SCL |
| 13.97 | 2.54 | 4 | SDA | SDA |
| 16.51 | 2.54 | 5 | ADDR | ADDR |
| 19.05 | 2.54 | 6 | ALERT | ALRT |

**Analog side — JP1, top row, y = 15.24**

| X | Y | Pad # | Net | Silk |
|---|---|---|---|---|
| 6.35 | 15.24 | 1 | AVDD | A+ (VIN via ferrite, OUTPUT) |
| 8.89 | 15.24 | 2 | AIN3 | A3 |
| 11.43 | 15.24 | 3 | AIN2 | A2 |
| 13.97 | 15.24 | 4 | AIN1 | A1 |
| 16.51 | 15.24 | 5 | AIN0 | A0 |
| 19.05 | 15.24 | 6 | AGND | A- (GND via ferrite, OUTPUT) |

Note analog inputs run **A3, A2, A1, A0 left-to-right** (A0 is nearest the right edge).

### On-board passives (VERIFIED from nets)
- R1 10K array: SCL→VCC, SDA→VCC, ALERT→VCC (pull-ups), **ADDR→GND 10K pull-down**
  (default address 0x48). SJ1 (back, "A0") bridges ADDR to VCC → 0x49.
- SJ2 (closed by default) = power-LED cut jumper. Two STEMMA QT connectors at x = 2.667 and
  x = 22.733, y = 8.89.

### Legacy (pre-June-2022) 10-pin ADS1115 board — reference only
Source: `Adafruit_ADS1115_16Bit_I2C_ADC.brd`, same repo
(https://raw.githubusercontent.com/adafruit/ADS1X15-Breakout-Board-PCBs/master/Adafruit_ADS1115_16Bit_I2C_ADC.brd).
- Outline 27.94 x 17.145 (x 0…27.94, y −0.127…17.018), corners R 2.54.
- 2 mounting holes, drill 2.5: (2.54, 14.478), (25.40, 14.478).
- 1x10 row at y = 1.778, drill 1.0, x = 2.54 VDD, 5.08 GND, 7.62 SCL, 10.16 SDA, 12.70 ADDR,
  15.24 ALRT, 17.78 A0, 20.32 A1, 22.86 A2, 25.40 A3 (silk order VDD-GND-SCL-SDA-ADDR-ALRT-A0-A1-A2-A3).

---

## 3. HK19F-DC5V-SHG relay (DPDT, 8 pins)

**Manufacturer correction:** HK19F is a **HUIKE (Ningbo Keke New Era)** part, also documented
by Ever-way — **not Hongfa**. Hongfa's DPDT equivalents use HF/HFD prefixes.

Sources:
- HUIKE spec (LCSC-hosted): https://atta.szlcsc.com/upload/public/pdf/source/20160810/1470822729896.pdf
  (LCSC C54512 = HK19F-DC5V-SHG(Y): https://www.lcsc.com/product-detail/C54512.html)
- Ever-way HK19F datasheet (copy): https://components101.com/sites/default/files/component_datasheet/HK19F-12V%20DPDT%20Relay%20Datasheet.pdf
- Omron G5V-2 datasheet (copy): https://www.ece.nus.edu.sg/ee3032/html/Common/Omron_G5V-2_Relay.pdf

### Part number decode (VERIFIED, both datasheets)
HK19F - DC5V - **S** (plastic sealed) **H** (0.2 W coil) **G** (RoHS). No contact-form letter = 2C (DPDT).

### Body (VERIFIED)
- **20.2 L x 10.0 W x 12.0 H** (above board), pins 3.5 long. Tolerance >5 mm: ±0.4.
- First pin column ~1.2 from the coil-end of the body (Ever-way drawing "1.2").

### Pin grid (VERIFIED, both datasheets; PCB-layout tolerance ±0.1)
- Two rows **7.62** apart. Along each row: **7.62, 5.08, 5.08** (positions 0, 7.62, 12.70, 17.78).
- Holes **8 x Ø1.0** (Ever-way "8-Ø1"). Pins approx 0.4 thick (UNVERIFIED pin section).

Top-view coordinates, pin 1 at origin (matches the KiCad G5V-2 footprint orientation):

| Pin | X | Y | Function |
|---|---|---|---|
| 1 | 0 | 0 | Coil |
| 16 | 7.62 | 0 | Coil |
| 4 | 0 | 7.62 | COM, pole A |
| 13 | 7.62 | 7.62 | COM, pole B |
| 6 | 0 | 12.70 | NC, pole A |
| 11 | 7.62 | 12.70 | NC, pole B |
| 8 | 0 | 17.78 | NO, pole A |
| 9 | 7.62 | 17.78 | NO, pole B |

- Pin numbers 1/4/6/8 and 16/13/11/9 are VERIFIED (Ever-way wiring diagram, bottom view; same
  DIP-16-style numbering as Omron G5V-2).
- Coil = 1–16, COM = 4/13 are consistent across sources. **NC=6/11, NO=8/9 is VERIFIED for
  Omron G5V-2** (Omron diagram + KiCad `Relay:G5V-2` symbol: filled/closed contact on 6 and 11).
  For HK19F the wiring diagram image is too small to confirm NC vs NO independently →
  **UNVERIFIED for HK19F; buzz one relay with a meter before committing.**
- Warning: components101.com renumbers the HK19F pins 1–8 sequentially (non-manufacturer
  numbering). Do not use that numbering with the KiCad footprint.
- Coil is non-polarized (no internal diode shown) → add a flyback diode.

### Coil @ 5 V, 0.2 W "H" version (VERIFIED)
- Resistance **125 Ω ±10%** → **40 mA** nominal (HUIKE table: 5 VDC 29.9/40/72 mA for 0.15/0.2/0.36 W).
- Pull-in ≤ 3.75 V (Ever-way, 75%) / ≤ 4.0 V (HUIKE, 80%). Drop-out ≥ 0.5 V. Max 6.5 V (130%).
- Operate ≤ 6 ms, release ≤ 4 ms.
- Contacts: 1 A 125 VAC / 2 A 30 VDC (Ever-way); HUIKE spec says 1 A 24 VDC. Coil–contact
  dielectric 1000 VAC/1 min; open contacts 550–600 VAC.

### Omron G5V-2 compatibility (VERIFIED for footprint)
- Omron G5V-2: 20.5 max x 10.1 max x 11.5 max; same 8-pin 1/4/6/8/9/11/13/16 layout, 2.54 grid,
  **8 x Ø1.0 holes**, same 7.62 row / 7.62-5.08-5.08 spacing → **footprint-compatible**.
- Coil current differs: G5V-2 standard 5 V = 50 Ω/100 mA; G5V-2-H 70 Ω/72 mA; G5V-2-H1 167 Ω/30 mA.
  Size the driver for the worst case if parts may be substituted.

### KiCad footprint
- **`Relay_THT:Relay_DPDT_Omron_G5V-2`** (exists on current KiCad GitLab master). Pads match
  the table above exactly. **Its drill is 0.7 mm**, smaller than the Ø1.0 both datasheets
  specify → copy it into a project library and set drill to **1.0** (pad ~1.8).
- Symbol: `Relay:G5V-2`. No HK19F-specific footprint in the stock library.

---

## 4. RECOM RB-0505S (SIP-7, 1 W unregulated isolated DC/DC)

Source: RECOM RB series datasheet REV 1/2019 — https://recom-power.com/pdf/Econoline/RB.pdf

### Pins (VERIFIED)
SIP-7 body, **5 pins fitted: 1, 2, 4, 5, 6** (positions 3 and 7 empty).

| Pin | Single (RB-0505S) | Position along row |
|---|---|---|
| 1 | +Vin | 0 |
| 2 | −Vin | 2.54 |
| 4 | NC (pin present, not connected) | 7.62 |
| 5 | −Vout | 10.16 |
| 6 | +Vout | 12.70 |

- Pitch **2.54**. Pin 1 is **2.0** from the body end (pin-1 dot on the case).
- Pin section **0.51 (+0.10/−0.05) x 0.25 ±0.05**, length 4.10.
- **Recommended hole Ø 1.00 (+0.15/−0)**.
- Pin row offset across the 6.0 thickness: **1.27** from one long face (read from drawing;
  it appears to be the face opposite the marking — UNVERIFIED which face).

### Body (VERIFIED)
**19.6 L x 6.0 W x 10.2 H**. Tolerances: xx.x ±0.5, xx.xx ±0.25. Weight 2.2 g.

### Electrical (VERIFIED)
- 5 V in (±10%) → 5 V / 200 mA. Efficiency 70–78%. Max capacitive load 2200 µF.
- **Minimum load 0%**, but Note 5: below 10% load "specifications may not be met"; the
  deviation-vs-load graph shows the 0505 output rising to roughly +10% at 10% load and higher
  toward no load. Add a small preload if the downstream load is ~0.
- **Isolation: 1 kVDC tested 1 s / rated 500 VAC 1 min** (standard). `/H` suffix: 2 kVDC /
  1 kVAC. Isolation resistance 10 GΩ, capacitance 20–75 pF. Insulation grade: basic (IEC/EN60950-1).
- Short-circuit protection only 1 s on the standard part (`/P` = continuous).
- Ripple 100 mVp-p max (20 MHz BW). Operating −40…+85 °C.

### KiCad footprint
- No RECOM RB footprint in the stock `Converter_DCDC` library (GitLab master checked).
- Geometric match: **`Converter_DCDC:Converter_DCDC_Murata_NMAxxxxSC_THT`** has pads 1,2,4,5,6
  at 0/2.54/7.62/10.16/12.70 — same positions — but **drill 0.7** and Murata's pin functions/
  silkscreen. Copy it and set drill **1.0**, fix courtyard to 19.6 x 6.0. (TRACO TEA1/TBA1-xxxxE
  footprints lack pin 5 — do not use.)

---

## 5. Raspberry Pi HAT mechanical

Sources:
- Original HAT spec drawing: https://github.com/raspberrypi/hats/blob/master/hat-board-mechanical.pdf
  (raw: https://raw.githubusercontent.com/raspberrypi/hats/master/hat-board-mechanical.pdf)
- HAT+ specification (2024-12-05): https://datasheets.raspberrypi.com/hat/hat-plus-specification.pdf
- KiCad official template (cross-check): https://gitlab.com/kicad/libraries/kicad-templates/-/blob/master/Projects/RaspberryPi-HAT/RaspberryPi-HAT.kicad_pcb

Origin below = **lower-left board corner, header along the TOP edge, +Y up, top view**.
(KiCad Y-down form in brackets: origin top-left, header along the top.)

### Board (VERIFIED)
- **65 x 56** (through-hole GPIO header) or 65 x 56.5 (SMT header).
- Corner radius **R = 3.0**.

### Mounting holes (VERIFIED)
- 4 x M2.5, **drill 2.75 ±0.05**, ideally **non-plated**; if plated, must be electrically isolated
  (not GND).
- Keep-out land **Ø 6.2 min** (isolated copper or bare board).
- Centres: (3.5, 3.5), (61.5, 3.5), (3.5, 52.5), (61.5, 52.5) — i.e. 58 x 49 apart, 3.5 from the
  edges. [KiCad Y-down: (3.5,3.5), (61.5,3.5), (3.5,52.5), (61.5,52.5) — symmetric.]

### 40-pin header (VERIFIED: drawing + KiCad template)
- Header centre at x = 3.5 + 29 = **32.5**, on the hole line y = **52.5**.
- **Pin 1 = (8.37, 51.23)**, pin 2 = (8.37, 53.77), pin 39 = (56.63, 51.23), pin 40 = (56.63, 53.77).
  Odd pins = inner row; even pins (5 V on 2/4) = row nearest the board edge.
  [KiCad Y-down: pin 1 = (8.37, 4.77), pin 2 = (8.37, 2.23).]
- KiCad template places `Connector_PinSocket_2.54mm:PinSocket_2x20_P2.54mm_Vertical` on
  **B.Cu** at (8.37, 4.77) from the top-left corner, rotation −90°. Copy that placement.

### Cut-outs / keep-outs (VERIFIED, original HAT drawing; recommended, not mandatory)
- Camera flex slot: **2 wide x 17 long**, centre x = **45**, centre y = **11.5** (slot spans y
  3.0…20.0), R 1 ends.
- Display flex cut-out: on the left edge, **5 deep x 17 tall**, spanning y 19.5…36.5, inner
  corners R 1.
- PoE header (Pi 3B+/4) and Pi 5 PoE: HAT+ fig. 4 shows them at x = 3.5 + 58 = 61.5 (in line with
  the right-hand holes), y = 3.5 + 42.86 = 46.36 (Pi 4) and y = 3.5 + 6 = 9.5 (Pi 5). These are
  reference points read from the drawing; **header footprint size UNVERIFIED**. Keep clear
  of tall parts there, or check the Pi 4/5 mechanical drawings.

### Height / standoffs
- Original HAT spec gives **no** height figure.
- The common legacy stack is a 2x20 female header (~8.5 body) on the HAT bottom over the Pi's
  male header, with **~11 mm standoffs**. **UNVERIFIED**: this figure comes from common practice,
  not from the spec. Measure your actual socket (body height + Pi header plastic ≈ 2.5).
- **HAT+ spec (VERIFIED):** to clear the Pi 5 Active Cooler, use "at least 15mm board-to-board
  spacers; 16mm spacers are ideal". Use larger spacers if the HAT has bottom-side parts. A 15–16 mm
  stack needs a tall/stacking header; a standard female socket will not reach.
- Bottom-side parts on this HAT (the socket, and any THT pins) must clear the Pi's components.
  This matters for the relay pins (3.5) and the DC/DC pins (4.1).

### Electrical rules that affect layout (VERIFIED, HAT+ spec)
- ID EEPROM on ID_SD/ID_SC (pins 27/28, GPIO0/1) with 3.9K pull-ups to 3V3; nothing else on those pins.
- EEPROM WP to a test point, 1K pull-up to 3V3. Recommended part: onsemi CAT24C32.
- Must tolerate the STANDBY state (5 V present, 3.3 V off).

---

## 6. Standard KiCad footprints (names VERIFIED on KiCad GitLab master, kicad-footprints)

| Part | KiCad footprint | Key geometry (from the .kicad_mod) | Notes |
|---|---|---|---|
| DIP-8 300 mil socket | `Package_DIP:DIP-8_W7.62mm_Socket` (or `..._Socket_LongPads`) | rows 7.62 apart, 2.54 pitch, drill 0.8, pad 1.6 | |
| 2N3904 (onsemi 2N3904BU) | `Package_TO_SOT_THT:TO-92_Inline` | pads 1/2/3 at 0/1.27/2.54, drill 0.75 | **onsemi: 1 = Emitter, 2 = Base, 3 = Collector** (VERIFIED, 2N3904/D Rev 3, Oct 2024). 2N3904BU = bulk, straight leads, CASE 135AN, lead pitch 1.27. Use symbol pin map E-B-C (e.g. `Q_NPN_EBC`). `TO-92_Inline_Wide` = 2.54 pitch, needs formed leads. Datasheet: https://www.onsemi.com/download/data-sheet/pdf/2n3904-d.pdf |
| 1N4148 DO-35 | `Diode_THT:D_DO-35_SOD27_P7.62mm_Horizontal` (or `_P10.16mm_`) | pads at 0 / 7.62, drill 0.8 | pad 1 = cathode (band) |
| Bourns 3362P trimmer | **No `Potentiometer_Bourns_3362P` in stock KiCad** (listing checked) | Bourns: 3 pins Ø 0.46; pins 1 & 3 are 5.08 apart in one row, wiper pin 2 centred between them and offset 2.54; body 6.60 x 6.99, 4.88 tall. 1 = CCW, 2 = wiper, 3 = CW | Same 3-pin triangle as `Potentiometer_THT:Potentiometer_Vishay_T73YP_Vertical` (1 (0,0), 2 (2.54,−2.54), 3 (0,−5.08), drill 0.8). **v1 used a borrowed body outline that was wrong; the body position is now VERIFIED from the Bourns 3362P drawing (see item 5 below).** Datasheet: https://www.bourns.com/docs/Product-Datasheets/3362.pdf |
| JST XH 5-pin vertical | `Connector_JST:JST_XH_B5B-XH-A_1x05_P2.50mm_Vertical` | **2.50 pitch (not 2.54)**, drill 0.95 | |
| 1x5 right-angle header | `Connector_PinHeader_2.54mm:PinHeader_1x05_P2.54mm_Horizontal` | drill 1.0, pad 1.7 | |
| 2x20 female socket, bottom side | `Connector_PinSocket_2.54mm:PinSocket_2x20_P2.54mm_Vertical` on **B.Cu** | drill 1.0, pad 1.7 | Place as in the KiCad HAT template (section 5). The socket footprint's pin-2 column is at −2.54 X in its own frame, so check that pin 2 lands on the board-edge row after flipping. |

---

## Open items / UNVERIFIED summary
Status after the v1 build (2026-11-24/25). The rule from v1: an item still UNVERIFIED here blocks a board order.

1. ~~HK19F NC/NO pin assignment~~ **VERIFIED by v1:** with the coil off, the LNK2 is powered through the
   contacts assumed to be NC (6/11), and it turns off when GPIO17 energises the coil.
2. ~~RB-0505S offset face~~ **VERIFIED by v1:** it fitted the footprint and supplies the isolated 5 V.
3. ~~HAT standoff height~~ **VERIFIED by v1:** the HAT sits on the Pi with the female header as designed.
4. PoE header outlines: still only reference points. Not relevant: no PoE HAT is used.
5. ~~Bourns 3362P body position~~ **VERIFIED from the Bourns datasheet drawing (2026-11-25)**, after it
   was found wrong on the v1 board (the body sat further from pin 2 than the silk outline; RV2 hit U2's
   socket). The pin-1/3 row is 3.53 from the body edge away from pin 2. Fixed in `fp_trim()`. On the v2 board,
   RV2 moved 1.5 mm and RV1 0.5 mm, so the real bodies clear U2, K1 and the mounting hole.
6. ~~ADS1115 pad positions~~ **VERIFIED by v1:** the breakout fitted and reads correctly over I2C.

Nothing UNVERIFIED blocks the v2 order. The parts new in v2 use stock KiCad footprints: 2.54 mm pin headers and
a 3 mm LED.
