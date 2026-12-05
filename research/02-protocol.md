# 02 — Protocol research: LNK/LNK2 local API, SIP command set, and the accessory-port wire format

Researched 2026-11-15. Tags:
- **VERIFIED**: I read it in source code or a primary document, or checked the arithmetic myself. The citation is given.
- **REPORTED**: someone else states it (forum post, README, PR text, doc derived from app decompilation). I could not check it independently.
- **INFERRED**: my own reasoning from the evidence.

pyrainbird was read at commit `b841248` (main, Nov 2026), cloned to a scratch directory.

---

## 1. Summary

1. **The encryption is only on the network side.** VERIFIED in code, and strongly REPORTED from wire captures. The LNK/LNK2 decrypts an AES-256-CBC JSON-RPC envelope, takes the hex string in `tunnelSip.params.data`, and sends those bytes to the controller inside a small serial frame. The controller's reply payload comes back unchanged as `result.data`. Two independent wire captures say this: one on an ESP-TM2 with LNK2, one on an ESP-ME3 with LNK2. Rain Bird's own command names in the app say the same.
2. **The command set is well documented.** About 30 SIP opcodes are known, each a 1-byte opcode plus big-endian arguments. A reply is the opcode + 0x80, ACK is `01 <op>`, NAK is `00 <op> <code>`. Section 4 has the table.
3. **The ESP-ME3 (model ID `0x0009`) is a "Universal" controller.** It supports the common SIP opcodes for status and manual control, but keeps its schedules and configuration in an object database. That database is reached through SIP `0C`/`8C` and uses little-endian CDT data IDs. pyrainbird implements reading it.
4. **The ESP-ME3 wire format.** REPORTED by one person (adidooo, HA forum, 6 Nov 2026) and internally consistent by my checks:
   - UART at 9600 8N1, 3.3 V logic, through optocouplers.
   - Frame: `1C <len> 00 <payload> <CRC-8/0x07> 1D`, with `1B`-escape byte stuffing.
   - Access is gated by a 4-message challenge/response **handshake** (`06`/`86`/`07`/`87`).
   - The handshake transform T() was published for the ESP-TM2: a 13-step LFSR with mask `0x80718611`. It is **not yet confirmed on the ME3**.
   - The ESP-TM2 uses a different link layer: Manchester at 2400 bit/s with an `F5` preamble and an additive checksum.
5. **The web summary's claim is mostly wrong for a module replacement.** "Proprietary protocols, handshakes, HTTPS/encryption" does not hold up:
   - HTTPS and AES belong to the LNK's WiFi API. A replacement module does not need to talk to the controller that way.
   - The serial protocol is proprietary but mostly documented.
   - The one real obstacle is the handshake. It is reverse-engineered for the TM2 and still open for the ME3. Because T() is linear, the ME3 transform should be recoverable from captured handshakes if it differs.
   - The real risk is Rain Bird changing the handshake in a controller firmware update. The LNK2's cloud link can push controller updates (REPORTED).

---

## 2. How the LNK/LNK2 local API works

### 2.1 Transport

| Item | Detail | Status |
|---|---|---|
| Endpoint | `POST http://<ip>/stick` (LNK1/older firmware) or `https://<ip>/stick` (newer LNK2 firmware, self-signed cert). pyrainbird tries HTTPS first with certificate verification off, then falls back to HTTP. | VERIFIED: `pyrainbird/async_client.py` `create_controller()` (lines ~343–386) |
| Content-Type | `application/octet-stream`. pyrainbird mimics an old iOS app User-Agent `RainBird/2.0 CFNetwork/811.5.4 Darwin/16.7.0`. | VERIFIED: `async_client.py` `HEAD` |
| Concurrency | One request in flight at a time. A busy device returns HTTP **503**, and pyrainbird retries with jitter for ESP-ME-family devices. | VERIFIED (code comment + retry logic); the behaviour itself is REPORTED |
| Lockout | HTTP **430** = password lockout, HTTP **403** = bad password. JSON-RPC error codes: `-32001` lockout active, `-32002` controller busy, `-32601` method not supported. | VERIFIED: `async_client.py`, `encryption.py` `ErrorCode` |
| Lockout thresholds | README: 3 failed attempts then 15 min. Issue #632 analysis: `LockoutTries=5`, `LockoutTimeout=900`, and the counter is not reset until power cycle. **These conflict.** | REPORTED |
| Discovery | UDP broadcast `RBD-ANDROID` to port 33667. The reply carries the MAC as hex. | REPORTED: pyrainbird `docs/RAINBIRD_PROTOCOL_SPEC.md` |
| LNK2 HTTP server | Accepts only 1 socket. It shares a single-threaded loop with cloud sync and a 1000 ms serial poll. | REPORTED: pyrainbird README (no source cited) |

### 2.2 Encryption envelope

VERIFIED in `pyrainbird/encryption.py`. Three independent implementations do the same: node-rainbird `index.js`, gu-zu/go-rainbird `request.go`, and drakej/rainbird-api `lan.go`.

- **Key:** `SHA-256(password_utf8)`, 32 bytes, used directly as the AES-256 key. There is no salt or KDF.
- **Cipher:** AES-256-CBC with a random 16-byte IV per message.
- **Padding:** zero bytes (`\x00`) up to a 16-byte multiple, with no block added when already aligned. The node and Go clients append `"\x00\x10"` to the JSON before zero-padding, a historical quirk. Decoders strip trailing `\x00`, `\x10` and `\n`.
- **Wire layout of an encrypted body:**

  ```
  [ SHA-256(plaintext JSON) : 32 bytes ][ IV : 16 bytes ][ AES-256-CBC(zero-padded JSON) ]
  ```

  The device checks the hash. pyrainbird accepts a hash over the raw, null-stripped or `\x00\x10`-stripped plaintext. The device never sends a MAC or uses a session, so this is integrity by plaintext hash only.
