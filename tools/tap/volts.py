#!/usr/bin/env python3
"""Port voltages from the HAT's ADS1115 (I2C bus 1, address 0x48, through the ISO1540).

All voltages are relative to port pin 3 (P_GND, signal common).
  A0 = pin 2 (controller TX) behind 100k     A1 = pin 4 (controller RX) behind 100k
  A2 = pin 1 AC via 1M/47k to VMID (~2.5 V)  A3 = pin 5 AC via 1M/47k to VMID
DC on A0/A1 reads a few percent low: the 100k series resistor works against the ADC's
input impedance (MOhms). AC is reported as RMS, scaled by (1M + 47k) / 47k.

Usage: volts.py [--watch]
"""
import math
import sys
import time

from smbus2 import SMBus

ADDR = 0x48
AC_SCALE = (1_000_000 + 47_000) / 47_000
PGA = {6.144: 0, 4.096: 1, 2.048: 2}
MUX = {"A0": 4, "A1": 5, "A2": 6, "A3": 7, "A2-A3": 3}
DR_860 = 7


def config(mux, fsr, continuous):
    hi = (1 << 7 if not continuous else 0) | (MUX[mux] << 4) | (PGA[fsr] << 1) | (0 if continuous else 1)
    lo = (DR_860 << 5) | 0x03          # comparator disabled
    return [hi, lo]


def to_volts(raw, fsr):
    if raw & 0x8000:
        raw -= 1 << 16
    return raw * fsr / 32768


def single(bus, mux, fsr=4.096):
    # Converted twice, keeping the second: if the chip was left in continuous mode (by sampled(),
    # or by an earlier run), it ignores the first start command and the result register still
    # holds the old channel. That showed up as pin 2 reading the AC channel's swing.
    for _ in range(2):
        bus.write_i2c_block_data(ADDR, 1, config(mux, fsr, False))
        time.sleep(0.005)
        for _ in range(50):
            if bus.read_i2c_block_data(ADDR, 1, 2)[0] & 0x80:
                break
            time.sleep(0.001)
        d = bus.read_i2c_block_data(ADDR, 0, 2)
    return to_volts(d[0] << 8 | d[1], fsr)


def sampled(bus, mux, seconds=0.5, fsr=6.144):
    """Continuous mode at 860 SPS. Returns (mean, rms of deviation from mean, n)."""
    bus.write_i2c_block_data(ADDR, 1, config(mux, fsr, True))
    time.sleep(0.01)
    vals, end = [], time.time() + seconds
    while time.time() < end:
        d = bus.read_i2c_block_data(ADDR, 0, 2)
        vals.append(to_volts(d[0] << 8 | d[1], fsr))
        time.sleep(1 / 860)
    m = sum(vals) / len(vals)
    return m, math.sqrt(sum((v - m) ** 2 for v in vals) / len(vals)), len(vals)


def read_all(bus):
    a0, a1 = single(bus, "A0"), single(bus, "A1")
    m2, r2, _ = sampled(bus, "A2")
    m3, r3, _ = sampled(bus, "A3")
    _, r23, n = sampled(bus, "A2-A3")
    return {"pin2": a0, "pin4": a1, "vmid": (m2 + m3) / 2,
            "pin1_ac": r2 * AC_SCALE, "pin5_ac": r3 * AC_SCALE, "pin1_5_ac": r23 * AC_SCALE, "n": n}


def show(v):
    print(f"pin 2 (ctrl TX) {v['pin2']:6.3f} V   pin 4 (ctrl RX) {v['pin4']:6.3f} V   "
          f"AC 1-5 {v['pin1_5_ac']:5.1f} Vrms (pin1 {v['pin1_ac']:5.1f}, pin5 {v['pin5_ac']:5.1f} vs pin 3)   "
          f"VMID {v['vmid']:5.3f} V", flush=True)


if __name__ == "__main__":
    with SMBus(1) as bus:
        try:
            bus.read_byte_data(ADDR, 1)
        except OSError:
            sys.exit("No ADS1115 at 0x48 on I2C bus 1 (is the HAT fitted and the isolated side powered?)")
        show(read_all(bus))
        while "--watch" in sys.argv:
            show(read_all(bus))
