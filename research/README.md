# Research

How the ESP-Me3's accessory port and its protocol work, written up as it was worked out. Each note tags claims as
VERIFIED (checked against a primary source or measured), REPORTED (someone else's finding) or INFERRED.

| Note | What |
|---|---|
| [`01-hardware-and-port.md`](01-hardware-and-port.md) | The LNK2 and the 5-pin accessory port: pinout, voltages, the optocouplers |
| [`02-protocol.md`](02-protocol.md) | The two link layers (a Manchester handshake, then a 9600-baud UART), framing, CRC and the command set |
| [`05-rainbird-esphome-prior-art.md`](05-rainbird-esphome-prior-art.md) | Notes on sjwright/rainbird-esphome, the closest prior art |

The numbers have gaps: notes 03 and 04 aren't published. What the firmware does now is the final word: see
[`firmware/core/`](../firmware/core/).