- **No password:** the body is plain JSON.

### 2.3 JSON-RPC payload

JSON-RPC 2.0: `{"id": <float time>, "jsonrpc": "2.0", "method": ..., "params": {...}}`. VERIFIED: `PayloadCoder.encode_command`.

**`tunnelSip`** is the key method. VERIFIED: `async_client.py` `_tunnelSip`, and the original 2017 jbarrancos code (git history shows `tunnelSip` from the initial PyPI commit).

```json
{"jsonrpc":"2.0","method":"tunnelSip","id":1,
 "params":{"data":"3900010A","length":4}}
→ {"jsonrpc":"2.0","id":1,"result":{"data":"0139","length":2}}
```

- `data` is the SIP payload as uppercase hex, and `length` is its byte count.
- pyrainbird logs the reply as "Response from line:", a hint that the original author saw it as a serial line.
- pyrainbird's `docs/RAINBIRD_PROTOCOL_SPEC.md` calls the method `tunnel`. That is **wrong or out of date**. All code uses `tunnelSip`.

**Stick-native methods** are answered by the module itself and never reach the controller. Per pyrainbird's LNK2 emulator `pyrainbird/testing/stick.py` (REPORTED as a model of the real stick):

| Area | Methods |
|---|---|
| WiFi and network | `getWifiParams`/`setWifiParams`, `getScanResults`, `getNetworkStatus`, `get/setApMode` |
| Cloud | `get/setServerMode` (cloud URL, check-in interval) |
| Settings | `getSettings`, `get/setProgramInfo`, `setSoilType`, `get/setZipCode`, `get/setWeatherAdjustmentMask` |
| Queues | `get/set/clear{Auto,Manual}QueueList`, `set*QueueConsecutive`, `get/setAutoQueueInterval`, `get*QueueResponse`. These are a module-side scheduled-SIP queue. |
| Firmware and maintenance | `getFwUpdateStatus`/`requestFwUpdate` (reports `lnkProgress` and `unvProgress`, the module and controller "universal" firmware), `testRpc`, `appReboot`, `setMacAddress`, `setPassword` |
| Other | `getFlowMonitorStatus`, `getLogStatistics`, `PeripheralReadWrite` |

The weather adjustment, soil type and zip code live in the LNK and cloud, **not** in the controller (REPORTED, rainbird-esphome SPEC §7.2 and §9.5). A replacement module has to supply that logic itself (INFERRED).

### 2.4 Cloud APIs (for completeness)

- **Legacy phone API:** `http://rdz-rbcloud.rainbird.com/phone-api`, unencrypted JSON-RPC. Methods include `requestScheduleAndSettings {StickId}` and `requestWeatherAndStatus {StickId, Country, ZipCode}`. VERIFIED: `async_client.py`.
- **IQ4 / Rain Bird 2.0 REST:** `https://iq4server.rainbird.com/coreapi/api`, with OAuth/PKCE via `/coreidentityserver/connect/{authorize,token}`. pyrainbird ships OpenAPI specs in `pyrainbird/resources/openapi/{legacy,rb2}`. VERIFIED that the files exist.
- **Newer Rain Bird 2.0 controllers** (ARC8/RC2 "ISK", integrated WiFi) also use AWS IoT and BLE provisioning. REPORTED: pyrainbird issue #632.

None of this is needed for a fully local replacement module.

---

## 3. Evidence that SIP bytes reach the controller verbatim

| # | Evidence | Status |
|---|---|---|
| 1 | Method name `tunnelSip`, and the app enum `SIPCommandKeys` includes `AlternateBitRateSupportRequest (09)`. A bit-rate command only makes sense on a serial link. NAK code bit 3 = **"Checksum Error"**, which is meaningless for a JSON payload and makes sense for a framed serial link. | VERIFIED (names in pyrainbird code and docs); the meaning is INFERRED |
| 2 | **ESP-TM2 + LNK2 scope capture:** request `39 00 01 06` (run zone 1 for 6 min) appears on the wire inside `F5 F5 1C 04 … <chk> 1D`. The controller answers `01 39`. Replies `92 13 A7 EA` (date) and `90 0C 0A 28` (time) decode with pyrainbird's schemas. The author's conclusion: "There's nothing proprietary on top as far as we've seen." | REPORTED: simondotau, HA thread, ~20 Oct 2026; sjwright/rainbird-esphome `WIRE.md` |
| 3 | **ESP-ME3 + LNK2 (fw 3.97) UART capture:** `82 00 09 02 0C` (model 0x0009, protocol 2.12), `83 00 FF 1F 00 00` (available stations), `8B 03 0B 00 01 B1 00 19 00` (firmware). These are standard pyrainbird SIP replies. | REPORTED: adidooo, HA thread post #16, 6 Nov 2026 |
| 4 | **A working replacement:** the rainbird-esphome ESPHome component drives an ESP-TM2 directly over the accessory port with pyrainbird's command set. It runs zones and programs, rain delay, seasonal adjust, clock and schedule. | REPORTED: repo README and HA thread (13 Nov 2026) |
| 5 | **pyrainbird's own LNK2 emulator** (PR #650, Oct 2026) wraps the raw `tunnelSip` bytes in `F5 F5 1C len payload chk 1D`, with `1B` stuffing and Differential Manchester over the ESP32 RMT peripheral. PR #667 cites LNK2 firmware symbols (`sip_manchester::transaction` at `0x40195a26`; `FUN_40195894`). That suggests someone disassembled a readable LNK2 image. The emulator also enforces a ≤255-byte SIP frame ceiling. | VERIFIED that the code and PR text say this (`pyrainbird/testing/crypto.py`, `stick.py`); the firmware claims are REPORTED |

