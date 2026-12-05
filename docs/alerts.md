# Alerts

Lawnbreak notifications with no Lawnbreak server: **iCloud is the notification service**, Apple delivers the pushes, and what's in them is end-to-end encrypted between the module and the phone.

## How it works

1. **The phone and the module agree a key.** When a phone turns on alerts for a controller, it makes (once) a P-256 "alert" key pair. It keeps it in a keychain group shared with its notification extension, synced through iCloud Keychain so every device on the Apple ID has the same one, and sends the public half to the module in `PUT /api/alerts/icloud`. Each side computes `HKDF-SHA256(ECDH(phone alert key, module box key), "", "lawnbreak alerts v1" + module id)`. Only the public half ever crosses the network.
2. **The app subscribes.** In the app's **public** CloudKit database (container `iCloud.com.lawnbreak.app`), the subscriptions are filtered on Apple's side to records whose `dest` is this person's id (a hash of their iCloud user record name), so no one else's phone is woken. **Alerts are per Apple ID, not per device:** iCloud delivers a subscription's pushes to every device on the account, so when they were sealed per device, each device got every alert twice and could open only half (the placeholder text), found 2026-12-04. The module keeps one sign-up per Apple ID (`dest` in the sign-up) and notes which devices signed up, so any of them may turn it off. Another device joins a sign-up only with the same alert key (which only that person's devices share, through iCloud Keychain), or as the owner: otherwise anyone with access could take over someone's alerts by naming their `dest`. Known gap: with iCloud Keychain off, a person's devices can't share the key, so only one of them can open the alerts.
   - `Alert` records are visible notifications with a placeholder text and `mutable-content`. The notification service extension decrypts them and shows the real title and body. They also carry `content-available`, which wakes the app: on `finished` it ends the Lock Screen card.
   - `Tick` records are silent pushes that wake the app to move the Lock Screen card.
