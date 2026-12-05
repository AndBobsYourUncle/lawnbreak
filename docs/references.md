# References

Outside work this project draws on.

## Rain Bird accessory port

- **Home Assistant community: "Reverse engineering accessory port Rain Bird ESP-RZX"**, the community thread reverse-engineering the accessory port that the LNK/LNK2 Wi-Fi module plugs into. The ESP-RZX is a sibling of our ESP-Me3.
  - Thread: https://community.home-assistant.io/t/reverse-engineering-accessory-port-rain-bird-esp-rzx/998452
  - The posts our sessions linked most often: [post 23](https://community.home-assistant.io/t/reverse-engineering-accessory-port-rain-bird-esp-rzx/998452/23) and [post 16](https://community.home-assistant.io/t/reverse-engineering-accessory-port-rain-bird-esp-rzx/998452/16).

- **`adidoo/rainbird-esp-me3`** (MIT): https://github.com/adidoo/rainbird-esp-me3
  - An ESP32 that replaces the LNK2 on an ESP-ME3 (the author is adidooo on the forum).
  - It cracked the ME3 handshake, the T() function with mask `0x80718611`, and showed the ME3 boots up speaking the Manchester link before switching to UART after `0E 02`. It also documented the optocoupler pulse stretching.
  - What we took: our tap tools and firmware were written after reading its protocol notes, wiring and Pi tools (2026-11-19).
- **`sjwright/rainbird-esphome`** (MIT): https://github.com/sjwright/rainbird-esphome
  - An ESPHome component that replaces the LNK2 on an ESP-TM2.
  - It showed that the encryption lives only on the Wi-Fi/cloud side, and the controller's wire carries plain command bytes.
  - What we took: the starting point for the protocol work.

Attribution check (2026-11-25), comparing every source file of ours against both repos:
- **Product code is our own:** the firmware and the iOS app share only generic lines with them (a `for` loop, reading a file line by line, reading the clock). The handshake is the same 13-step formula, written independently; the formula itself was first posted by biggestchungus (post #18).
- **Our capture tools borrowed from adidooo's `outils/`:** `tools/tap/rbproto.py` (the command-name table), `sniff.py`, `tap_edges.c` and `mtx.c` (the GPIO setup). Their MIT licence is now in `tools/tap/LICENSE-adidoo-rainbird-esp-me3.txt`, with a note at the top of each of those files. Those portions stay MIT, whatever licence the rest of the project takes.
- **Licence:** the project is source-available (see `LICENSE.md`); adidooo's MIT portions keep their MIT terms inside it.

Our own findings from captures of the LNK2 and the ESP-Me3 are in `tools/tap/` and `research/02-protocol.md`.