**Conclusion:** the LNK is a WiFi-to-serial bridge plus a cloud agent. Every SIP payload in pyrainbird's YAML or test data is what goes on the accessory-port wire. A custom board needs:
- the link-layer framing for its controller family;
- the session handshake;
- its own poll loop (the LNK2 polls about every 13 s).

INFERRED from 1–5.

---

## 4. SIP command table

Sources:
- pyrainbird `pyrainbird/resources/sipcommands.yaml` (**Y**).
- `docs/SIP_POROTOCL_COMMON.md` (**D**). It says it is from the Rain Bird app v2.17.14's embedded `sipcommands.json` and its `SIPCommandKeys` enum.
- rainbird-esphome SPEC (**E**).
- adidooo's ME3 capture (**M**).

Encoding conventions:
- Big-endian hex. Field positions in the YAML are in nibbles.
- "Len" is the request length in bytes.
- Reply = opcode | 0x80.
- `01 xx` = ACK of a set command.
- `00 xx cc` = NAK. Code bits: 01 not supported, 02 bad length, 04 incompatible data, 08 checksum error.

### 4.1 Identification and capability

| Op | Name | Len | Request args | Reply | Reply fields | Src |
|---|---|---|---|---|---|---|
| 02 | ModelAndVersionRequest | 1 | — | 82 | modelID u16, protocolRevMajor, protocolRevMinor | Y; M: `82 0009 02 0C` |
| 03 | AvailableStationsRequest | 2 | page | 83 | page, 32-bit station mask | Y; M |
| 04 | CommandSupportRequest | 2 | opcode to test | 84 | echo, support (01/00) | Y |
| 05 | SerialNumberRequest | 1 | — | 85 | 8-byte serial (all zeros on some models) | Y |
| 09 | AlternateBitRateSupportRequest | ? | ? | ? | unknown | D (enum only) |
| 0B | ControllerFirmwareVersionRequest | 1 | — | 8B | major, minor, patch u16. The ME3 sends 8 data bytes, layout unknown. | Y; M |
| 0C | UniversalMessageRequest | var | Universal/CDT envelope (§6) | 8C | Universal reply | Y, D |
| 06 / 07 | Session handshake (challenge / answer) | 5 | 32-bit challenge or answer | 86 / 87 | §5.3 | E, M (not in pyrainbird) |

### 4.2 Date and time

| Op | Name | Len | Args | Reply | Notes | Src |
|---|---|---|---|---|---|---|
| 10 | CurrentTimeRequest | 1 | — | 90 | hh mm ss | Y |
| 11 | SetCurrentTimeRequest | 4 | hh mm ss | 01 11 | | Y |
| 12 | CurrentDateRequest | 1 | — | 92 | day (1 B), month (1 nibble), year (3 nibbles) | Y |
| 13 | SetCurrentDateRequest | 4 | same packing | 01 13 | | Y |
| 2B | SetTimeZoneRequest | ? | ? | ? | enum only | D |

### 4.3 Schedules, legacy page-based (ESP-Me, TM2, LCR models; NOT the ME3)

| Op | Name | Len | Args | Reply | Notes | Src |
|---|---|---|---|---|---|---|
| 20 | RetrieveScheduleRequest | 3 | page u16 | A0 | Pages: 00 global; 10–13 program info; 20 sensor bypass per station; 60–63 start times; 80–8A run times, 2 stations per page. Details in pyrainbird `docs/PROTOCOL_ESP_ME_TM2.md`. | Y, D |
| 21 | SetScheduleRequest | var | page + body | 01 21 | | Y |

### 4.4 Water budget, seasonal adjust, rain delay, sensor

| Op | Name | Len | Args | Reply | Notes | Src |
|---|---|---|---|---|---|---|
| 30 | WaterBudgetRequest | 2 | program | B0 | program, % u16 | Y; ME3 polls 30 00–03 (M) |
| 31 | WaterBudgetSetRequest | 4 | program, % u16 | 01 31 | | Y |
| 32 | ZonesSeasonalAdjustFactorRequest | 2 | program | B2 | per-station SA (32 B) | Y |
| 33 | ZonesSeasonalAdjustFactorSet | ? | | 01 | enum only | D |
| 36 | RainDelayGetRequest | 1 | — | B6 | days u16 | Y |
| 37 | RainDelaySetRequest | 3 | days u16 | 01 37 | | Y |
| 3E | CurrentRainSensorStateRequest | 1 | — | BE | sensor state; polarity disputed | Y |

### 4.5 Irrigation control and state

