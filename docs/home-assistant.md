# Home Assistant

Two ways, with the same entities, the same access (role, zones, valve run length) and the same commands:

- **The ESPHome API (the default).** The module speaks ESPHome's native API, so Home Assistant's built-in ESPHome integration discovers it and asks for its key. No broker, nothing to install.
- **MQTT**, with Home Assistant's MQTT discovery, for anyone who already runs a broker.

Use one, not both, or the controller appears twice. Everything stays on the local network.

## The ESPHome API

`core/esphome.cpp` (protocol), `core/api_esphome.cpp` (entities, commands, settings), `net/esphome_server.cpp` (connections). Tested with `make test-esphome`, which drives the simulator with Home Assistant's own client library (aioesphomeapi), and against Home Assistant 2026.12.1 in Docker.

- **Port 6053**, advertised over mDNS as `_esphomelib._tcp` with ESPHome's TXT records (`mac`, `version`, `friendly_name`, `api_encryption`, `project_name`…), so Home Assistant lists it under Discovered.
- **Encrypted only:** `Noise_NNpsk0_25519_ChaChaPoly_SHA256`, with a 32-byte key the module makes on first start (base64 in the web page's Home Assistant section; `GET /api/esphome`, owner only). A client without the key gets "Bad indicator byte" (Home Assistant asks for the key); a wrong key gets "Handshake MAC failure" (Home Assistant says it's invalid). `PUT /api/esphome {"new_key":true}` replaces it; an ownership reset at the controller does too.
- **Who it says it is:** API 1.10, ESPHome version `2025.11.0` (what it implements), compilation time `Lawnbreak <version>`, project `Lawnbreak.Lawnbreak module` (Home Assistant shows "Lawnbreak module by Lawnbreak"), and the web page's port for Home Assistant's **Visit** link.
- **Entities:** read back from the MQTT discovery configs (`Api::mqtt_discovery`), so both offer the same thing. Text-valued sensors (Watering, Next watering, Weather skip, *zone* last watered) are text sensors; timestamps are ISO 8601 text sensors with the `timestamp` device class. ESPHome has no attributes, so Next watering's program and zones and Zone problems' notes are MQTT only. Keys are FNV-1 of `<kind>/<object id>`.
- **Commands** become the matching MQTT command (`Api::mqtt_command`), so they're checked against Home Assistant's access and logged as "Home Assistant". A valve says `IS_OPENING` before the controller is asked, then open once it confirms.
- **Changes:** states go out as they change (the countdown at most every 30 s). When the entity list changes (a rename, other access) the module disconnects; Home Assistant reconnects at once and reads the new list. Up to 4 connections.

## MQTT: setting it up

1. **In Home Assistant:** have the MQTT integration set up (Settings → Devices & services → MQTT), usually with the Mosquitto add-on as the broker. A broker user just for Lawnbreak is best.
2. **In the Lawnbreak app:** Settings → this controller → **Home Assistant** (owner only). Fill in:
   - the broker's address and port (1883, or 8883 with TLS),
   - the user and password,
   - what Home Assistant may do, then turn it on.
3. **Check:** the screen shows **Connected**, and a device named after the controller appears in Home Assistant.

The password is stored on the module and never sent back (`has_password`).

## What appears (one device per controller)

| Entity | What it does |
|---|---|
| `valve` per zone | Open waters the zone for the "valve run length", Close stops it. Named after the zone. |
| `button` Stop watering | Stops whatever is running |
| `button` Run *program* | One per program with zones (only when Home Assistant has every zone) |
| `number` Rain delay | 0–14 days |
| `number` Valve run length | How long a valve opened from Home Assistant runs (config) |
| `sensor` Watering | The zone watering now, or Idle |
| `sensor` Time left | Seconds left on the current zone |
| `binary_sensor` Dial on AUTO, Controller connected | |
| `sensor` Next watering | Timestamp of the next scheduled start; attributes: program, ends, zones |
| `event` Watering | `started`, `finished`, `skipped` (weather) and `schedule_changed`, for automations and the logbook |
| `sensor` Water used | Litres, `total_increasing`: shows in the **Energy dashboard** as water. Only when zones have flow rates (app → History) |
| `sensor` Zone problems | How many zones are flagged (walk test); the notes are attributes |
| `sensor` *zone* last watered | Per zone, off by default: turn on the ones you want |
| `sensor` Weather skip | Off, On, Water, or "Skip: 9 mm of rain…" |
| `switch` Skip for the weather, Pause *program* | **Manager** access only |

