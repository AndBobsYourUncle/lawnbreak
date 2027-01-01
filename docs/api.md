# Module API (v1)

Served by the module on port **80** (the ESP32 module) or **8080** (`rbmod` on a Raspberry Pi). Found by Bonjour as **`_lawnbreak._tcp`**
(TXT `api=1`). The built-in web page, the iOS app and later Home Assistant all use this API.
Until a phone claims the module, anyone on the local network can use it. After that, requests must be
signed by a phone with access (see Access below).

Every response is JSON. Commands wait for the controller's acknowledgement, up to 5 s, and return
`{"ok": true, "status": {...}}` (the fresh status) or `{"ok": false, "error": "..."}`.

| Method | Path | Body | Notes |
|---|---|---|---|
| GET | `/api/status` | | Full state (below) |
| GET | `/api/events` | | Server-Sent Events: `event: status` with the full state at once and on every change (about once a second while the clock ticks), plus `: ping` every 15 s |
| GET | `/api/info` | | `{"product":"lawnbreak","api":1,"id":"lb-0123456789ab","name":"Home"}`. `id` is stable for the module (from the OS machine-id on the Pi, the eFuse MAC on the ESP32); clients key their fleet on it, not on the address |
| PUT | `/api/info` | `{"name":"Front yard"}` (40 chars max) | `{"ok":true,"info":{…}}`. The name lives on the module, so every phone sees it. `/api/status` and the event stream also carry `id` and `name` |
| PUT | `/api/programs/{A-D}/meta` | `{"name":"Back lawn","tag":"Lawn","applied":"custom|0101010|1|06:12","smart":{"on":true,"win_from":180,"win_to":540,"groups":["Back lawn"]}}` (any of them; name 40 chars, tag 24, applied 200). `name` is the owner's name for the program, kept on the module. `smart` (any of its keys): smart watering on this program, its start window (minutes after midnight, not across midnight) and the zone groups (each zone's `group`) it waters. Turning it on needs a lawn whose zones have their rate, the weather location, and a program that isn't in the run order. A lawn is in one smart program at most: adding it here takes it out of another, which turns off if it has none left. While it's on, `PUT /api/programs/{A-D}` is refused (409): smart watering sets the days, start times and run times. When nothing is due it leaves one day on in the controller, always 2 to 6 days ahead, because the controller blinks its alarm (NO WATER DAYS) at a program with no day on; `days` then reads all false, unless the nightly check hasn't run for 36 hours, when that day may really water. Every program in `GET /api/programs` carries `"smart"` | `{"ok":true,"programs":{…}}`. Fleet metadata kept on the module: `tag` names the fleet program it belongs to; `applied` is the schedule the fleet last wrote, so clients can tell "in step" from "changed here". Both come back on every program in `GET /api/programs` |
| POST | `/api/programs/{A-D}/pause` | `{"note":"leak on zone 3","starts":["07:50"]}`, both optional | `{"ok":true,"programs":{…}}`. Needs manager. The module keeps the program's start times and clears them on the controller, so it doesn't run. `starts` is for a program whose times were already removed by hand. Pausing again only updates the note. While paused, `PUT /api/programs/X` with `starts` changes what it resumes with, not the controller. Start times added at the controller's own panel end the pause |
| POST | `/api/programs/{A-D}/resume` | `{"starts":["07:00"]}`, optional | Needs manager. Writes the saved times back (or these). 409 if it isn't paused, 400 if it has no times to resume with |
| PUT | `/api/order` | `{"order":["A","B","D"],"own_days":["D"]}`; `[]` clears it | **Run order.** Needs manager. B starts when A finishes, from A's start times, on A's days. Programs listed in `own_days` keep their own days; only their start time is set. Put them at the end so they never delay the others on days they don't run (the app's overlap fix does that). The module writes B's start times and days to the controller, so the controller still runs both on its own. It keeps them right when A changes: through the API at once, and from the controller's own panel within about a minute (the module re-reads programs every minute). A paused program takes no time; a paused follower keeps its computed time for when it resumes. If the chain would cross midnight, nothing is written and `order_problem` says why. `GET /api/programs` carries `"order"`, `"order_own_days"`, `"order_problem"`, and per program `"follows"` and `"name"` |
| POST | `/api/zones/{n}/run` | `{"minutes": 1-199}` | Manual run (`4B 00 n m`). Queues behind a running zone, like the app |
| GET | `/api/calendar.ics` | | The watering calendar (iCalendar): 14 days ahead from the programs, and 14 back from the history. Open while unclaimed; after that, `?key=` or HTTP Basic (`lawnbreak` / key) |
| GET | `/api/calendar` | | `{"user":"lawnbreak","key":"…","path":"/api/calendar.ics"}` (makes the key on first use) |
| POST | `/api/calendar/reset` | | A new key; the old one stops working. Needs manager |
| GET / PUT | `/api/esphome` | `{"enabled", "new_key": true, "role", "zones", "run_minutes"}` (any may be left out) | **Home Assistant through its ESPHome integration** (`docs/home-assistant.md`). Owner only, GET too: it returns the `key` (base64) Home Assistant asks for, `port` and `connected` (how many). `role`, `zones` and `run_minutes` are shared with `/api/mqtt` |
| GET / PUT | `/api/mqtt` | `{"enabled","host","port","tls","user","pass","base","discovery","role":"viewer"|"operator"|"manager","zones":"1,2","run_minutes"}` (any may be left out) | **Home Assistant over MQTT** (`docs/home-assistant.md`). PUT needs owner. GET never returns the password (`has_password`) and adds `connected`, `error`, `topic` |
| GET / PUT | `/api/rules` | `{"label":"Hillsboro summer","days":"any"|"weekdays"|"odd"|"even","weekdays":bits (Sunday = 1),"no_from":480,"no_to":1080}` (any may be left out; -1 = no window) | **Local watering rules**, kept on the module so every phone sees them; PUT needs manager. The module doesn't enforce them: the app checks programs against them (allowed days, and whether a run, or a whole run order, touches the no-watering hours) and offers fixes. Copy them to other controllers at the same site from the app |
| GET | `/api/weather` | | Weather skip settings and the last check: `{"enabled","lat","lon","rain_mm","freeze_c","wind_kmh","can_fetch","last":{"at","ok","skip","knows_past","rain_past","rain_next","min_temp","max_wind","reason","source","error","action"}}` |
| PUT | `/api/weather` | any of `enabled, lat, lon, rain_mm, freeze_c, wind_kmh` | Needs manager. The location is rounded to 2 decimals (about 1 km) when stored. In the half hour before the day's first scheduled watering, the module fetches the forecast from Open-Meteo (falling back to MET Norway, which only forecasts) and skips on rain in the last day or the next (`rain_mm`), a low at or below `freeze_c` in the next 6 h, or wind at or above `wind_kmh` in the next 3 h (0 = off). A skip is a one-day rain delay on the controller. An existing rain delay is left alone, and a failed check retries every 5 minutes, then waters as scheduled. Each outcome goes in the activity log; a skip is also a `zone 0 / "skip" / "weather"` history entry with the reason in `who` |
| POST | `/api/weather/check` | | A dry run: fetch and decide now, change nothing. Returns `/api/weather` |
| GET | `/api/smart` | | Smart watering (zones also carry `use_k`, `hold_k`, `looks`, `new_until`, `group`, `program` (the smart program that waters it, `""` none; `on` is true when one does) and, after a nightly plan, `use_in` (the day's expected use); `cool`; plan zones `cycle_seconds`; the plan `starts_min`; `ask`: the waiting check-in or null; the plan's `ahead`: start times (unix) of the waterings expected after it, from a week of forecast, whose days are on in the program too; `also_in`: `[{"zone","program","seconds"}]`, managed zones that another program with start times also waters, so they'd get water twice): `{"check_ins","cool","plan_at","programs":[{"program":"D","smart":{"on","win_from","win_to","groups"},"plan":{"at","ok","water","deferred","start","start_min","loss","sunrise","summary","zones":[{"zone","need_in","seconds","wind_mph","loss","why"}]}}],"zones":[{"zone","on","program","rate_in_hr","plant","soil","sun","adjust","deficit_in","bucket_in","kc","group"}],"error"}` (`programs`: those with smart watering on; a `plan` is null until the first plan) |
| PUT | `/api/smart` | any of `check_ins`, `cool` (a short 1-3 pm spray on cool-season grass on 100 °F days), `zones: [{zone, rate_in_hr, heads, group, plant, soil, sun, sun_from, sun_to, slope, adjust, deficit_in, new_days}]`; `new_days` (0-60; 0 ends it): a new lawn, kept damp with three short waterings a day and left out of the morning plan until `new_until` (shared by the lawn); `sun_from` / `sun_to` (minutes after local midnight, -1 none): in direct sun from / until, as seen the day they're set (`sun_at`, set by the module). From that day's sun they become the height of what shades the zone (east for the morning, west for the afternoon), so the shade times follow the sun through the year; each hour's ET0 counts in full in sun and half in shade. Both -1: the `sun` preset; `group` (up to 40 characters, "" = on its own) makes zones one lawn or bed: a zone joining takes the group's plant, soil, sun, fine-tune and learned values; a change to plant, soil or fine-tune on one zone is copied to the rest (sun stays each zone's own), a look at one teaches them all, check-ins ask about the group by name, and when one zone of a group is due the others at least a quarter used water too. Sprinklers (`rate_in_hr`, `heads`), sun and the balance stay per zone | Needs manager. Zones merge by number. `plant`: `tall_fescue, kentucky_bluegrass, perennial_ryegrass, fine_fescue, cool_grass, bermuda, st_augustine, zoysia, buffalograss, warm_grass, shrubs, trees, natives, vegetables`; `heads` (what the sprinklers are, for display: `spray, rotor, rotary, drip, bubbler, measured`); `soil`: `sand, loam, clay`; `sun`: `full, part, shade`; `adjust` 0.5-1.5. Smart watering is turned on per program (`PUT /api/programs/{A-D}/meta`, `smart`); `enabled`, `program`, `win_from`, `win_to` and a zone's `on` are refused here. Every evening at 20:00 the module updates each watered zone's water balance in inches (the forecast's FAO-56 ET0 x the plant's coefficient (by month for grasses, from UC's turf coefficients) x sun x what it has learned, less rain over 0.1 in, less what ran from the run history, net of an estimated wind and evaporation loss), and when a zone has used half of what its roots hold (or can't wait for the next allowed day), plans it for tomorrow at the start time in the window with the lowest score: water lost to wind and to evaporation (from the forecast's hourly ET0 at the run time), plus 1% per hour the leaves stay wet before sunrise (or all night, for an evening run), outside the rules' no-watering hours. A zone that can wait holds off when at least half its need is forecast as rain; a zone a third used tops up before 100 °F or more. Zones whose sprinklers outpace the soil (spray heads on loam or clay) go on in cycles (at most 0.25 in a cycle on loam, 0.15 clay, 0.5 sand; up to 6), with 30, 60 or 15 minutes between to soak in. If tomorrow is windy, the day after clearly calmer and allowed, and every due zone can wait, it waits a day. Each smart program is planned for its own lawns and window, in order A to D, each fitting around the waterings the ones before it planned. A plan is written into its program: its start times, each zone's minutes (0 for zones not due), seasonal adjust 100%, and only the days it expects to water this week; a paused program isn't written. Logged in the activity log. Details: `core/smart.cpp` |
| POST | `/api/smart/preview` | | Each smart program's plan from now, changing nothing. Returns `/api/smart` with those plans |
| POST | `/api/smart/run` | | The evening run now (writes the smart programs; 409 if none is on). Needs manager |
| POST | `/api/smart/report` | `{"zone": 3, "looks": "dry" \| "fine" \| "soggy"}`, or `"zones": [3]` in place of `zone` | Needs manager. The owner looked at a lawn. `zone` means its whole group; `zones` means only those zones. The balance is brought up to now, then each of them learns from its own waterings (capped steps, 0.5-1.6): dry soon after a watering means it holds less (`hold_k` down); dry when the model says it has plenty means it uses more (`use_k` up); fine when the model says it's well used means it holds more or uses less; soggy the day after a watering means it got more than it can take at once (`hold_k` down), otherwise it dries slower (`use_k` down). Dry sets the balance to due, soggy to full. Returns `{"learned": "plain words", "smart": /api/smart}` and logs it. Check-ins (on unless PUT `/api/smart` `{"check_ins": false}`; the notification also has a Stop asking button): between 17:00 and 19:00 the module may ask about one zone a day (a `look` alert with `zone`, answerable from the notification): one it thinks is about due, or one well watered in the last day. Each zone is asked at most every 3 days, 2 more for each answer it has had, up to 2 weeks. The waiting question is `ask` in `/api/smart` |
| GET | `/api/history/{days}` (or `?days=`) | | `{"runs":[{"t":unix,"s":seconds,"zone":10,"program":"A"|"manual","source":"schedule"|"app"|"controller","who":"Nick","litres":450.0,"running":true?}],"days":7}`. Every zone run the module saw, oldest first, 35 days by default (max 400). `source`: a program at one of its start times is the schedule; a run started through the API in the minute before is the app (and who); anything else was started at the controller. `litres` appears when the zone has a flow rate. Kept in `history.log` beside the state file |
| PUT | `/api/zones/{n}/flow` | `{"lpm": 37.9}` (0 clears it) | The zone's flow in litres per minute, for water use. Status zones carry `"flow_lpm"` |
| PUT | `/api/zones/{n}/note` | `{"note": "leak at the head"}` (120 chars; `""` clears it) | A problem flagged on a zone (walk test, or by hand), kept on the module so every phone sees it. Status zones carry `"note"` and `"note_at"`. An operator with access to the zone may set it. Photos stay on the phone |
| PUT | `/api/zones/{n}` | `{"name": "..."}`, `{"kind": "lawn"}`, `{"group": "Back lawn"}` and/or `{"hidden": true}` | Zone name, stored on the module (40 chars; `""` resets it). `kind` is what it waters: `lawn`, `beds`, `planters`, `drip`, `trees`, the owner's own words (24 chars, e.g. `"Veggie patch"`), or `""`; status zones carry `"kind"`. The app uses it for Keep dry's "the lawn", so beds and drips keep their watering. `hidden`: a zone that isn't in use; status zones carry `"hidden": true` and the apps leave it out (Today, programs unless they water it, Keep dry, the walk test, the watch, Siri). The controller still has it. `group` (40 chars, `""` for none): the lawn or bed the zone is part of; status zones carry `"group"`, and a zone joining a lawn takes its smart watering ground settings |
| POST | `/api/stop` | | Stop all watering (`40`) |
| POST | `/api/advance` | | Skip to the next zone (`42 00`) |
| POST | `/api/programs/{A-D}/run` | | Run a program now (`38 p`) |
| PUT | `/api/rain-delay` | `{"days": 0-14}` | Object 0x14 write, as the Rain Bird app does |
| GET | `/api/web` | | Open. The web page's login: `{"password_set","claimed","role","min_length"}` |
| POST | `/api/web/setup` | `{"password"}` | Open, unclaimed only. Starts the dial proof (OFF, then AUTO, within 2 min, followed with `GET /api/claim`, which adds `"web":1`). Then the controller is claimed by the **Web page** member (owner) with this password |
| POST | `/api/web/reset` | `{"password"}` | Open. Forgot password: a new one after OFF and back to AUTO **three** times within 2 min (`"web":2`). Logs every browser out. A Web page member the owner had limited is made owner again, like an ownership reset |
| POST | `/api/web/unclaim` | | Open, when claimed. Reset access: after OFF and back to AUTO **three** times within 2 min (`"web":3`), everyone is removed (phones, invites, the page password and its sessions, alert destinations, the Home Assistant broker, remote access) and the calendar gets a new key. The controller is unclaimed. Programs, zone names, flow rates, weather, rules and history stay |
| GET / PUT | `/api/clock` | PUT `{"sync":bool}` and/or `{"tz":"America/Los_Angeles"}` | **Keep the controller's clock right** (on by default; PUT needs manager). GET: `{"sync","tz","zone_now":"PST","controller":"2026-11-25 11:30:12","drift_s","last_set"}`. Every 10 min the module compares the controller's time and date with its own and, if they differ by 90 s or more, sets both (SetCurrentTime 0x11, SetCurrentDate 0x13) and reads them back. Not while watering, not within 3 min of midnight, not again within the hour. Logged as "Set the controller's clock to 07:20 (it was 12 min slow)". **Time zone:** `tz` is the owner's zone by name (the app sends the phone's when claiming); the module runs its clock on that zone's POSIX rule from `core/tz_table.cpp` (generated by `tools/gen_tz.py` from the tz database, every zone iOS offers), so daylight saving needs no zoneinfo on the device. `""` means the device's own zone (the Pi's) |
| POST | `/api/update` | the firmware image (`lawnbreak.bin`), as the body | **Updates over Wi-Fi** (ESP32 modules; `GET /api/info` has `"updates":true` and `"version"`). Owner only. Up to 3 MB. The module checks it's Lawnbreak firmware for this chip, writes it to the spare app slot, replies `{"ok","version","restarting":true}`, and restarts into it. If the new firmware doesn't run cleanly for a minute, the next restart goes back to the old one. On the Pi: 404 (`deploy/install.sh` updates it) |
| GET | `/api/update` | | **The published release** (`docs/releases.md`): `{"current","latest","notes","page","available","checked","error","busy"}`. Checked every 6 hours |
| POST | `/api/update/check` · `/api/update/install` | | Owner only. `check` reads the release file now. `install` (202) downloads the latest release, checks its size and SHA-256, installs it and restarts; follow `GET /api/update` and `/api/info` |
| GET | `/api/wifi` | | The module's own Wi-Fi (the ESP32; on the Pi `{"managed":false}`, the operating system runs it): `{"joined","ssid","rssi","ip","own","own_on","note"}`. `own` is its open setup network ("Lawnbreak-1A2B"), up while it has no network of yours or has lost it for two minutes; while it's up, any page a phone asks for is the web page (a setup portal) and every DNS name is the module. `note` says how the last change went |
| GET | `/api/wifi/scan` | | `{"networks":[{"ssid","rssi","secure"}]}`, strongest first |
| PUT | `/api/wifi` | `{"ssid","sealed"}` | Join a network. `sealed` is the password sealed to the module's box key (`core/seal.hpp`: ECDH P-256, HKDF, HMAC-SHA256 keystream, HMAC tag; the page's `LBSeal.sealFor`), because the setup network is open. Owner only once claimed. It tries the network for up to 25 s and keeps the one it had if that fails; the reply comes first (the asking phone may be about to lose the module) |
| POST | `/api/wifi/done` | | The phone has seen how it went: takes the module's own network down now, if it has joined another. Otherwise it stays up for 5 minutes after a setup. Open to anyone: it can only close the setup network |
| POST | `/api/wifi/app` | | The app is setting this module up: for a minute, an iPhone's internet check on the setup network passes, so the web page doesn't open over the app |
| GET / PUT | `/api/mowing` | PUT `{"group":"Back Lawn","height":3.5}` (inches, 0.5 to 6; `null`: the recommended one; `"from":"Old name"` moves a renamed group's mowing) | **Mowing** (docs/mowing.md; PUT needs manager). `hot`: over 95 °F today. `groups`: each zone group's `lawn`, `ok`/`why`, `height` (`own_height`: set by the owner), `recommended`, `raised` (up for summer), `low`/`top`, `mow_at` (1.5 x height), `days` (about how long between cuts now), `state` (`resting`, `unknown` (none logged), `wait`, `due`, `late`), `now_in` (estimated height), `last`, `from`/`to` (the window for the next cut), `pace` (learned, 1 = as the table says) and `log`. Uses `/api/feeding`'s climate |
| POST | `/api/mowing/mowed`, `/api/mowing/unmowed` | mowed: `{"group","cut":"tips" \| "third" \| "more"}` (`cut` may be left out), `"at"` (default now); unmowed: `{"group","at"}` | Log a mowing, and learn from how much came off, or take one back (manager). Returns `/api/mowing`. The last 40 per group are kept |
| GET / POST | `/api/valves` | POST `{"zones":[4,5],"lat":10.1234567,"lon":-20.7654321,"accuracy_m":4.5,"source":"phone","point":"V001","note":"3 ft left of the hose bib"}` (`lat` and `lon`, a `note` of up to 120 chars, or both) | **Valve boxes**: where each one is buried and which zones' valves are in it (POST needs manager). Returns `{"valves":[{"id","zones","lat","lon","accuracy_m","source","point","photo","note","at"}]}` (`photo`: when it was taken, left out without one); `source`: `phone`, `map` (placed by hand) or `survey`; `point`: its id in the survey, up to 40 chars, so importing it again updates the same box. `lat`/`lon` are left out for a note alone. A zone is in one box: saving it in another moves it, and a box with no zones left goes. The spot is exact, so it isn't in the status or sent to Home Assistant, and someone limited to some zones only gets those zones' boxes |
| PUT / DELETE | `/api/valves/controller` | `{"lat":10.1,"lon":-20.7,"accuracy_m":4.5,"source":"phone","note":"Garage"}` (`lat` and `lon` needed) | Where the controller itself is (manager; `"place"` in the features). `GET /api/valves` then also has `"controller":{"lat","lon","accuracy_m","source","note","at"}`, except for someone with only some zones. Returns `/api/valves` |
| PUT / DELETE | `/api/valves/{id}` | PUT: the whole box, as for POST (`point` left out: kept; `source` left out: kept unless it moved) | Change or remove a valve box (manager). Returns `/api/valves` |
| GET / PUT / DELETE | `/api/valves/{id}/photo` | PUT: the photo itself as the body, JPEG or HEIC, up to 40,000 bytes | A valve box's photo, kept on the module (PUT/DELETE need manager, and return `/api/valves`). GET returns the image. 503 if there's no room; the one it had stays |
| POST | `/api/backup` | `{"to":"<P-256 public key, 128 hex>"}` | Everything the module keeps, its keys included, sealed to that key (`core/seal.hpp`): `{"id","name","at","sealed"}`. An owner's phone only (docs/moving-a-module.md). Too big for a relay |
| POST | `/api/restore` | `{"sealed"}`: a backup's contents, sealed to this module's `box` key, up to 1 MB | Take on another module's backup, id and keys included, then restart as it (owner's phone, on a claimed module). `features` has `restore` where it can |
| GET / PUT | `/api/feeding` | PUT `{"group":"Back Lawn","area_sqft":2000,"clippings":true,"budget":0,"bag":{"n":32,"p":0,"k":10,"slow":null}}` (any may be left out; `"bag":null` clears it; `"from":"Old name"` moves a renamed group's feeding) | **Feeding** (docs/feeding.md; PUT needs manager). `climate`: the yard's year (`ok`, `loading`, `located`, `years`, `from`, `month_c` (12 monthly means, °C), `first_frost`/`last_frost` (day of the year, -1 none), `error`), learned once from Open-Meteo's archive (ten requests of a year each to archive-api.open-meteo.com, with the rounded location) after the first GET or a group's setup, and again after a year. `groups`: each zone group's `plant`, `soil`, `lawn` (a grass), `warm`, `settings`, `ok`/`why`, `gp` (12 monthly growth potentials, 0-1), `year_n` and `dose_cap` (lb N per 1,000 sq ft), `resting`, `given_this_year`, `plan` (the next twelve months' feedings: `date`, `n`, `lb` of the bag for the lawn, `done`), `next` (index, -1 none) and `log` |
| POST | `/api/feeding/fed`, `/api/feeding/unfed` | fed: `{"group","lb":3.1}` (or `"n"`, lb N per 1,000; neither: the planned dose), `"what":"iron"` for iron (no N), `"at"` (default now); unfed: `{"group","at"}` | Log a feeding or take one back (manager). Returns `/api/feeding`. The last 40 per group are kept |
| GET / POST / DELETE | `/api/dry`, `/api/dry/preview`, `/api/dry/{id}` | POST `{"label":"Party","start":unix,"end":unix,"before_s":28800,"after_s":0,"zones":"10,11"}` (`zones` left out or `""`: the whole lawn) | **Keep dry** (POST/DELETE need manager; preview is read-only). A time some or all of the lawn must stay dry. From `before_s` ahead of `start` until `after_s` after `end`, the module skips *scheduled* watering of those zones as it starts: Advance (`42 00`) when the program has unprotected zones left, Stop when it doesn't. Schedules aren't changed, so nothing needs putting back. Manual runs are left alone. Each event lists its `skips` (from the planned waterings, zone by zone); `/api/dry/preview` returns the same for an unsaved event. `GET /api/status` has `"dry":{"id","label","until","zones"}` while one is on. Logged as "Kept dry for Party: skipped Zone 10 (Back lawn)", in history as a `dry` skip, and to Home Assistant as a `skipped` event. Smart programs plan around events: nothing is planned inside one, and a zone is topped up the morning before only when it couldn't last until the first morning after (its plan says "topping up before Party"). At most 10 events; a week long at most; forgotten a day after they end |
| POST | `/api/web/login` | `{"password"}` | `{"token","role"}`: a session for 30 days, sent as `Authorization: Bearer <token>` (or `?session=` on `/api/events`, which EventSource can't send headers to). Five wrong passwords lock logins for a minute. The password is kept as PBKDF2-SHA256 (20,000 rounds, salted), never as typed |
| POST | `/api/web/logout` | | Ends the session in the `Authorization` header |
| PUT | `/api/web` | `{"password","role"?}` | Needs owner (from the app): turns on the web page with a password, as `role` (default owner). It's the **Web page** member in `/api/grants`, limited or removed like anyone; removing it turns the page off |
| DELETE | `/api/web` | | Needs owner: turns the web page password off |
| GET | `/api/programs` | | All four programs (below). Read from the controller at connect, every minute, and on refresh |
| POST | `/api/programs/refresh` | | Re-read the programs now (after editing on the controller's front panel) |
| PUT | `/api/programs/{A-D}` | partial program | Only the fields sent change. Written like the Rain Bird app does (3 object writes), then read back |
| GET | `/` | | The built-in web page |

### Setup over Bluetooth

While it's waiting to be set up (no Wi-Fi saved, or none for 2 minutes), an ESP32 module can be found over Bluetooth LE as
`Lawnbreak-` and four characters: service `8f1e0a10-6a3c-4d0b-9b1e-4c4252454b01`. Write requests to characteristic `…02`;
replies come as notifications on `…03`. Bluetooth is off the rest of the time.

- A request is `PUT /api/wifi\n`, any `x-lb-…: …\n` signature headers, `\n`, then the body. A reply is `200\n`, then the body.
- Both are cut into pieces that fit the connection. Each starts with a byte: 1 for the first, 2 for the last, 3 for both.
- Only `GET /api/info`, `GET /api/wifi`, `GET /api/wifi/scan`, `PUT /api/wifi`, `PUT /api/clock` and `POST /api/wifi/done`
  are answered, under the same access rules as over Wi-Fi: a claimed module's network is only its owner's to change.
- It doesn't pair or encrypt. The Wi-Fi password is sealed to the module's key, as it is on the open setup network.

HTTP codes: 200 ok, 400 bad body, 404 unknown path, 409 refused (by the controller or validation),
503 not connected to the controller.

## Status

```json
{
  "api": 1,
  "connected": true,
  "state": "connected",            // starting | handshake | connected | retrying
  "error": "",                     // why it's retrying, when it is
  "model": 9, "protocol": "2.12", "firmware": "3.11.1",
  "time": "11:41:48", "date": "2026-11-25",   // the controller's own clock
  "dial": "auto",                  // auto | off
  "rain_delay_days": 0,
  "rain_sensor": 0,                // raw 3E value
  "running": false,
  "zones": [{"zone": 1, "name": "Zone 1", "active": false}, ...],
  "current": {"zone": 11, "name": "Back lawn", "program": "manual", "remaining_s": 53},   // or null
  "queue": [{"zone": 11, "program": "manual", "remaining_s": 53}],
  "version": 16                    // bumps on every change
}
```
`program` is `"manual"` or `"A"`–`"D"`. `remaining_s` counts down once a second, as polled from the controller.

## Programs

```json
{"programs": [{
  "program": "A",
  "seasonal_pct": 100,            // 0-300
  "mode": "custom",               // custom | cyclic | odd | even   (custom and odd confirmed on our ME3)
  "mode_raw": 0,
  "days": [false, true, false, true, false, true, true],   // Sunday first; used by "custom"
  "cycle_days": 2, "days_left": 0,                          // used by "cyclic"
  "starts": ["07:00"],            // up to 6, sorted; empty = the program never starts by itself
  "run_times": [{"zone": 1, "name": "Zone 1", "seconds": 0}, ...],   // every available zone
  "total_s": 2700
}], "read_ms_ago": 1200}
```
PUT body, any subset: `{"seasonal_pct": 90, "mode": "custom", "days": [...7], "cycle_days": 3,
"starts": ["06:15", "18:30"], "run_times": [{"zone": 2, "minutes": 7}]}` (`seconds` or `minutes`, 0–199 min).
`status.programs_stamp` changes whenever the programs are re-read, so a client knows to fetch them again.

## Access (keys, not accounts)

Unclaimed modules are open, as above. Once claimed, every request except `GET /api/info`, the claim routes and invite redemption must be signed by a phone with access, and that includes `GET /api/events`. The design is in `docs/fleet.md`, the code in `firmware/core/auth.*`, and a reference client in `tools/lb.py`.

**API keys, for integrations** (Homebridge, Node-RED, scripts). An owner makes one in the app (Settings → the
controller → People → Integrations) or on the web page (Settings → Integrations), or with `POST /api/keys`
`{"name":"Homebridge","role":"operator","zones":"2,3","expires_days":0}` (owner only). The reply carries the key
once: `lbk_` + 32 hex characters. The module keeps only its SHA-256. Send it as `Authorization: Bearer lbk_…` with
any request in this document, or as `?api_key=lbk_…` where headers can't be sent (`/api/events` from EventSource).
A key is a member of the access list like a phone: role viewer, operator or manager (never owner: managing access
stays with people), optionally some zones and an expiry. It's listed in `GET /api/grants` with `"kind":"key"`
(phones `"phone"`, the web page `"web"`), changed with `PUT` and revoked with `DELETE /api/grants/{id}`. What it does
is in the activity log under its name. Keys work on the controller's network; from away, a script needs the
relay's tunnel (`tools/lb.py --relay`).

```
curl -H 'Authorization: Bearer lbk_…' http://<controller>:8080/api/status
curl -H 'Authorization: Bearer lbk_…' -X POST http://<controller>:8080/api/zones/3/run -d '{"minutes":5}'
```

**Signature headers:**
- `X-LB-Key`: the first 16 hex characters of the phone's P-256 public key.
- `X-LB-Time`: unix seconds, within 5 minutes of the module's clock.
- `X-LB-Sig`: hex r‖s, an ECDSA P-256 signature over SHA-256 of `METHOD \n PATH \n TIME \n hex(SHA-256(body))`.
- Each signature works once (replay guard).

**Roles:**

| Role | Allows |
|---|---|
| viewer | `GET` everything |
| operator | also run, stop and advance zones, and rain delay; may be limited to some zones, and then whole programs are off limits |
| manager | also programs, zone names and fleet tags |
| owner | also the module's name, people and invites |

**Routes:**

| Method | Path | Who | Body → reply |
|---|---|---|---|
| GET | `/api/claim` | anyone | `{"stage":"unclaimed"\|"turn_off"\|"turn_back"\|"claimed"\|"expired","claimed":bool,"seconds_left":n}`, plus `"turns_left":n,"reset":bool` while one is in progress |
| POST | `/api/claim` | anyone, while unclaimed | `{"key":"<128 hex X‖Y>","name":"Nick"}`. Then turn the controller's dial to OFF and back to AUTO within 2 minutes; the module watches the dial and makes that key the owner. While someone else's claim is in progress, another key gets 409 |
| POST | `/api/claim` with `"reset":true` | anyone, once claimed | **Ownership reset** for an owner who lost their phone: turn the dial OFF and back to AUTO **three** times within 2 minutes. Every grant and invite is then removed and this key becomes the only owner. It is logged as "Reset ownership at the controller". Like claiming, it needs a phone to ask and someone at the controller, so it can't happen by accident or from afar |
| GET | `/api/whoami` | any signed phone | the caller's grant |
| GET | `/api/activity` | viewer+ | `{"activity":[{"t","who","what"}…]}`, newest first, last 100 |
| GET | `/api/grants` | owner | `{"grants":[…],"invites":[…]}` |
| PUT | `/api/grants/{id}` | owner | `{"role"?, "zones"?: "1,2", "expires"?: unix}` |
| DELETE | `/api/grants/{id}` | owner, or the phone itself | the last owner can't be removed |
| POST | `/api/invites` | owner | `{"role","zones":"1,2","access_days":30,"label":"Maria (gardener)"}` → `{"secret", …}`. Usable once, within 7 days; only a hash of the secret is stored |
| DELETE | `/api/invites/{id}` | owner | cancels an invite |
| POST | `/api/invites/redeem` | anyone holding the secret | `{"secret","key","name"}` → `{"you":grant,"info":…}` |

The app's invite link is `lawnbreak://join?u=<module address>&id=<module id>&n=<name>&s=<secret>`.

## Debugging the link

For working out a controller Lawnbreak doesn't support yet ([`compatibility.md`](compatibility.md),
[`onboarding-a-controller.md`](onboarding-a-controller.md)). Open while unclaimed; needs manager once claimed. Each
step pauses the module's own session (`"state":"debug"` in `/api/status`) until two minutes after the last one, then
it reconnects by itself.

| Method | Path | Body | What |
|---|---|---|---|
| GET | `/api/debug` | | `{"paused_s","probe","backup","log"}`: seconds left in the pause, the newest probe report, whether a backup was taken, and the last 300 lines of what debugging sent and heard |
| GET | `/api/debug/probe` | | The newest probe report. One runs by itself the first time a controller fails 10 connection attempts in a row |
| POST | `/api/debug/probe` | | Run the read-only probe (about 6 s): listen, the handshake step by step, then `02`, `0B` and `03 00` on the slow link and on the fast link. The report: `verdict`, `model`, `idle`, `handshake`, `slow`, `switch`, `fast` |
| POST | `/api/debug/listen` | `{"ms":2000}` | Record the receive line for up to 5000 ms without sending |
| POST | `/api/debug/handshake` | | The module's own handshake. Ends on the fast link if it works (`{"ok","error","edges"}`) |
| POST | `/api/debug/manchester` | `{"frames":"06 12345678, 02","listen_ms":150}` | One burst on the slow (2400-bit Manchester) link, frames separated by commas, then listen. `{"sent","replies","edges"}` |
| POST | `/api/debug/uart` | `{"frame":"02","timeout_ms":300}` | One request on the fast (9600-baud) link. `{"sent","reply","crc_ok"}` |
| GET | `/api/debug/backup` | | What was read from the controller before the first write: `{"taken_at","link","programs","reads"}` |
| POST | `/api/debug/end` | | End the pause now |

Frames are payloads in hex (spaces optional); the module adds the framing, escaping and checksum for each link.
Replies come back the same way. `edges` is the raw receive line: `{"start_level","changes","us":[…]}`, the
microseconds between changes, so a waveform can be redrawn.

Two guards, whoever asks:
- **Firmware-update messages are refused** (`0C` with object manager `0D`), with a 403. A half-finished update can't be
  undone from the controller's panel.
- **Before the first message that isn't a known read**, the module reads what it can and keeps it at
  `/api/debug/backup`: on an ME3 its programs (the same shape as `GET /api/programs`), and on any controller the
  replies to `02`, `0B`, `03 00`, `36`, `30 00`–`03` and the TM2's schedule pages (`20 00 00`, `10`–`13`, `60`–`63`,
  `80`–`8A`). Every write also goes in the activity log.