| Op | Name | Len | Args | Reply | Notes | Src |
|---|---|---|---|---|---|---|
| 38 | ManuallyRunProgramRequest | 2 | program | 01 38 | | Y |
| 39 | ManuallyRunStationRequest | 4 | station u16, minutes | 01 39 | replaces whatever is running | Y; E wire capture |
| 3A | TestStationsRequest | 2 | minutes | 01 3A | | Y; M |
| 3B | CurrentQueueRequest | 2 | page | BB | Page 0 running state, pages 1–3 queue. Format differs by family and is little-endian on Universal. | Y, D, M |
| 3D | CurrentStationErrorRequest | 2 | page | ? | Named in the app enum (D). E and M see it polled with pages 0–2 but did not decode it. | D, E, M |
| 3F | CurrentStationsActiveRequest | 2 | page | BF | page, 32-bit active mask | Y |
| 40 | StopIrrigationRequest | 1 | — | 01 40 | stops everything | Y; E |
| 42 | AdvanceStationRequest | 2 | param | 01 42 | | Y; M |
| 48 | CurrentIrrigationStateRequest | 1 | — | C8 | 00 = off, 01 = auto (M) | Y |
| 49 | CurrentControllerStateSet | 2 | state | 01 49 | Controller on/off. NACKed on Universal ISK models (#632). | Y |
| 4A | ControllerEventTimestampRequest | 2 | event id | CA | id, 32-bit timestamp. `4A 01` is polled by the LNK2. | Y |
| 4B | StackManuallyRunStationRequest | 4 | page, zone, minutes. ME3: station u16, minutes. | 01 4B | queue a zone | Y; M |
| 4C | CombinedControllerStateRequest | 1 | — | CC | Time, date, delay, sensor, state, SA, remaining runtime, active station. **Not polled on the ME3; not in pyrainbird's ME3 features.** | Y |
| 4D | IrrigationStatisticsRequest | ? | | CD | enum only | D |

### 4.6 Flow and logs

| Op | Name | Reply | Notes | Src |
|---|---|---|---|---|
| 60 / 61 / 62 | Start / Cancel / Status of learn-flow sequence | E0 / E0 / E2 | ME3 polls `62` (M) | D, M |
| 63 | FlowMonitorStatusRequest | E3 | ME3: `E3 <installed> 00` | D, M |
| 64 | FlowMonitorStatusSetRequest | 01 64 | | D, M |
| 65 | FlowMonitorRateRequest | E5 | | D |
| 70 | LogEntriesRequest | ? | | D |

### 4.7 Model IDs and support

From `pyrainbird/resources/models.yaml` (VERIFIED). ESP-ME3 is `0009`: 22 stations, 4 programs, 6 start times, 2 station pages. Features: PROGRAM_BASED, WATER_BUDGET, EVENT_TIMESTAMP, FLOW_SENSOR, UNIVERSAL_MESSAGES. It has **no** COMBINED_STATE and no STACKED_WATERING flag. Manual run maximum is 6000 s and rain delay maximum is 14 days.

| ID | Model | ID | Model |
|---|---|---|---|
| 0003 | ESP-RZXe | 0103 | ESP-RZXe2 |
| 0005 / 000a / 010a | ESP-TM2 (v1/v2/v3) | 0006 / 0008 | ST8x-WiFi / WiFi2 |
| 0007 / 0107 | ESP-Me / v2 | **0009** | **ESP-ME3** |
| 0010 | ESP-Me2 (mock) | 000b | BAT-BT |
| 000c | LXME2 | 000d / 000e | LX-IVM / LX-IVM Pro |
| 0011 | ESP-2WIRE | 0014 / 0015 | TM2R / TRU |
| 0016–0019 | BAT-PRO variants | 0099 / 0100 | TBOS-BT |
| 0812 / 0813 | RC2 / ARC8 (ISK, integrated WiFi) | | |

**ME3 support in pyrainbird.** VERIFIED in `async_client.py`:
- All 1-byte status commands above work.
- `get_schedule()` uses Universal `0C` batch reads when `UNIVERSAL_MESSAGES` is set.
- Writing schedules over `0C` is **not** implemented. Only the LCR `21` zone-schedule write exists.

The README lists the ME3 only as "Tier 2: likely to work".

---

## 5. Serial wire format (accessory port)

### 5.1 Physical

- 5-pin, 2.54 mm header; a JST-XH flylead fits.
- Pins: J1 24 VAC, J2 controller TX (to the module, drives an opto LED directly), J3 signal common, J4 controller RX (the controller pulls it up to about 3.2 V, and the module's opto transistor pulls it low), J5 24 VAC.
- J3 is **not** an AC leg or earth.
- The LNK2 board (PWBA 691040) has an ESP32-WROOM-32D, two Vishay VO617A optocouplers (‑2 or ‑4 reported), TX on GPIO26 and RX on GPIO25, and a non-isolated buck regulator, so its ESP32 ground sits on rectified AC.

REPORTED: simondotau's WIRE.md and adidooo's post #16. The ESP-RZX post from Mar 2026 (zarzak12) describes different pin functions (+12 V, +5 V, "clock and data"). It is a different and older controller family and may be misread.

### 5.2 ESP-ME3 link layer

> **UPDATE 2026-11-19: adidooo, post #23 (17 Nov 2026), corrects post #16. This update overrides
> the notes below wherever they disagree.**
> Source: <https://community.home-assistant.io/t/reverse-engineering-accessory-port-rain-bird-esp-rzx/998452/23>.
> Code (MIT): <https://github.com/adidoo/rainbird-esp-me3>. It's an ESP32-C6 running ESPHome
> that replaces the LNK2 on an ME3 (model 0009, protocol 2.12) and runs a station.
>
> - **There are two link layers.** After a power-up the ME3 speaks **only TM2-style Manchester**:
>   2400 bit/s, `F5 F5 1C len payload sum 1D`. UART gets no reply.
>   - Commands are refused with `00 <op> 01` until a session is open.
>   - Session: `06 A` → `86 T(A) B` → `07 T(B)` → `87`.
>   - `0E 02` → `8E 02` switches the controller to UART 9600 (the format below).
>   - The UART mode **persists until the controller loses power**. It does not reset when the module is power-cycled.
>   - In UART mode: the handshake again, then `04 04`, `0D`, `0E 02`, `02`, `03 00`, then polling.
> - **The handshake is solved for the ME3.** The §5.3 T() with mask `0x80718611` and 13 steps works.
>   It was checked against 355 LNK2 captures and live. The `07` answer depends only on B.
>   A `06` is answered once per session.
> - **"No reply to Manchester" (below) was a receiver bug.** WiFi interrupts broke the bit-banged
>   timing. Use RMT, or disable interrupts during the burst (under 160 ms).
> - **The "54 % of first frames are `06`" figure was a tap that dropped bytes** while the LNK2 reset.
> - **Opto distortion:** PC817s stretch one level and shorten the other. adidooo measures the
>   bias on single half-bit pulses and removes it before rounding.
> - **Confirmed working:**
>   - polling: `10`, `12`, `3F 00`, `48`, `36`, `3E`, `3B 00`
>   - `39 00 <stn> <min>` starts a station
>   - `3B 01/02/03` gives the running station and the queue
>   - `0C`/`8C` object reads
>   - object writes `18`, `13`, `10` are acknowledged with `06 0B 00`
> - **Untested:** start and run times, `38`, `3A`, `40`, `42`, `4B`, clock set.
> - **Our unit** runs controller firmware 3.11.1 with protocol 2.12. adidooo states only
>   protocol 2.12, so confirm on ours.

> **UPDATE 2026-11-24: our own captures** (tap HAT on our ME3, firmware 3.11.1, with the LNK2 behind it; files in
> `~/rainbird/captures/` on pi-tap):
> - **Handshake verified on our unit.** In 11 sessions (1 controller power-up, plus 10 from relay power-cycles of
>   the LNK2), T(A) and T(B) were correct every time, with 0 mismatches.
> - **The controller drops back to Manchester whenever the module goes away**, not only after a power cut (this
>   corrects post #23 for our unit). After each LNK2 restart, with the controller kept powered: Manchester
>   `06` (unanswered), `06` again about 60 ms later (answered), `86`, `07`, `87`, `04 04`/`84 04 01`, `0D`/`8D 04 04`,
>   `0E 02`, then UART polling.
> - **No UART handshake seen** after `0E 02` in any of the 11 sessions; the session carries over to UART.
> - In Manchester, 2-byte requests are sent twice, back to back (`04 04`, `0E 02`), as on the TM2.
> - Each controller reply starts with a half-bit at the idle level (the decoder must allow for a leading half-bit).
> - Unknown command seen in polling: `65 00` → `E5 00 00 00`.
> - The app's "run zone" uses `4B 00 <zone> <min>` → `01 4B`, then `3F`/`3B` show the zone and its countdown in seconds.
> - **App actions captured on the wire (2026-11-24, all reverted afterwards):**
>   - Run zone: `4B 00 <zone> <min>` → `01 4B`. Stop: `40` → `01 40`.
>   - Rain delay: an object write, not command `37`: `05 0B 01 | 14 00 | 00 | 01 | <days>` → `06 0B 00`. The old `36` poll reads the same value back.
>   - **Saving a program rewrites the whole program in 4 object writes**, about 1 s apart, each acknowledged `06 0B 00`:
>     1. `18` seasonal adjust (16-bit %, `prog[n..n]`), `13` mode, `12` cyclic interval, `11` days left, `10` watering days (`prog × day[0..6]`, Sunday first)
>     2. `1D` start times (`prog × [0] × start[0..5]`, 16-bit minutes after midnight, 1440 = none)
>     3. `15` run times (`prog × zone[0..21]`, **32-bit seconds**)
>     4. `0A`/`0B` cycle/soak (per zone)
>     A 90 % → 100 % change differed in exactly one byte between the two saves (`5A` → `64`).
>   - Opening schedules in the app puts nothing on the wire: the LNK2 answers from the config it read at startup.
>     It polls object `0D` (rain sensor) every ~12 s.
>   - Run program: `38 <prog>` → `01 38` (A = 0). Advance ("skip next" in the app): `42 00` → `01 42`. Both were untested in post #23.
>     Queue page 1/2 entries are `<prog> <zone> <secs16 LE> 00 00` (prog 0 = manual, 1 = A).
>   - **Legacy schedule read `20 00 xx` is refused**: `00 20 01` (unsupported). The LNK2 sends a burst of these on the program
>     screens, then falls back to object reads. That explains pyrainbird's empty `get_schedule`.
>   - **Set clock**: object protocol with **source `03 00 00 00`** (new): `06 05 | ss mm hh DD MM(0-based) YYYY(16 LE) | 00 00 01` → `07 05 01`.
>     Three captures (22:33 Tue 24th, 22:45 Wed 25th, 23:11 Tue 24th) confirm the field order. The trailing byte stayed `01`
>     across a Tue→Wed change, so it is **not** the weekday. Probably a DST or 12/24 h flag (untested). The app sends the time
>     shown in its form, which can be stale: always re-enter the time when setting the date.
>   - **Rain sensor bypass, object `0D`: 0 = active, 1 = bypassed** on our unit. That's the opposite of post #23's table. Written with a normal
>     `05 0B` object write; reads back immediately.
>   - **Flow sensor**: installed flag via `64 <0|1> 00` → `01 64` (read with `63` → `E3 <flag> 00`). The settings page writes 9 objects in one
>     `05 0B 09` write: `28` high-alarm % (proven: 130 → 135), `2B` low-alarm %, `29`/`2A` alarm actions?, `26`/`27` learned/sensor type?,
>     `4D` settling time (20 for "1 minute"?), `4F`/`50` 32-bit **floats** (1.0 / 0.0: sensor K-factor and offset?). Per-zone flow objects
>     `3D`/`3E` (`zone[0..21]`) were read too.
>   - The LNK2 reads the event log (`83 0B` → `84 0B`, source `0E`) shortly after a program run.
>   - **Front-panel actions are only visible through polling** (the LNK2 sends nothing new):
>     dial OFF → `48` reads `C8 00` and queue page 0 `BB 00 01 …`; back to AUTO → `C8 01`, `BB 00 00 …`. A programming dial
>     position ("Set Run Times") changed nothing visible. A front-panel manual zone shows as `BF` (zone bit), `BB 00 04 01 …`
>     (page 0 status 04 = running) and `BB 01 00 <zone> <secs>` (prog 00 = manual). Page-0 status byte: 00 idle, 01 dial OFF, 04 running.
>   - **Queue page 1+ is only filled after a page-0 read** (2026-11-25, Pi as the module, no LNK2): with `3B 01` alone, a running
>     manual zone gave all zeros (7 reads). After `3B 00` → `BB 00 04 01 …`, `3B 01` → `BB 01 00 0B 3B 00 …` (zone 11, 59 s),
>     counting down once a second. A module must poll `3B 00` before `3B 01/02/03`, as the LNK2 does.
>   - **Pi-driven session (2026-11-25)**: `tools/tap/talk.py` + `mtx.c` did the Manchester handshake, switched to UART and ran
>     zone 11 (`4B 00 0B 01`) and stopped it (`40`), with no LNK2 fitted, and the zone physically watered. The `0E 02` reply did not decode.
>   - **Scheduled program run (2026-11-25, `overnight1_sniff.log`)**: Program A started on its own at 07:00 by the
>     controller's clock (07:01:13 by the Pi; `10` CurrentTime showed the controller about 61 s behind). As with the
>     front panel, nothing was pushed, and the run was only visible through polls (`3F 00` about every 13 s). Sequence:
>     `BF 00 00 02 …` (zone 10) with `BB 01 01 0A 7F 03` (prog **01** = A, zone 10, 0x037F = 895 s left), and the remaining
>     count falls in step. Then zone 11 (07:16, 600 s), zone 12 (07:26), zone 13 (07:36), and idle at 07:46: run times 15/10/10/10
>     min, matching the program. Page 0 read `BB 00 00 01 03 00 00` while the program ran (layout not decoded). At 07:03 the
>     LNK2 also swept the legacy `20 00 xx` reads (all NAKed). 0 bad frames over about 10.5 h.

REPORTED by adidooo, post #16, 6 Nov 2026. The CRC is checked by me.

- **UART 9600 8N1**, LSB first, 3.3 V, idle high, no inversion at the ESP32 pins. The module is master and the controller replies in 6–40 ms. The LNK2 sends about one request every 100 ms and cycles a full poll every ~13 s.
- **Frame, both directions:**

  ```
  1C <len> 00 <payload…> <crc> 1D
  ```

  - `len` counts the payload only.
  - `00` is a "role" byte of unknown meaning.
  - `crc` is CRC-8, poly 0x07, init 0x00, over `len 00 payload`.
  - Then bytes `1B/1C/1D` between the delimiters are stuffed as `1B 02` / `1B 01` / `1B 03`.
  - There is no `F5` preamble.
- **CRC check (VERIFIED by me):** CRC-8/0x07 over `01 00 87` = `0xF7`. That matches the captured `1C 01 00 87 F7 1D`. The worked examples also check: `1C 01 00 40 AC 1D` (stop) and `1C 04 00 39 00 03 01 93 1D`.
- **Handshake:** the controller ignores commands until the handshake completes (§5.3). In 356 captured handshakes the replies were always `86` + 8 bytes and then `87`.
- adidooo tried the TM2 Manchester link on an ME3 and got **no response**. The two families really do differ.
- **Contradiction:** the pyrainbird README says LNK modules talk "over a slow **19200-baud** single-wire serial bus". No source is given, and it conflicts with both 9600 UART (ME3) and 2400 bit/s Manchester (TM2). Treat it as unreliable.

### 5.3 Handshake

REPORTED by biggestchungus, post #18, 8 Nov 2026. The arithmetic is checked by me.

```
→ 06 AA AA AA AA        module's challenge A (MSB first)
← 86 T(A) BB BB BB BB   controller's answer, then its challenge B
→ 07 T(B)
← 87
```

**T(x)** runs 13 times:

```
p = parity(x & 0x80718611)
x = ((x << 1) & 0xFFFFFFFF) | p
if x == 0: x = 0xFFFFFFFF
```

- VERIFIED by me: T(0x12345678) = `0x8ACF17EB`, which matches the published example.
- The TM2 interface needed this handshake: commands were NAKed `01` without it. REPORTED, rainbird-esphome SPEC §5.0.
- **Unconfirmed on the ME3.** adidooo thought the answers looked random. rainbird-esphome argues that came from analysing T(B) against A. If the ME3's mask differs, T is linear over GF(2), so about 32 captured (input, output) pairs determine it (INFERRED). Capturing a real LNK2 session on our ME3 settles this either way.
- **Unexplained:** only 54 % of the module's first frames were `06`.

### 5.4 ESP-TM2 link layer, for contrast

REPORTED by WIRE.md and the HA thread. It is also modelled in pyrainbird `testing/crypto.py`.

- Differential/Manchester at 2400 bit/s (208/416 µs pulses), MSB first, idle low.
- Request frame: `F5 F5 1C <len> <payload> <chk> 1D`. Reply frame: `F5 F5 F5 1C …`.
- `chk = (len + sum(payload)) & 0xFF`.
- The same `1B` stuffing.
- 2-byte requests are sent twice.
- VERIFIED by me: `CC0C381D0DB7EA00000101FFFF000000` with len 0x10 gives chk `EB`, as captured.

pyrainbird's emulator implements **only** this TM2 framing. It does not model the ME3 UART/CRC format.

---

## 6. ESP-ME3 configuration: the Universal / CDT "object protocol" (`0C` → `8C`)

### 6.1 Envelope

VERIFIED in pyrainbird `rainbird.py`.

```
0C 20 00 01 00 | 08 05 00 00 | 00 00 | 0C 00 00 00 | 00 05 00 00 00 | <len u16 LE> | <body>
```

The header constant is `_UNIVERSAL_REQUEST_HEADER = 0C200001000805000000000C000000000005000000`.

**Cross-check against adidooo.** adidooo's "routing" (configuration destination `08 05 00 00`, source `0C 00 00 00`) appears in pyrainbird's header at byte offsets 5–8 and 11–14 (INFERRED alignment). Two independent sources agree. adidooo also lists:
- a "module" destination `01 01 00 00`, with read `03`/`04` and write `01`/`02`;
- an event-log source `0E 00 00 00`.

pyrainbird's docs give "Manager IDs" (`0C` CDT, `09` irrigation, `03` time, `13` GUI, `0D` firmware/RCP, `18` session) at byte 11. That is consistent with byte 11 being the target subsystem (REPORTED, D).

### 6.2 Body

VERIFIED in pyrainbird `encode_universal_bunch_get_request` and `decode_universal`; matches adidooo.

```
read  : 07 0B <nblocks> ( <dataId u16 LE> <rank u8> (<start u16 LE> <end u16 LE>) × rank ) × n
reply : 08 0B <nblocks> ( <dataId> <rank> ranges… <elemSize u8> <values LE × count> ) × n
write : 05 0B <n> ( descr <type> values ) × n      → 06 0B 00     (adidooo; not in pyrainbird)
```

- Values are **little-endian**, unlike legacy SIP.
- The element size is carried in the reply, so the width is self-describing (01/02/04).
- pyrainbird notes a ≤255-byte payload limit, so it chunks requests: 5 programs and 25 stations per request.

### 6.3 ME3 data IDs

Both sources agree on these. Section 4 of pyrainbird `docs/PROTOCOL_UNIVERSAL.md` matches adidooo's object list.

| ID | Meaning | Dimensions on the ME3 |
|---|---|---|
| 0A / 0B | cycle / soak per zone | zone 0–21 |
| 0C | inter-station delay | — |
| 0D | global rain-sensor bypass | — |
| 10 | custom days | program × day 0–6 |
| 11 / 12 | cycle count (days left) / cycle interval | program |
| 13 | frequency type | program |
| 14 | rain delay (same value as SIP 36) | — |
| 15 | run times, in **seconds** | program × zone |
| 18 | seasonal adjust % (same value as SIP 30) | program |
| 1D | start times in minutes from midnight; 1440 = none (adidooo) | program × [0] × 0–5 |
| 26–2B, 3D, 3E, 4D, 4F, 50 | flow monitor and sensor configuration | various |

**Frequency coding for ID 13:**
- pyrainbird: 0 custom, 1 odd, 2 odd excluding the 31st, 3 even, 4 cyclic, 5 off.
- adidooo: 0 custom, 2 odd, 3 even, 4 cyclic.

These are consistent; pyrainbird's is the fuller list.

pyrainbird's docs also list Universal sub-protocols:
- front-panel session lock (`0114`…`0814`);
- RCP firmware update (payload types 15–23);
- 2-wire field-device commands.

All REPORTED from app decompilation, and **not needed** for basic control.

---

## 7. Other implementations and documentation

| Project | What it adds | Status |
|---|---|---|
| jbarrancos/pyrainbird (2017) → allenporter/pyrainbird | Original reverse-engineering of the LNK API; `tunnelSip` and AES from the first PyPI code (2017-08). | VERIFIED (git history) |
| bbreukelen/node-rainbird | Node port; credits jbarrancos; same SHA-256/AES-CBC/`tunnelSip`. | VERIFIED (code grep) |
| gu-zu/go-rainbird, drakej/rainbird-api | Go; same envelope and `tunnelSip`. | VERIFIED (code grep) |
| node-red-contrib-rainbird (maciejs20), ioBroker.rainbird, homebridge plugins | Same API. node-red README says newer LNK firmware is HTTPS-only; tested on ESP-ME3. | REPORTED |
| sjwright/rainbird-esphome | ESPHome replacement for an LNK2 on an ESP-TM2; SPEC.md is the best wire-level document; §9 covers the ME3. See `05-rainbird-esphome-prior-art.md`. | VERIFIED (read SPEC.md and README) |
| jmorrill/reignbird-irrigation, mdespeuilles/rainbird_advanced | Local apps and an HA integration over the LNK API; have their own protocol notes. | not read in depth |
| Rain Bird official | No public SIP or serial documentation found. Product pages only confirm the LNK2 plugs into the ESP-ME3/ESP-Me/TM2/RZXe accessory port. | — |

---

## 8. Open questions (ESP-ME3 focus)

1. **Is the ME3 handshake T() the same as the TM2's?** First experiment: capture a real LNK2 ↔ ME3 session at 9600 8N1 on J2/J4 with a floating logic analyser, then test T() against the (A, T(A)) pairs.
2. **The `00` role byte** after `len`: is it always `00`, and what does it mean?
3. Why were only 54 % of first frames `06`? Is it capture or un-stuffing error, or a resume-session path?
4. **Stuffing on requests:** must requests be escaped too? Presumably yes, since the ME3 frame is symmetric.
5. **Writing ME3 schedules via `05 0B`:** the envelope for writes and "module" routing (`01 01 00 00`) is described by adidooo only; it is not in pyrainbird.
6. **Undecoded replies:** `0B` 8-byte reply layout, `3D` replies, `62` replies, `4A` event IDs and timestamp epoch.
7. **Session lifetime:** does the controller drop the session after idle or on error? How often must the handshake be redone? Is there a timeout if the LNK2's ~100 ms polling stops?
8. **Controller firmware risk:** can a controller firmware update (pushed via the LNK2's cloud link) change the handshake? Our board must never let an LNK2 or the cloud update the controller.
9. **Legacy SIP schedule pages on the ME3:** does it NAK `20`/`21`? The pyrainbird emulator rejects them on Universal models, which is consistent with issue #632 showing ISK models NAK `00 20 03`. Not verified on a real ME3.
10. **Older LNK (gen 1) on the ME3:** same wire link? No source either way.
11. **Electrical:** receive-LED current on J2, and J4 idle with the LNK2 fitted.
12. **Lockout parameters** (3 vs 5 tries) and the 19200-baud claim in the pyrainbird README: unsourced, and conflict with other evidence.

---

## 9. Sources

- pyrainbird repo: https://github.com/allenporter/pyrainbird. Files read:
  - `pyrainbird/encryption.py`, `pyrainbird/async_client.py`, `pyrainbird/rainbird.py`
  - `pyrainbird/resources/sipcommands.yaml`, `pyrainbird/resources/models.yaml`
  - `pyrainbird/testing/stick.py`, `pyrainbird/testing/crypto.py`, `pyrainbird/testing/__init__.py`
  - `docs/RAINBIRD_PROTOCOL_SPEC.md`, `docs/SIP_POROTOCL_COMMON.md`, `docs/PROTOCOL_ESP_ME_TM2.md`, `docs/PROTOCOL_UNIVERSAL.md`, `docs/UNIMPLEMENTED_FEATURES.md`, `README.md`
- pyrainbird PRs and issues:
  - #650 LNK2 stick and framing emulator: https://github.com/allenporter/pyrainbird/pull/650
  - #667 multi-F5 preamble, cites LNK2 firmware symbols: https://github.com/allenporter/pyrainbird/pull/667
  - #659 Universal CDT bounds, 255-byte frame limit: https://github.com/allenporter/pyrainbird/pull/659
  - Issue #632 ARC8/RC2 Universal and lockout analysis: https://github.com/allenporter/pyrainbird/issues/632
- Original library: https://github.com/jbarrancos/pyrainbird (history included in the allenporter repo)
- Home Assistant forum, "Reverse engineering ACCESSORY port – Rain Bird ESP-RZX": https://community.home-assistant.io/t/reverse-engineering-accessory-port-rain-bird-esp-rzx/998452
  - Post #14 (banoz, firmware readable): https://community.home-assistant.io/t/reverse-engineering-accessory-port-rain-bird-esp-rzx/998452/14
  - Post #16 (adidooo, ESP-ME3 UART/CRC/handshake/object protocol): https://community.home-assistant.io/t/reverse-engineering-accessory-port-rain-bird-esp-rzx/998452/16
  - Post #18 (biggestchungus, handshake T()): https://community.home-assistant.io/t/reverse-engineering-accessory-port-rain-bird-esp-rzx/998452/18
  - Raw thread access was blocked by Cloudflare. I read it through a summarising fetch, and the details were confirmed against the rainbird-esphome SPEC, which quotes the same posts.
- sjwright/rainbird-esphome: https://github.com/sjwright/rainbird-esphome (`SPEC.md` §1, 2, 5.0, 7, 8, 9; `WIRE.md`; `README.md`)
- node-rainbird: https://github.com/bbreukelen/node-rainbird and https://www.npmjs.com/package/node-rainbird
- go-rainbird: https://github.com/gu-zu/go-rainbird; rainbird-api: https://github.com/drakej/rainbird-api
- node-red-contrib-rainbird: https://flows.nodered.org/node/node-red-contrib-rainbird
- Rain Bird LNK2 tech spec: https://www.rainbird.com/sites/default/files/media/documents/2022-06/d42005_24jn21_lnk2-wifi-tech-spec_en.pdf
