# Home Assistant

The module talks to Home Assistant over **MQTT**, with Home Assistant's **MQTT discovery**: once it's connected, the controller appears in Home Assistant by itself as a device. There's no custom integration to install and nothing to configure on the Home Assistant side beyond MQTT itself. Everything stays on the local network.

## Setting it up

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