**Viewer access** gets sensors for each zone instead of valves, and no buttons. **Manager access** adds the pause and weather switches.

## The calendar

MQTT discovery has no calendar type (as of late 2026; there's an open feature request), so the schedule is also served as an **iCalendar feed**: `http://<module>:8080/api/calendar.ics`.
- **What's in it:** the next 14 days of planned waterings, worked out from the programs, run order, pause, rain delay and dial. Plus the last 14 days of what actually watered, one event per run, and weather skips as all-day notes.
- **Home Assistant:** use the built-in **Remote Calendar** integration with the feed URL, username `lawnbreak` and the calendar key as the password. It refreshes daily on its own. The app's Calendar screen gives an automation that refreshes it on the `schedule_changed` event as well.
- **Apple or Google Calendar:** the link with `?key=…`. The app has "Subscribe on this iPhone".
- **Access:** the feed is open while the controller is unclaimed. After that it needs the key, which anyone with access can see (`GET /api/calendar`) and a manager can replace (`POST /api/calendar/reset`).

## Access

Home Assistant gets its own access level on the controller, like a person's grant:
- **Watch only** or **water and stop**, for all zones or chosen ones.
- Zones outside its access aren't offered, and commands for them are refused and logged ("Not allowed to water zone 5").
- Whole programs need access to every zone.
- What it does shows as **Home Assistant** in the activity log and the history.

## Topics (`<base>` = `lawnbreak/<module id>`, the base prefix is configurable)

- **Status and state:**
  - `<base>/status`: `online` / `offline`, retained. The module's last will says `offline`.
  - `<base>/state`: JSON, retained, that every entity reads: `active`, `current`, `current_name`, `remaining`, `program`, `rain_delay`, `dial`, `connected`, `run_minutes`. It's published at once when anything changes, and for the countdown alone at most every 30 s.
- **Commands:**
  - `<base>/zone/<n>/set`: `OPEN` / `CLOSE`.
  - `<base>/stop/set`, `<base>/rain_delay/set` (days), `<base>/run_minutes/set`, `<base>/program/<A-D>/run`.
- **Discovery:** `homeassistant/<component>/lawnbreak_<id>/<object>/config`, retained. Entities that go away are withdrawn with an empty retained message. If Home Assistant restarts (`homeassistant/status` = `online`), everything is announced again.

## Code

- `firmware/core/mqtt.*`: MQTT 3.1.1 packets.
- `firmware/core/api_mqtt.cpp`: settings, discovery, state, commands.
- `firmware/core/api_calendar.cpp`: the planned schedule and the iCalendar feed.
- `firmware/net/mqtt_client.*`: the connection, with TLS via OpenSSL on the Pi.
- API: `GET/PUT /api/mqtt` (`docs/api.md`).
- Tests: the firmware tests, plus `tools/fake_broker.py`, a stand-in broker for testing without one.

## Troubleshooting

- **Everything goes Unavailable every few minutes:** something between the module and the broker drops the connection. Seen on 2026-11-25 with the broker on a different subnet (VLAN) from the module, behind the main router: every connection died about a minute in. Connecting to the broker's address on the module's own network fixed it. To see it for yourself, `PUT /api/mqtt {"debug":true}` logs each packet to the journal (`journalctl -u rbmod`). Unanswered `out type 12` lines (pings) with no `in type 13` (replies) mean the network is eating them. The setting isn't saved.
- **The module logs** every connect and the reason for every failure (`mqtt: …`).
