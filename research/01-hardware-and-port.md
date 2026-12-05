# 01 - LNK2 module hardware and the controller accessory port

Research date: 2026-11-15. Scope: the physical and electrical side of the Rain Bird LNK / LNK2 WiFi module and the 5-pin accessory port on the ESP-ME3 (and ESP-TM2 / ESP-Me). Firmware and cloud topics are covered in `03-firmware-and-local-api-status.md`. The `sjwright/rainbird-esphome` repo is covered in `05-rainbird-esphome-prior-art.md`, and this file cites it only for port facts.

Confidence tags:
- **VERIFIED**: stated in an official Rain Bird document, or confirmed by two or more independent sources.
- **REPORTED**: from a single community source (forum post or hobby repo). It is plausible but has not been checked independently.
- **INFERRED**: my own reasoning from the facts above.

---

## 1. Summary of key findings

1. **The "proprietary handshakes and HTTPS/encryption" claim is mostly wrong at the port level.** HTTPS and encryption sit between the LNK2 and Rain Bird's cloud and app. The controller link is a low-speed, opto-isolated serial line. The one real obstacle, a challenge/response handshake, has been reverse-engineered publicly. The open issue is whether the ESP-ME3 uses the same transform as the ESP-TM2 (see section 2.6).
2. **The port is a 5-pin, 2.54 mm header** (VERIFIED for "5 pin" from Rain Bird manuals; 2.54 mm pitch and JST-XH fit are REPORTED). The controller supplies about 24 VAC on pins 1 and 5. Pin 3 is a common return, and pins 2 and 4 are the two data lines (controller TX and controller RX). REPORTED by two independent community sources, one on the ESP-TM2 and one on the ESP-ME3. Rain Bird rates the LNK2 at "24-25.5 VAC 50-60Hz 0.1 A" (VERIFIED).
3. **The LNK2 is an ESP32 board.** The ESP-ME3 teardown found an ESP32-WROOM-32D (ESP32-D0WD rev 1.1), two Vishay VO617A optocouplers (one per data line), and a non-isolated buck regulator (U1 plus a 10 µH L1) running from the 24 VAC. The ESP32 flash is AES-encrypted. All of this is REPORTED from one teardown. Rain Bird's spec sheet does confirm WiFi 802.11b/g/n plus BLE 4.0, a PCB antenna with 3.7 dBi gain, and 19.90 dBm maximum power, which is consistent with an ESP32 (VERIFIED spec; chip identity REPORTED).
4. **On the ESP-ME3 specifically, the link is plain UART: 9600 baud, 8N1, idle-high, 3.3 V logic on the module side.** Frames are `1C len 00 payload crc8 1D`, with CRC-8 polynomial 0x07, init 0x00, and `1B`-escape byte stuffing. REPORTED from a single source, forum user adidooo, Home Assistant community post #16, 2026-11-06. The ESP-TM2 instead uses 2400 bit/s Manchester with an `F5` preamble and an additive checksum (REPORTED, sjwright). **The controller families do not share a link layer**, although they appear to share the higher-level SIP command set used by pyrainbird.
5. **Someone has already driven an ESP-ME3 directly from an ESP32**, using two PC817C optocouplers, a 220 Ω resistor and a 1 kΩ resistor (REPORTED, adidooo). That person got replies to opcodes such as `02` (model) and `0B` but could not reproduce the `06`/`86` and `07`/`87` handshake. A second poster, biggestchungus (post #18), then published the handshake transform: a 32-bit LFSR with mask `0x80718611`, 13 steps. That transform has been confirmed to work on the ESP-TM2 (sjwright, 2026-11-13) but has **not yet been confirmed on the ESP-ME3**.
6. **Isolation matters.** The LNK2's data lines are opto-isolated, but its ESP32 ground is tied to the rectified 24 VAC. COM (pin 3) is neither earth nor one leg of the 24 VAC. Use a floating or isolated instrument (REPORTED).
7. **FCC:** The original LNK (gen 1, F55000) contains Rain Bird module **940-0132, FCC ID 2AGQP-F5500** (granted 2016-03-17, 2412–2462 MHz) and IFETEL RCPRA9416-0879. VERIFIED from the gen-1 LNK manual plus FCC listings. **I could not find a separate FCC ID for the LNK2 (F55005).** It most likely relies on the Espressif module's modular grant (INFERRED). fccid.io and fcc.report blocked automated access, so I could not read the internal-photo exhibits.
8. **Other devices on the same port:** the LIMR remote receiver, through the "LIMR Receiver Quick Connect harness" (LIMRQC530 / F43530, "5 Pin Connectors"), and a third-party ITS "Rain Bird to Rain Master ProMax" adapter that "Connects to Rain Bird Remote Port 5 or 6 pin" and "Powers Through Controllers Transformer". Both are VERIFIED as existing. Their protocol is unknown.

**Bottom line for the project (INFERRED):** A drop-in ESP32 board for the ESP-ME3 is electrically simple: two optocouplers, a 24 VAC-to-3.3 V supply, and a 5-pin 2.54 mm connector. Every published electrical and protocol detail comes from community reverse engineering done in October and November 2026, and the ESP-ME3 details rest on one person's captures. The first hardware task is to reproduce adidooo's measurements on our own ESP-ME3 and confirm that the handshake transform works on it.

---

## 2. Detailed findings

### 2.1 What Rain Bird officially says about the port

| Fact | Status | Source |
|---|---|---|
| ESP-ME3 feature table: "Accessory Port Yes (5 pin)" | VERIFIED | ESP-ME3 Advanced User Manual (rainbird.com/media/8675) |
| ESP-ME3: "A 5 pin accessory port is available for Rain Bird approved external devices, including: LNK WiFi Module; LIMR Receiver Quick Connect harness" | VERIFIED | same |
| ESP-TM2: "Remote accessory port for Rain Bird approved accessory devices"; "compatible with Rain Bird's LIMR ... and have a 5-pin accessory port to communicate with Rain Bird approved expansion accessories" | VERIFIED | ESP-TM2 Tech Spec D41348 (rainbird.com/media/4667) |
| ESP-Me (gen 1): "Use only Rain Bird approved devices with 5 pin accessory port. Unapproved devices may damage controller and void warranty." "The front panel provides a port for the use of external devices, such as the Rain Bird LIMR Remote." | VERIFIED | ESP-Me Advanced User Manual (man_ESP-Me_en.pdf) |
| ESP-2WIRE: the port is called the "Remote Accessory port, located on back of the controller interface panel" | VERIFIED | ESP-2WIRE User Manual (rainbird.com/media/16873) |
| The port is on the removable front panel, which holds the controller MCU and can run detached on a 9 V battery | VERIFIED (detached 9 V programming is in the ME3, Me and 2WIRE manuals; the port being on the panel is in the Me and 2WIRE manuals) | manuals above |
| ESP-Me units built before about Nov 2016 need a replacement "WiFi Enabled" front panel (639340) to work with LNK | REPORTED (retailer listing; Rain Bird LNK2 docs say ESP-Me units "manufactured after November 2, 2016") | plumbersstock.com; retailer pages |
| Rain Bird's own name for the port is "accessory port" or "Remote Accessory port", not "SmartPort" | VERIFIED | manuals above |
| LNK2 compatible controllers: ESP-ME3, ESP-ME, ESP-TM2, ESP-RZXe, ESP-LXME2, ESP-LXIVM | VERIFIED | LNK2 Tech Spec (rainbird.com/media/14559) |
| ESP-ME3 transformer: input 120 VAC; "Output: 25.5VAC 1A" | VERIFIED | ESP-ME3 Tech Spec (rainbird.com/media/8680) |
| ESP-TM2 transformer: "Output: 1A at 24VAC" (US); international 1 A / 0.65 A at 24 VAC | VERIFIED | ESP-TM2 Tech Specs (media/4667, media/15798) |

Rain Bird publishes **no pinout, voltage levels, or protocol** for the port.

### 2.2 LNK2 module: official specs

From the LNK2 Technical Specifications (rainbird.com/media/14559), VERIFIED:
- Electrical: **24–25.5 VAC, 50–60 Hz, 0.1 A**. The module runs from the controller's AC, not a DC rail.
- WiFi: 2.4 GHz 802.11 b/g/n, channels 1–11 only. **Bluetooth v4.0 BLE**.
- Max RF power 19.90 dBm. Band 2402–2480 MHz. **PCB antenna, 3.7 dBi**.
- Dimensions: 1.13" W x 1.83" H x 0.48" D.
- Certifications include "FCC Part 15c" and "ISED RSS-247". No FCC ID is printed in the spec sheet.
- "The LNK2 WiFi Module shall connect directly to the accessory port featured on compatible controllers."

Original LNK (gen 1, LNKWIFI, F55000), from its Tech Spec (rainbird.com/media/4693), VERIFIED:
- "24VAC(RMS) 50/60Hz; 55mA max". Same dimensions as the LNK2. Same accessory-port connection.
- The gen-1 manual (rainbird.com/media/4429) says: "Este producto contiene un módulo aprobado, n.° de modelo 940-0132, n.° de IFETEL RCPRA9416-0879", which translates to "This product contains an approved module, model no. 940-0132, IFETEL no. RCPRA9416-0879". It also specifies a 35 mm RF separation distance.

### 2.3 FCC / ISED filings

- **Rain Bird grantee codes found:** `2AGQP` (Rain Bird Corp., San Diego, one FCC ID), `QVP` (Rain Bird Corporation - Controls Division: rain sensors, battery controller), and `2AAP5` (Rain Bird Corporation, Azusa: e.g. NODERFV30 RF card). VERIFIED that these exist, from fccid.io search listings.
- **FCC ID 2AGQP-F5500**: "940-0132 Module", 2412–2462 MHz, granted 2016-03-17. The filing has a Modular Approval cover letter, user manual, photos, label, and an operational description. The test firm is listed as LS Research (now Laird Connectivity). Matching ISED number: **20936-F5500** ("802.11b/g/n WLAN Module"). The module model 940-0132 matches the gen-1 LNK manual text, so this is the **gen-1 LNK radio module**. VERIFIED by cross-matching the module number.
- One search snippet attributes a Broadcom BCM4390 to this module. I could not open the page, so this is **REPORTED only and unverified**. Gen-1 LNK internals are not otherwise documented.
- **LNK2 (F55005): no Rain Bird FCC ID found.** INFERRED: it is a host product built on a pre-certified ESP32-WROOM-32D module. Espressif's modular grant for that module is FCC ID 2AC7Z-ESPWROOM32D; check this against the label on a real unit. The LNK2 spec's "3.7 dBi PCB antenna" figure should also be compared with Espressif's module datasheet.
- **Not obtained:** the internal photos and operational description of 2AGQP-F5500. fccid.io, fcc.report and the FCC EAS site all returned 403 or Cloudflare challenges to automated fetches. Someone with a browser should download them from `https://fccid.io/2AGQP-F5500`. They concern the gen-1 radio module only, not the port interface.

### 2.4 LNK2 board teardown (from the ESP-ME3 investigation)

Source: adidooo, Home Assistant community post #16 (2026-11-06), with an annotated board drawing (Fig. 1). These are REPORTED (single source) unless noted otherwise.
- PCB marking **PWBA 691040**.
- **ESP32-WROOM-32D** module (ESP32-D0WD rev 1.1). Flash is **AES-encrypted** and the key eFuse is read-protected. sjwright independently reports flash encryption on a TM2-side LNK2, so this point is REPORTED by two sources. banoz (post #14) claims an identical-looking unit had readable firmware (unverified).
- LNK2 firmware version 3.97. The controller reported model ID `0x0009` and firmware v2.12.
- **U2 = receive** (controller to module) and **U3 = transmit** (module to controller), both Vishay **VO617A-4** phototransistor optocouplers (CTR 160–320 %). The sjwright WIRE.md, from a TM2 unit, says VO617A-**2**. Either the CTR grade differs between production lots or one of the two readings is wrong. They are electrically interchangeable for this purpose (INFERRED).
- **U1 + L1 (10 µH) = switching regulator** from rectified 24 VAC. It is **not isolated**: the ESP32 ground ties to the rectified AC.
- S1 = pairing button. D3 = status LED. Rain Bird calls it "multi-color", so I infer it is RGB. U5 marked "L9 56" (unidentified). D1 unidentified.
- J1 = 5 pads along one edge. The module plugs into the controller's 5-pin header.
- The LNK2 ESP32 uses **GPIO26 = TX (through U3)** and **GPIO25 = RX (from U2)**. sjwright reports the same GPIO26/GPIO25 assignment on the TM2-side unit, so this is REPORTED by two sources.
- Programming pads (sjwright WIRE.md, castellated edge counted from the connector end): 1 = EN, 4 = GND, 6 = GPIO1 (U0TXD), 7 = GPIO3 (U0RXD), 8 = 3V3, 9 = GPIO0. REPORTED. Reflashing is not useful because of flash encryption.

- Photos of an opened LNK2, both sides (2026-11-29), confirm U2/U3 as VO617A-2 and show the supply: U1 marked what looks like 3630A (LTC3630A), a Würth 10 µH inductor and ceramic capacitors.

### 2.5 Port pinout and measured levels

Two independent sources agree on the pin functions. sjwright measured an LNK2 on an ESP-TM2 with an oscilloscope. adidooo measured an ESP-ME3 with a multimeter and logic analyzer. The SPEC.md idle levels were taken on the ME3. **Overall status: REPORTED (two sources agree on functions; levels from one source).**

| Pin (J1 pad) | Function | ESP-ME3 measurement (adidooo) |
|---|---|---|
| 1 | 24 VAC supply | about 34.5 VAC to COM |
| 2 | **J_TX**: controller TX, data out of the controller into the module, which drives the LED of the module's receive opto | 1.1 V DC with the LNK2 fitted (opto LED lit, current limited inside the controller); 0 V with nothing fitted |
| 3 | **COM**: common return for both data lines | 0 V reference. Not earth and not a 24 VAC leg |
| 4 | **J_RX**: controller RX, data into the controller, pulled up inside the controller; the module's transmit opto pulls it low | 3.2 V DC idle |
| 5 | 24 VAC supply | about 10 VAC to COM |

- Pin 1 to pin 5 measures about 28 VAC on the controller side (REPORTED, SPEC.md). That is consistent with the 25.5 VAC transformer output under light load (INFERRED).
- Connector: **5-pin, 2.54 mm pitch. A JST-XH flylead fits** (REPORTED, sjwright).
- ESP-TM2 levels were not measured, and SPEC.md notes they may differ.
- Pin numbering is from the board drawing: pad 1 is on the left when viewing the component side with J1 at the bottom. **Verify the orientation on our own unit before applying power.**

### 2.6 Link layer per controller family

| | ESP-ME3 | ESP-TM2 |
|---|---|---|
| Physical | UART, **9600 baud 8N1, LSB first, idle-high**, 3.3 V on the module side, non-inverted at the LNK2 ESP32 GPIOs | **Manchester, 2400 bit/s**, 208/416 µs pulses, MSB first, idle-low between frames |
| Framing | `1C len 00 payload crc 1D`; no preamble | Request `F5 F5 1C len payload chk 1D`; reply has three `F5` bytes |
| Integrity | CRC-8, poly 0x07, init 0x00, over `len 00 payload` | Additive: `(len + Σpayload) & 0xFF` |
| Byte stuffing | `1B 01`→`1C`, `1B 02`→`1B`, `1B 03`→`1D` | Same escape scheme seen in replies (only `1B 03` observed) |
| Handshake | `06`/`86`, `07`/`87` observed. adidooo "could not find the transform" | Same shape. The biggestchungus transform works (sjwright, 2026-11-13) |
| Commands | pyrainbird SIP opcodes (`02` model, `0B`, `10` time, `12` date, `39` run station, `40` stop, `3F`, `48`); schedules use object protocol `0C`/`8C` | Same SIP opcodes; schedules use pages `20`/`21` |
| Source | adidooo post #16 (one person; SPEC.md §9 says "We have not checked any of it") | sjwright WIRE.md / SPEC.md (scope captures) |

- The ESP-TM2 Manchester component got **no response from the ESP-ME3** (REPORTED, adidooo). The families really do differ at the physical layer.
- The LNK2 is one SKU for all compatible controllers (VERIFIED), so its firmware must detect which link layer to use (INFERRED).
- Polling: the LNK2 polls about every 12.5–15 s. The controller answers about 30 ms after each request and never sends unprompted (REPORTED, TM2).

### 2.7 The ESP-ME3 direct-connection circuit

adidooo's rebuild (Fig. 3 in post #16), REPORTED:
- ESP32 (they used an ESP32-C6; any ESP32 works) with its own USB or 3.3 V supply.
- **Transmit opto (PC817C):** anode to 3V3, cathode through **220 Ω** to ESP32 UART TX (GPIO18), about 9.5 mA. The collector goes to J1 pin 4 (J_RX) and the emitter to pin 3 (COM). TX high turns the LED off, so the controller sees its own pull-up and the line idles high.
- **Receive opto (PC817C, rotated 180°):** the LED goes between J1 pin 2 (J_TX, anode) and pin 3 (COM, cathode), driven and current-limited by the controller. The collector goes to 3V3 and the emitter to ESP32 RX (GPIO19) with **1 kΩ to GND**. The author notes: "If RX idles below ~2.5 V, use 2.2 kΩ".
- **No galvanic connection** between ESP32 GND and J1. The 24 VAC pins are left unconnected until an isolated 24 VAC-to-5 V supply is added.
- ESPHome: `uart: 9600 8N1, no inversion`.

INFERRED design notes for a drop-in board:
- Power from pins 1 and 5 with a bridge or half-wave rectifier and a buck converter, copying the LNK2's non-isolated approach, or use an isolated module. Budget: Rain Bird rates the LNK2 at 0.1 A at 24 VAC, about 2.4 VA. An ESP32 WiFi TX peak of about 350 mA at 3.3 V (about 1.2 W) fits, with bulk capacitance for peaks.
- Keep the data path opto-isolated as the LNK2 does. COM is not tied to the AC legs, and the non-isolated supply means the ESP32 ground floats relative to COM.
- PC817 phototransistors are slow: rise and fall times of a few µs, up to tens of µs with a 1 kΩ load. That is fine at 9600 baud (104 µs per bit) and at 2400 bit/s Manchester (208 µs half-bit). This is why it works.

### 2.8 Other controllers and the ESP-RZX caveat

- **ESP-RZX (not RZXe)**: the original thread (zarzak12, 2026-03-24) measured a different 5-pin port: pin 1 +12 V, pin 2 GND, pin 3 +5 V, pins 4 and 5 about 3.3 V logic with a 4.7 kΩ coupling and a 50 Hz idle square wave. It looked like a synchronous clock and data bus ("not UART"). REPORTED, and **inconsistent with the LNK2 pinout**. INFERRED: this is a different, older or remote-only port generation and **not relevant to the ESP-ME3 / ESP-TM2 / LNK2 design**. Do not mix the two pinouts.
- **ESP-Me (gen 1)**: LNK2-compatible only for units built after about Nov 2016 or with the replacement panel (VERIFIED/REPORTED, see 2.1). No measurements found. Pinout and link layer unknown.
- **ESP-RZXe, LXME2, LXIVM, ESP-2WIRE**: LNK2-compatible (VERIFIED). No port measurements found.

### 2.9 Other accessories on the same port

- **LIMR** (Landscape Irrigation Maintenance Remote): the receiver connects through the "LIMR Receiver Quick Connect harness". The cable is LIMRQC530 / F43530, "Quick Connect Cable with 5 Pin Connectors (30')". VERIFIED that it exists (Rain Bird manuals plus retailer). No electrical or protocol information found.
- **ITS RBPMA2 "Rain Bird to Rain Master ProMax Remote Adapter"**: "Connects to Rain Bird Remote Port 5 or 6 pin depending on the Model", "Powers Through Controllers Transformer", and supports ESP-ME3 and TM2. It is "smart": "the controller will display what station the remote is accessing". VERIFIED from the ITS cut sheet and Rain Bird sales sheet. INFERRED: this is a third-party (Imperial Technical Services) product that speaks the controller's accessory-port protocol, so Rain Bird has shared or licensed the protocol with at least one partner. Commercial LX controllers use 5-pin or 6-pin variants (RBPMA2C5 for LXIVM/LXME2, C6 for LXD/LXMEF).

### 2.10 Has anyone wired a microcontroller or USB-serial adapter straight to the port?

- **Yes, for ESP-ME3**: adidooo used an ESP32-C6 through two PC817C optos at 9600 8N1 (REPORTED). A USB-UART adapter with the same opto front end would work identically (INFERRED).
- **Yes, for ESP-TM2**: sjwright's ESPHome component on ESP32 uses the RMT peripheral for Manchester, with two-way communication including the handshake as of 2026-11-13 (REPORTED, see 05-...).
- **ESP-RZX**: zarzak12 drove the bus from an ESP32 but got corrupted data. Unresolved.
- No EEVblog, Reddit or other teardown found. The Home Assistant thread is the single hub.

---

## 3. Open questions: what to measure on real hardware

Priority order for our ESP-ME3:
1. **Confirm the pinout and orientation** on our unit, with the LNK2 removed and then fitted, using a floating DMM: AC on 1–5, 1–3 and 5–3, DC on 2 and 4 relative to 3. Compare with the table in 2.5.
2. **Confirm the ESP-ME3 link layer**: logic analyzer, through an opto or isolated probe, on J_TX and J_RX with the stock LNK2 fitted. Check 9600 8N1, idle-high, the `1C len 00 … crc 1D` framing and the CRC-8/0x07, and record a full boot plus handshake plus poll cycle.
3. **Handshake on the ME3**: test whether `T()` (LFSR mask 0x80718611, 13 steps) produces responses the ME3 accepts. This is the single biggest remaining risk for the ME3. If it fails, the ME3 uses a different transform and we need captures of many challenge/response pairs, or firmware analysis.
4. **Current available on pins 1 and 5**: how much can our board draw before the controller browns out? Rain Bird rates the LNK2 at 0.1 A. Measure LNK2 draw during WiFi TX.
5. **Signal current on J_TX**: what current does the controller source into the receive-opto LED? This sets the opto choice and CTR margin. Also check the J_RX pull-up value: measure the sink current with pin 4 shorted to 3 through a known resistor.
6. **Does the controller power the port when the front panel runs on its 9 V battery** (detached programming)? This decides whether we must tolerate loss of the 24 VAC.
7. **Connector part number** of the controller-side header and the LNK2 edge (J1). Find a mating connector that also gives the mechanical retention of the LNK2 shell.
8. **LNK2 FCC label**: read the FCC ID and "Contains FCC ID" text on a physical LNK2.
9. **ESP-TM2 and ESP-Me levels**, if we want one board for all three: sjwright did not measure TM2 levels, and ESP-Me is completely unmeasured. Because the module SKU is shared, one front end clearly works for both TM2 and ME3. The firmware must auto-detect Manchester versus UART.
10. Whether the controller ever pushes firmware updates through this port. biggestchungus warns that the LNK2 cloud link can trigger controller firmware updates. This is relevant to protocol stability.

---

## 4. Sources

Official Rain Bird documents:
- LNK2 WiFi Module Technical Specifications: https://www.rainbird.com/media/14559
- LNK2 WiFi Module User Guide (2023): https://www.rainbird.com/media/4145
- LNK2 sell sheet: https://rainbird.com/media/16560
- LNK (gen 1) Tech Spec: https://rainbird.com/media/4693 (French: https://www.rainbird.com/media/4854)
- LNK (gen 1) Quick Start / manual with FCC text and module 940-0132: https://rainbird.com/media/4429
- ESP-ME3 Advanced User Manual (EN): https://rainbird.com/media/8675 (also https://www.rainbird.com/sites/default/files/media/documents/2020-03/d41274_15ja20_esp-me3-user-manual-advanced-dom_en-en.pdf)
- ESP-ME3 Tech Spec: https://rainbird.com/media/8680 and https://www.rainbird.com/sites/default/files/media/documents/2026-04/d41298_-_esp-me3_-_tech_spec_-_en.pdf
- ESP-TM2 Tech Spec (US, D41348): https://rainbird.com/media/4667 ; (international) https://rainbird.com/media/15798
- ESP-Me Advanced User Manual: https://www.rainbird.com/sites/default/files/media/documents/2018-02/man_ESP-Me_en.pdf
- ESP-2WIRE User Manual: https://rainbird.com/media/16873
- Rain Bird to ProMax Remote Adapter sales sheet: https://www.rainbird.com/sites/default/files/media/documents/2025-12/flatened_2025-11-10_rain_bird_promax_remote_adapter_sales_sheet.pdf
- ITS RBPMA2 cut sheet: https://www.rainbird.com/sites/default/files/media/documents/2025-11/itsrbpma2.pdf

FCC / ISED (pages blocked automated access, so the details come from search-engine listings):
- FCC ID 2AGQP-F5500 (940-0132 Module): https://fccid.io/2AGQP-F5500 ; https://fcc.report/FCC-ID/2AGQP-F5500
- Grantee 2AGQP: https://fccid.io/2AGQP ; grantee QVP: https://fccid.io/QVP ; grantee 2AAP5: https://fccid.io/2AAP5
- ISED 20936-F5500: https://fccid.io/20936-F5500

Community reverse engineering:
- Home Assistant thread "Reverse engineering ACCESSORY port – Rain Bird ESP-RZX": https://community.home-assistant.io/t/reverse-engineering-accessory-port-rain-bird-esp-rzx/998452
  - Post #13 (simondotau, ESP-TM2 / rainbird-esphome): https://community.home-assistant.io/t/reverse-engineering-accessory-port-rain-bird-esp-rzx/998452/13
  - Post #14 (banoz, LNK2 firmware readable claim): https://community.home-assistant.io/t/reverse-engineering-accessory-port-rain-bird-esp-rzx/998452/14
  - Post #16 (adidooo, ESP-ME3 + LNK2 teardown, 9600 UART, PC817C rebuild): https://community.home-assistant.io/t/reverse-engineering-accessory-port-rain-bird-esp-rzx/998452/16
    - Fig. 1 board: https://community-assets.home-assistant.io/original/4X/3/a/9/3a92063785463cf95fd2e54fd592c54f23143fb9.png
    - Fig. 3 rebuild circuit: https://community-assets.home-assistant.io/original/4X/9/e/1/9e117f13ae6bd2a4048fb07311867ef66088d007.png
    - Fig. 4 frame format: https://community-assets.home-assistant.io/original/4X/c/e/d/ced8c04ecc0cbdf9bb57ee83decbe053cbaa6c63.png
    - Fig. 6 handshake: https://community-assets.home-assistant.io/original/4X/c/2/9/c2928923b116a63718a0d7c64ae4e1ce7b0fe70b.png
  - Post #18 (biggestchungus, handshake transform): https://community.home-assistant.io/t/reverse-engineering-accessory-port-rain-bird-esp-rzx/998452/18
- sjwright/rainbird-esphome (ESP-TM2): https://github.com/sjwright/rainbird-esphome ; WIRE.md: https://github.com/sjwright/rainbird-esphome/blob/main/WIRE.md ; SPEC.md: https://github.com/sjwright/rainbird-esphome/blob/main/SPEC.md
- RainBird ESP-RZX Tasmota piggyback (triac-level workaround, not the port): https://community.home-assistant.io/t/rainbird-esp-rzx-with-tasmota-piggyback/323945
- pyrainbird (SIP command set): https://github.com/allenporter/pyrainbird

Retail and other:
- LIMRQC530 quick connect cable: https://www.plumbersstock.com/rainbird-limrqc530-f43530.html
- LNK F55000 replaced by F55005; ESP-Me pre-Nov-2016 panel note: https://www.plumbersstock.com/rain-bird-lnk-wifi-module-rainbird.html
- Rain Bird store LNK2 (SKU F55005): https://store.rainbird.com/lnk-wifi-module-1.html