3. **The app hands the module a pass.** `CKFetchWebAuthTokenOperation` gives the app a `ckWebAuthToken` for the signed-in user, sent with the sign-up and refreshed each time the app opens.
4. **The module writes sealed records.** It POSTs to `https://api.apple-cloudkit.com/database/1/<container>/<env>/public/records/modify?ckAPIToken=…&ckWebAuthToken=…`. Each record has just two fields: `dest` (the person's id) and `payload` = base64(nonce 12 | ChaCha20-Poly1305 of the message JSON).

**Why the public database:** with Advanced Data Protection on, iCloud turns off web access to the private database ("private db access disabled for this account", found 2026-11-25). The public one stays reachable, and the encryption means it holds nothing readable. Apple, other Lawnbreak users and Lawnbreak itself see only `dest` and scrambled bytes. The module never holds a push key, and the app deletes its delivered records after a day.

## What the module sends (firmware core/api.cpp, `alerts_tick`, `history_tick`)

| Kind | When | Record |
|---|---|---|
| `started` | A run begins (schedule, app or controller). Can be turned off ("When watering starts and ends") | Alert ("Back lawn started · Done about 7:45 AM."; `ends` lets the phone write the time its own way) |
| `finished` | A run ends. Sent with `started`, and turned off with it. Both are shown passive (no sound, screen stays dark); problems keep a sound | Alert ("Back lawn finished · Watered for 15 min."); the app ends the card on it |
| (card) | A run begins, a zone changes, a run ends; a weather skip | Tick: `steps` = `zone:name:start:end;…`, `runEnd`, `running`, `program`; `skipped` = 1 on a weather skip (cancels the card the phone scheduled) |
| `dial_off` | The dial has been on OFF for an hour (once until it's back on AUTO) | Alert |
| `unreachable` / `reachable` | The module can't reach the controller for 10 minutes, and when it's back | Alert |
| `missed` | 10 minutes after the day's first scheduled start, nothing has run (no rain delay, dial on AUTO) | Alert |
| `weather` | Weather skip set a rain delay | Alert |
| `test` | `POST /api/alerts/test` | Alert |

**Delivery:** records are queued and sent by a background thread. A network failure is retried (5 times). A card update more than 10 minutes old is dropped. A lapsed token (HTTP 421 / `AUTHENTICATION_REQUIRED`) is reported in `GET /api/alerts` until the phone refreshes it. Sign-ups are kept per Apple ID (older apps: per device key id), up to 20. Anyone with access can sign themselves up or off; the owner can remove others.

## The Lock Screen card

iOS lets an app *start* a Live Activity only while it's open, unless the publisher uses Apple's push-to-start with its own push key. Self-serve, that becomes:
1. **One tap starts it:** tapping the `started` notification opens the app on that controller, and the app starts the card from the live status. (It used to say "Tap to follow it on your Lock Screen", but the card is usually there already: a run started from the app, or a scheduled one on iOS 26.)
2. **It runs off the clock:** the card lists the zones with a bar each that fills between its planned start and end, so it moves zone to zone with nothing arriving. Each `Tick` wakes the app in the background to correct the times (after a skip, a stop or a delay) or end it. iOS rations silent pushes: the end-of-run Tick a minute after the start one often didn't come, and one held back was delivered minutes later, when the app next opened (the app ignores an update sent before its card's run began). So the card's end doesn't rest on a Tick:
   - The visible `finished` alert also wakes the app, which ends the card. That worked on the iPhone once and not the next time; on the iPad iOS rarely woke the app at all.
   - So each card is handed to iOS **already ended**, to be removed 10 s after the run's planned end. That always works. The costs: ended cards don't show in the Dynamic Island, and a run stopped early or changed shows as planned unless the app is open (or the `finished` alert gets it woken). With the app open, iOS does take changes to a card it was handed ended: a run stopped from the app removed its card at once (2026-12-05).
   - Both at once (a live card that also ends on time) needs Apple's Live Activity pushes, signed with the publisher's push key. A possible later design that keeps the key off modules: a small stateless push service that seals each card's push token into a ticket the module holds; the service opens it, checks it's an end/update for a Lawnbreak card, and sends the push (discussed 2026-12-04, not built).
   The notification service extension can't end a card: it can't see the app's Live Activities (tried 2026-12-04).
3. **Scheduled runs (iOS 26):** the app keeps one card scheduled per controller for its next program start, and iOS shows it then even with the app closed. Changing programs, a rain delay or the dial cancels and reschedules it the next time the app runs; a weather skip's `Tick` (`skipped`) cancels it if it gets through. Runs started at the controller's dial or from the web page still need the app or a Tick to bring the card up.

## Setup (once, by the app's publisher)

- **The app:** the iCloud (CloudKit) and Push Notifications capabilities, and the background mode `remote-notification`. All are in `ios/Config/Lawnbreak.entitlements` and the project file.
- **CloudKit Console:**
  - **API tokens:** one per environment (a development token is refused in production with "Invalid apiToken"). In `ios/Config/Info.plist`: `LBCloudKitAPIToken` (development, for Xcode builds) and `LBCloudKitAPITokenProduction` (TestFlight and App Store builds), both with Post Message sign-in, any domain, no discoverability. They aren't secrets; they're meant to ship in apps.
  - **Indexes:** under Schema → Indexes, make `dest` **Queryable** on both `Alert` and `Tick`, so subscriptions and clean-up can filter by phone.
  - **Security Roles (optional hardening):** take `_world` read off `Alert` and `Tick`, leaving creators able to read their own. The contents are encrypted either way.
- **Production:** deploy the schema (`Alert`, `Tick`, the indexes) before an App Store build. In development, the app creates the record types itself the first time.
- **Keychain sharing:** the app and the notification extension share `$(AppIdentifierPrefix)com.lawnbreak.shared` (entitlements in `ios/Config/`).
