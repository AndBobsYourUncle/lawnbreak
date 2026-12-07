#!/usr/bin/env python3
"""Publish the ESP32 build as the module's latest firmware (docs/releases.md).

    cd firmware/platform/esp32 && idf.py build
    tools/release-firmware.py "What changed, in a sentence or two"

Copies the build into website/firmware/ (the browser installer's files), signs it with the release key
(~/.lawnbreak/firmware-signing-key.pem, or $LAWNBREAK_RELEASE_KEY), and writes website/firmware/release.json, which
modules check every 6 hours. Then rebuilds the website. Commit and push: the site sync puts the images on the media
host, and modules (and Home Assistant) offer the update.

Needs the openssl command. The key never leaves this machine; modules hold its public half
(firmware/core/api_release.cpp).
"""
import hashlib, json, os, shutil, subprocess, sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(REPO, "firmware", "platform", "esp32", "build")
OUT = os.path.join(REPO, "website", "firmware")
MEDIA = "https://nicks-org.tessryxusermedia.com/lawnbreak/site/"   # website/build.py's MEDIA
KEY = os.environ.get("LAWNBREAK_RELEASE_KEY", os.path.expanduser("~/.lawnbreak/firmware-signing-key.pem"))
PARTS = {"bootloader.bin": "bootloader/bootloader.bin", "partition-table.bin": "partition_table/partition-table.bin",
         "ota_data_initial.bin": "ota_data_initial.bin", "lawnbreak.bin": "lawnbreak.bin"}


def der_to_raw(der):
    """An ECDSA signature from openssl (DER) as the 64 bytes r||s the module checks."""
    assert der[0] == 0x30
    i = 2 if der[1] < 0x80 else 2 + (der[1] & 0x7F)
    out = b""
    for _ in range(2):
        assert der[i] == 0x02
        n = der[i + 1]
        out += der[i + 2:i + 2 + n].lstrip(b"\0").rjust(32, b"\0")
        i += 2 + n
    return out


def main():
    if len(sys.argv) != 2 or not sys.argv[1].strip():
        sys.exit(__doc__)
    notes = sys.argv[1].strip()
    if not os.path.exists(KEY):
        sys.exit(f"no release key at {KEY}")
    version = json.load(open(os.path.join(BUILD, "project_description.json")))["project_version"]
    if "dirty" in version or "+" not in version:
        sys.exit(f"{version}: build from a clean commit")
    for name, src in PARTS.items():
        shutil.copyfile(os.path.join(BUILD, src), os.path.join(OUT, name))
    open(os.path.join(OUT, "VERSION"), "w").write(version + "\n")
    image = open(os.path.join(OUT, "lawnbreak.bin"), "rb").read()
    digest = hashlib.sha256(image).hexdigest()
    message = f"lawnbreak firmware\n{version}\n{len(image)}\n{digest}".encode()
    der = subprocess.run(["openssl", "dgst", "-sha256", "-sign", KEY], input=message, capture_output=True, check=True).stdout
    sig = der_to_raw(der).hex()
    # check it the way the module will, before anything is published
    pub = subprocess.run(["openssl", "ec", "-in", KEY, "-pubout"], capture_output=True, check=True).stdout
    open(os.path.join(BUILD, "release-pub.pem"), "wb").write(pub)
    open(os.path.join(BUILD, "release-sig.der"), "wb").write(der)
    ok = subprocess.run(["openssl", "dgst", "-sha256", "-verify", os.path.join(BUILD, "release-pub.pem"), "-signature",
                         os.path.join(BUILD, "release-sig.der")], input=message, capture_output=True)
    if ok.returncode != 0:
        sys.exit("the signature didn't verify")
    release = {"version": version, "url": MEDIA + "firmware/" + version.replace("+", "-") + "/lawnbreak.bin",
               "size": len(image), "sha256": digest, "sig": sig, "notes": notes,
               "page": "https://github.com/AndBobsYourUncle/lawnbreak/commits/main/firmware"}
    json.dump(release, open(os.path.join(OUT, "release.json"), "w"), indent=1)
    open(os.path.join(OUT, "release.json"), "a").write("\n")
    subprocess.run([sys.executable, os.path.join(REPO, "website", "build.py")], check=True)
    print(f"{version}: {len(image)} bytes, signed. Commit and push website/ to publish it.")


main()
