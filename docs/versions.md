# Firmware and app versions

The module's firmware and the app are released separately. Firmware can go out any day; an app release waits for
App Review, and people update apps whenever they get round to it. So any app may meet any firmware, older or newer.
This page is how the two stay working together.

## Updating a module

The app offers the newest firmware it can get, if it's higher than the module's (comparing the numbers before the
`+`; `0.1.1+…` beats `0.1.0+…`, and a different build of the same number isn't offered):

| Newest available | How it's installed |
|---|---|
| The published release, and the module can reach it | The app asks the module to install it (`POST /api/update/install`). The module downloads it, checks its SHA-256, writes it to its spare slot and rolls back if it doesn't run cleanly. |
| The published release, but the module can't reach the internet (or its firmware is older than 2026-12-07) | The phone downloads `release.json` and the image, checks the SHA-256, and sends the image over the home network (`POST /api/update`). |
| The copy inside the app (`ios/Lawnbreak/Firmware/module-firmware.bin`) | Sent from the app, the same way. |

The copy inside the app is the floor: with no internet anywhere, or long after the website is gone, the app can
still bring a module up to the firmware it was built with. Each app release carries the current published image.

How releases are published: [releases.md](releases.md).

## New app, older firmware: ask what the module supports

`GET /api/info` has a `features` list (from firmware 0.1.2): one short name for each thing the module can do.

| Feature | Since | What |
|---|---|---|
| `updates` | 0.1.0 | Takes an image with `POST /api/update` (also `"updates": true`, which older firmware sends) |
| `release` | 0.1.2 (list) | `GET /api/update`, `POST /api/update/check` and `/install`: the module installs the published release itself. Firmware from 2026-12-07 has these without listing them; the app tries `GET /api/update` and treats a refusal as no |
| `slope` | 0.1.5 | `PUT /api/smart` zones take `slope` (percent), and `GET` gives it |
| `place` | 0.1.5 | `PUT /api/valves/controller`: where the controller is, and `GET /api/valves` gives it |

The app checks features, not version numbers, so it works the same with the Pi build, the simulator and forks.
A feature the module lacks stays visible in the app, with a note that the module needs newer firmware and an
**Update the module** button. Add a name here and in `Api::features_json()` (`firmware/core/api.cpp`) with every
new feature an app might look for.

## Old app, newer firmware: add, never change

Firmware only ever adds:

- New endpoints, and new fields in replies and requests: fine.
- Never remove or rename a field, change its type, units or meaning, or stop sending it.
- A request without a new field does what the firmware did before that field existed.

A missing field or a number turned into text doesn't just hide one value: an app's decoder rejects the whole
reply. App 1.0, for example, needs `api` and `name` in `/api/info`; without them the module would vanish from it.

### When a break can't be avoided

`/api/info` carries `"api": 1`. Raise it, and keep serving the old shape alongside the new one for as long as
apps that expect it are around. An app that sees a higher `api` than it knows says the module needs a newer app
(the app has this from 1.0.1; app 1.0 doesn't check, so for it the old shape must keep working).

## The tests that hold this

Both live in `firmware/test/fixtures/`:

- **`firmware-<version>/`**: each released firmware's replies, saved by `tools/release-firmware.py`
  (`LB_SAVE_FIXTURES=<dir> build/test_core` by hand). `make test` checks that today's firmware still sends every
  field each of them sent, as the same kind of value. The app's tests (`swift test` in `ios/LawnbreakKit`)
  decode every set.
- **`app-<version>.tsv`**: every request an app version sends, recorded from the app's own code at each app
  release:

  ```
  cd ios/LawnbreakKit && LB_RECORD_APP=1.0.1 swift test --filter AppRequestsTests
  ```

  `make test` replays every set against today's firmware: each request must still be understood (no 405, no
  "not found" for the route, no 400 for its body).

A firmware change that would break an app already on people's phones fails `make test`.
