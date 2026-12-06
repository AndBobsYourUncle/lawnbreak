# Licensing

Lawnbreak is **source-available**: free to read, build and change for your own home or other noncommercial use. Commercial use (selling kits, modules or devices built from it, or using it to run a paid service) needs a commercial licence from the copyright holder.

Required Notice: Copyright (c) 2026 Nicholas Page (Lawnbreak, https://lawnbreak.com)

## What is under which licence

| Part | Licence |
|---|---|
| **Software:** `firmware/`, `ios/`, `tools/`, `relay/`, and the scripts in `hardware/` | [PolyForm Noncommercial 1.0.0](LICENSES/PolyForm-Noncommercial-1.0.0.md) |
| **Hardware designs and documentation:** board files, schematics, gerbers, BOMs, build guides, `docs/`, `research/` | [CC BY-NC-SA 4.0](LICENSES/CC-BY-NC-SA-4.0.txt) |
| **The Lawnbreak name, logo and mark** (the app icon, the logo drawn in the app and on the module's page, the share card) | Not licensed. These identify the product, and you may not use them for your own builds or products. Saying your build is "based on Lawnbreak" is fine. |

## Third-party parts, under their own licences

- **Fonts:** Bricolage Grotesque, Instrument Sans and JetBrains Mono, in `ios/Lawnbreak/Resources/Fonts/`, are under the SIL Open Font License 1.1. Each licence file is beside its font.
- **adidoo's capture tools:** portions of `tools/tap/rbproto.py`, `sniff.py`, `tap_edges.c` and `mtx.c` derive from github.com/adidoo/rainbird-esp-me3. Those portions are MIT; see `tools/tap/LICENSE-adidoo-rainbird-esp-me3.txt`.
- **Protocol facts:** how the controller's accessory port works comes from our own captures and from the community work credited in `docs/references.md`.

## Commercial licences and contributions

- **Commercial licences:** get in touch through lawnbreak.com.
- **Contributions:** welcome. Contributors sign the [contributor licence agreement](CLA.md) once, on their first pull request, so their work can be included under these terms and under commercial licences. They keep their copyright.

Lawnbreak isn't affiliated with or endorsed by Rain Bird. "Rain Bird" and "ESP-Me3" are Rain Bird Corporation's trademarks, used only to say what this works with.
