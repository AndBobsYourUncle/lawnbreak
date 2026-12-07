# Licensing

Lawnbreak is **open source**. Anyone may use, build, change and sell it, including commercially, under the licences
below. The one thing that isn't open is the Lawnbreak name and logo, so only the project's own boards and kits are
sold as Lawnbreak.

Copyright (c) 2026 Nicholas Page (Lawnbreak, https://lawnbreak.com)

## What is under which licence

| Part | Licence |
|---|---|
| **Software:** `firmware/`, `ios/`, `tools/`, `relay/`, the website's build scripts in `website/`, and the scripts in `hardware/` | [Apache License 2.0](LICENSES/Apache-2.0.txt) |
| **Hardware designs:** board files, schematics, gerbers, BOMs and enclosure models in `hardware/` | [CERN Open Hardware Licence v2, Weakly Reciprocal](LICENSES/CERN-OHL-W-2.0.txt) (CERN-OHL-W 2.0) |
| **Documentation:** build guides, `docs/`, `research/` and the website's pages | [Creative Commons Attribution 4.0](LICENSES/CC-BY-4.0.txt) (CC BY 4.0) |
| **The Lawnbreak name, logo and mark** (the app icon, the logo drawn in the app and on the website, the share card) | Not licensed. See below. |

In short:

- **Software:** use it for anything. Keep the copyright and licence notices when you pass it on, and say what you
  changed.
- **Hardware:** build, change and sell boards made from these designs. If you sell or share a board made from a
  changed design, share your changes to the design under the same licence.
- **Documentation:** reuse it for anything, with credit to Lawnbreak.

## The name and logo

The licences above cover the work, not the name. The Lawnbreak name, logo and mark identify the project's own boards,
kits and app, and aren't licensed for anyone else's builds or products. You're welcome to build and sell your own
boards from these designs under your own name. Saying yours is "based on Lawnbreak" or "works with the Lawnbreak app"
is fine.

## Earlier versions

Until 7 December 2026, Lawnbreak was source-available under PolyForm Noncommercial 1.0.0 (software) and
CC BY-NC-SA 4.0 (hardware and documentation). Everything published before then, including the repository's history,
is now also available under the licences above.

## Third-party parts, under their own licences

- **Fonts:** Bricolage Grotesque, Instrument Sans and JetBrains Mono, in `ios/Lawnbreak/Resources/Fonts/`, are under
  the SIL Open Font License 1.1. Each licence file is beside its font.
- **adidoo's capture tools:** portions of `tools/tap/rbproto.py`, `sniff.py`, `tap_edges.c` and `mtx.c` derive from
  github.com/adidoo/rainbird-esp-me3. Those portions are MIT; see `tools/tap/LICENSE-adidoo-rainbird-esp-me3.txt`.
- **Protocol facts:** how the controller's accessory port works comes from our own captures and from the community
  work credited in `docs/references.md`.

## Contributions

Welcome, with no agreement to sign. A contribution is accepted under the licence of the part it changes: Apache 2.0
for software, CERN-OHL-W 2.0 for hardware, CC BY 4.0 for documentation. You keep the copyright on your work.

Lawnbreak isn't affiliated with or endorsed by Rain Bird. "Rain Bird" and "ESP-Me3" are Rain Bird Corporation's
trademarks, used only to say what this works with.
