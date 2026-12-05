# sjwright/rainbird-esphome: the closest prior art

Source: https://github.com/sjwright/rainbird-esphome (README, WIRE.md, SPEC.md),
read 2026-11-15 via a web fetch that summarizes the page, so check details against
the repo itself before relying on them. Found by the user.

## Why it matters

Someone has already built what we're describing, for the **ESP-TM2**: an ESP32
board that plugs in where the LNK2 goes, talks to the controller directly, and
exposes it to Home Assistant through ESPHome. This directly contradicts the claim
that a DIY replacement is "not practical". The encryption lives only on the
LNK's WiFi/HTTP side. On the wire to the controller it's SIP payloads (the same
command codes `pyrainbird` uses) in a simple frame, plus a handshake.

- Author: "simondotau" on the Home Assistant forum. The source thread is
  "Reverse engineering ACCESSORY port". Two-way TM2 communication was reported
  working on 2026-11-13, after the handshake formula was posted on 2026-11-08.
  
- License: **MIT**. We can reuse code and docs with attribution, which matters for
  a commercial product.
- Status: "early". It runs on the author's TM2 only, with no tagged release.
  It requires ESPHome 2026.9.0 or newer.
- Supported models: **ESP-TM2 only** (model IDs `0005`, `000A`, `010A`, `0014`
  TM2R, `0015` TRU). **The ESP-Me3 is not supported.**

## Hardware (TM2)

| Pin | Function |
|---|---|
| J1 | 24 VAC |
| J2 | Controller TX (controller → module) |
| J3 | Signal return / common |
| J4 | Controller RX (module → controller), pulled up inside the controller |
| J5 | 24 VAC |

- The connector is described as a 5-pin "fairly standard JST compatible arrangement".
- Their board: two optocouplers (the LNK2 uses Vishay VO617A; WIRE.md says
  VO617A-2, an ME3 teardown says -4), a few resistors, and a 24 VAC → 5 V supply.
  The ESP32 uses its RMT peripheral for TX and RX (GPIO26 TX, GPIO27 RX in the
  example).
- The stock LNK2 is ESP32-based, with castellated flashing pads: EN, GND,
  GPIO1, GPIO3, 3V3, GPIO0. Its **firmware is flash-encrypted**, and reflashing
  it may brick it.
- **Safety:** the LNK2's regulator is not isolated from the 24 VAC. Scopes and
  logic analyzers must float, or you risk shorting through earth.

## Protocol (TM2)

- **Physical:** Manchester at 2400 bit/s, 208 µs half-bits, MSB first, idle low.
  Replies are inverted at the receiver, so lock onto the `F5` preamble.
- **Request:** `F5 F5 1C <len> <payload> <chk> 1D`. **Reply:** `F5 F5 F5 1C <len> <payload> <chk> 1D`.
- **Checksum:** `(len + sum(payload)) & 0xFF`. Escaping: `1B`/`1C`/`1D` are sent
  as `1B` followed by `(b - 0x1A)`.
- Strict request/response. The reply arrives about 30 ms later, with opcode =
  request + 0x80. ACK is `01 <op>`. NAK is `00 <op> <code>`.
- **Handshake** (reported by forum user "biggestchungus", not confirmed on the
  wire): `06 A` → `86 T(A) B` → `07 T(B)` → `87`. T is 13 steps of a 32-bit LFSR
  with taps `0x80718611`. Worked example: T(`12345678`) = `8ACF17EB`.
- The stock LNK2 polls a fixed sequence every 12.5–15 s.
- The repo includes a **listen-only sniffer mode** (`examples/sniffer.yaml`) that
  decodes traffic while a stock LNK2 is still fitted. That's a ready-made capture
  tool.

## ESP-Me3: what the spec says (section 8, from an ME3 teardown and capture)

**This is our target, and it's different from the TM2:**

- **UART at 9600 8N1**, LSB first, idle high. The ESP32's hardware UART can
  handle this, so we don't need the RMT Manchester code.
- Frame: `1C <len> 00 <payload> <crc> 1D`. CRC-8 with polynomial `0x07`, init
  `0x00`, over `len 00 payload`. The meaning of the `00` role byte is unknown.
- The SIP payloads are largely the same as the TM2's, but the ME3 has **4
  programs** and uses an **"object protocol" (`0C`/`8C`)** for configuration
  instead of schedule pages.
- The handshake has the same shape on the ME3, but forum user "adidooo" could
  **not identify the transform**. This is the main open problem for the ME3.
- The repo's Manchester interface does **not** talk to the ME3.

## What it means for us

1. Much of the groundwork is done: pinout, isolation approach, framing, command
   set, and a reference ESPHome codebase under MIT.
2. Our real work for the ME3 is:
   (a) confirm the connector, pinout and electrical levels on an ME3,
   (b) capture LNK2 ↔ ME3 traffic,
   (c) **solve or bypass the ME3 handshake**,
   (d) map the `0C`/`8C` object protocol for schedules.
3. Options: contribute ME3 support upstream, fork it, or write our own firmware
   that reuses its protocol layer. For a product we'll probably want our own
   firmware with polished onboarding, but building on and contributing to this
   project is the fastest way to working hardware.
4. Find the forum thread with "biggestchungus" and "adidooo". It likely holds the
   ME3 captures. (The research agents have been asked to look for it.)
