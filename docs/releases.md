# Firmware releases

Modules update themselves from published releases: the web page's **Install the update**, Home Assistant's update card (the ESPHome API's update entity), and `POST /api/update/install` all do the same thing (`firmware/core/api_release.cpp`).

## What a module does

1. **Checks** `https://raw.githubusercontent.com/AndBobsYourUncle/lawnbreak/main/website/firmware/release.json` a minute after starting and every 6 hours:

   ```json
   {"version": "0.1.0+57f91f8", "url": "https://nicks-org.tessryxusermedia.com/lawnbreak/site/firmware/0.1.0-57f91f8/lawnbreak.bin",
    "size": 1885392, "sha256": "<hex>", "notes": "What changed", "page": "https://github.com/…"}
   ```

2. **Offers it** when `version` is higher than what it runs, comparing the numbers before the `+` (so `0.1.1+…` beats `0.1.0+…`, and a stale or older release file is ignored).
3. **Installs it** on request: downloads `url` (HTTPS, up to 3 MB), checks the size and SHA-256 against the release file, then installs it like an uploaded image. The image is checked again as Lawnbreak firmware for this chip, it restarts into the spare slot, and it rolls back if the new firmware doesn't run cleanly for a minute.

Both downloads are HTTPS with the certificate checked, so nobody on the network can swap them. Trust is whoever can change this repo, the same model as ESPHome's ready-made project devices. Handing the project over means handing over the repo.

Uploading an image by hand (`POST /api/update`) stays the owner's own choice.

## Publishing one

```
# first bump MODULE_VERSION in firmware/platform/esp32/CMakeLists.txt and commit
cd firmware/platform/esp32 && idf.py build      # from a clean commit
tools/release-firmware.py "What changed, in a sentence or two"
git add website firmware/test/fixtures && git commit -m "Firmware 0.1.1+abc1234" && git push
```

`release-firmware.py` copies the build into `website/firmware/` (the browser installer's files too), writes `release.json`, rebuilds the website, and saves this firmware's replies to `firmware/test/fixtures/firmware-<version>/` (commit those too: later firmware is tested against them, [versions.md](versions.md)). It refuses a version that isn't higher than the published one. The push syncs the images to the media host, each version in its own folder, and modules see the release within 6 hours.

## Signing, later

Releases aren't signed yet. Signing would mean a GitHub account takeover alone couldn't ship firmware. It can be added at any time without stranding anyone: publish a firmware that requires signed releases from then on, and modules install it this way like any other update.

## Releasing the app

The app carries a copy of the current release as its fallback ([versions.md](versions.md)), and its requests are
saved for the firmware's tests:

```
cp website/firmware/lawnbreak.bin ios/Lawnbreak/Firmware/module-firmware.bin
cd ios/LawnbreakKit && LB_RECORD_APP=<app version> swift test --filter AppRequestsTests
```
