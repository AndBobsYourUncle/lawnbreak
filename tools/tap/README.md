# Tap HAT tools (run on the Pi)

These live in `~/rainbird/tap` on the Pi (`pi-tap.local` here). Captures go to `~/rainbird/captures/`.
Deploy from the Mac with:

```
rsync -a --exclude __pycache__ tools/tap/ pi@pi-tap.local:rainbird/tap/ && \
  ssh pi@pi-tap.local 'cd ~/rainbird/tap && gcc -O2 -Wall -o tap_edges tap_edges.c'
```

| Tool | What it does |
|---|---|
| `rbproto.py` | Protocol library: both frame formats, CRC-8, escaping, T()/T⁻¹ handshake, opcode names |
| `sniff.py` | Live sniffer for the 9600-baud UART link on `/dev/ttyAMA3` and `/dev/ttyAMA4`. Prints frames and checks handshakes |
| `tap_edges` (C) | Timestamps every edge on GPIO5/9 by polling GPLEV0. Works alongside `sniff.py`, and sees **both** link layers |
| `decode_edges.py` | Decodes a `tap_edges` file. Classifies each burst as UART or Manchester, corrects for opto distortion. `--test` runs a self-test anywhere |
| `relay.py on/off/cycle` | LNK2 power through the relay (GPIO17 low = LNK2 powered) |
| `handshakes.py N` | Power-cycles the LNK2 N times and logs each handshake to CSV, checked against T() |
| `volts.py [--watch]` | Port voltages from the ADS1115: pins 2 and 4 DC, AC on 1 and 5 |

The two receive lines:

| Pi | HAT channel | Port pin | Direction |
|---|---|---|---|
| GPIO5, `ttyAMA3` | A | 2 | controller → module |
| GPIO9, `ttyAMA4` | B | 4 | module → controller |

Both should idle **high**. If `decode_edges.py --stats` reports an idle LOW, that channel is inverted.
Rebridge its polarity jumpers (SJ1/2 or SJ3/4) to 2-3.

## Captures, in bring-up order

1. **`volts.py`**, controller connected, no LNK2. Expect about 24–28 VAC between pins 1 and 5,
   about 3.2 V on pin 4 and 0 V on pin 2. With the LNK2 fitted, pin 2 reads about 1.1 V (its opto LED).
   Set the trimmers about halfway: RV1 (A) to about 0.5 V, RV2 (B) to about 1.6 V.
2. **`sniff.py`**, LNK2 fitted. You should see polling every ~100 ms and no `!!` lines.
3. **`handshakes.py 20`**. Each handshake should show `T(A) ok, T(B) ok, session open`.
4. **Power-up capture (the Manchester phase).** Start `./tap_edges 60 ~/rainbird/captures/powerup.txt`,
   then switch the controller off and on at its plug. Then run `decode_edges.py powerup.txt --stats`.
   Expect the Manchester `06/86/07/87` exchange, then `0E 02 → 8E 02`, then UART.

## Notes

- `tap_edges` busy-polls core 3. The longest poll gaps measured were about 90–115 µs, and only a
  few per 30 s. A gap during traffic can corrupt one byte, and that frame then fails its CRC or
  checksum. It never decodes silently wrong.
- The Pi can only *transmit* the UART link (GPIO12 = UART5 TX, through SJ5, LNK2 removed).
  Transmitting Manchester after a controller power cut is the ESP32's job.
- Prior art these build on: adidooo's `rainbird-esp-me3` (MIT) and its `outils/`.
