#!/usr/bin/env python3
"""Publish the ESP32 build as the module's latest firmware (docs/releases.md).

    cd firmware/platform/esp32 && idf.py build
    tools/release-firmware.py "What changed, in a sentence or two"

Copies the build into website/firmware/ (the browser installer's files) and writes website/firmware/release.json,
which modules check every 6 hours. Then rebuilds the website. Commit and push: the site sync puts the images on the
media host, and modules (and Home Assistant) offer the update.
"""
import hashlib, json, os, shutil, subprocess, sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(REPO, "firmware", "platform", "esp32", "build")
OUT = os.path.join(REPO, "website", "firmware")
MEDIA = "https://nicks-org.tessryxusermedia.com/lawnbreak/site/"   # website/build.py's MEDIA
PARTS = {"bootloader.bin": "bootloader/bootloader.bin", "partition-table.bin": "partition_table/partition-table.bin",
         "ota_data_initial.bin": "ota_data_initial.bin", "lawnbreak.bin": "lawnbreak.bin"}


def main():
    if len(sys.argv) != 2 or not sys.argv[1].strip():
        sys.exit(__doc__)
    notes = sys.argv[1].strip()
    version = json.load(open(os.path.join(BUILD, "project_description.json")))["project_version"]
    if "dirty" in version or "+" not in version:
        sys.exit(f"{version}: build from a clean commit")
    def nums(v): return [int(x) for x in v.split("+")[0].split(".")]
    try:
        old = json.load(open(os.path.join(OUT, "release.json")))["version"]
    except (OSError, ValueError, KeyError):
        old = None
    # modules only offer a release with a higher number than they run (firmware/core/api_release.cpp)
    if old and nums(version) <= nums(old):
        sys.exit(f"{version} isn't higher than the published {old}: bump MODULE_VERSION in firmware/platform/esp32/CMakeLists.txt")
    for name, src in PARTS.items():
        shutil.copyfile(os.path.join(BUILD, src), os.path.join(OUT, name))
    open(os.path.join(OUT, "VERSION"), "w").write(version + "\n")
    image = open(os.path.join(OUT, "lawnbreak.bin"), "rb").read()
    digest = hashlib.sha256(image).hexdigest()
    release = {"version": version, "url": MEDIA + "firmware/" + version.replace("+", "-") + "/lawnbreak.bin",
               "size": len(image), "sha256": digest, "notes": notes,
               "page": "https://github.com/AndBobsYourUncle/lawnbreak/commits/main/firmware"}
    json.dump(release, open(os.path.join(OUT, "release.json"), "w"), indent=1)
    open(os.path.join(OUT, "release.json"), "a").write("\n")
    venv = os.path.join(REPO, "website", ".venv", "bin", "python")   # the site's own (website/README.md)
    subprocess.run([venv if os.path.exists(venv) else sys.executable, os.path.join(REPO, "website", "build.py")], check=True)
    # this release's replies, which every later firmware must keep sending and every app must read (docs/versions.md)
    fw = os.path.join(REPO, "firmware")
    subprocess.run(["make", "-s", "build/test_core"], cwd=fw, check=True)
    fixtures = os.path.join("test", "fixtures", "firmware-" + version.split("+")[0])
    subprocess.run(["./build/test_core"], cwd=fw, check=True, env={**os.environ, "LB_SAVE_FIXTURES": fixtures})
    print(f"{version}: {len(image)} bytes. Commit and push website/ and firmware/{fixtures} to publish it.")


main()
