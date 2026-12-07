# Firmware releases

Modules update themselves from published releases: the web page's **Install the update**, Home Assistant's update card (the ESPHome API's update entity), and `POST /api/update/install` all do the same thing (`firmware/core/api_release.cpp`).

## What a module does

1. **Checks** `https://raw.githubusercontent.com/AndBobsYourUncle/lawnbreak/main/website/firmware/release.json` a minute after starting and every 6 hours:

   ```json
   {"version": "0.1.0+57f91f8", "url": "https://nicks-org.tessryxusermedia.com/lawnbreak/site/firmware/0.1.0-57f91f8/lawnbreak.bin",
    "size": 1885392, "sha256": "<hex>", "sig": "<hex r||s>", "notes": "What changed", "page": "https://github.com/…"}
   ```

2. **Believes it** only if `sig` is a P-256 signature of `lawnbreak firmware\n<version>\n<size>\n<sha256>` by the release key. The public half is built into the firmware (`kReleaseKey`).
3. **Offers it** when `version` differs from what it runs.
4. **Installs it** on request: downloads `url` (HTTPS, up to 3 MB), checks the size and SHA-256 against the signed values, then installs it like an uploaded image. The image is checked again as Lawnbreak firmware for this chip, it restarts into the spare slot, and it rolls back if the new firmware doesn't run cleanly for a minute.

So a changed release file, a hijacked download or a stand-in server can't install anything. Uploading an image by hand (`POST /api/update`) stays the owner's own choice, unsigned.

## Publishing one

```
cd firmware/platform/esp32 && idf.py build      # from a clean commit
tools/release-firmware.py "What changed, in a sentence or two"
git add website && git commit -m "Firmware 0.1.0+abc1234" && git push
```

`release-firmware.py` copies the build into `website/firmware/` (the browser installer's files too), signs it with the release key, writes `release.json`, and rebuilds the website. The push syncs the images to the media host, each version in its own folder, and modules see the release within 6 hours.

The release key is `~/.lawnbreak/firmware-signing-key.pem` on the publisher's machine (or `$LAWNBREAK_RELEASE_KEY`). It is never in the repo. **Back it up.** Without it, new releases can't be signed, and modules would need one update by hand (web page or USB) to a firmware with a new key.
