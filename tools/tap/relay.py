#!/usr/bin/env python3
"""LNK2 power through the HAT relay. GPIO17 low = relay off = NC closed = LNK2 powered (boot default).

Usage: relay.py on|off|cycle [off_seconds]     ("on"/"off" refer to the LNK2's power)
Uses `pinctrl` (no root needed for users in the gpio group).
"""
import subprocess
import sys
import time

GPIO = 17


def lnk2_power(on):
    subprocess.run(["pinctrl", "set", str(GPIO), "op", "dl" if on else "dh"], check=True)


def lnk2_is_powered():
    out = subprocess.run(["pinctrl", "get", str(GPIO)], check=True, capture_output=True, text=True).stdout
    return "| lo" in out


def cycle(off_s=3.0):
    lnk2_power(False)
    try:
        time.sleep(off_s)
    finally:
        lnk2_power(True)


if __name__ == "__main__":
    cmd = sys.argv[1] if len(sys.argv) > 1 else ""
    if cmd == "on":
        lnk2_power(True)
    elif cmd == "off":
        lnk2_power(False)
    elif cmd == "cycle":
        cycle(float(sys.argv[2]) if len(sys.argv) > 2 else 3.0)
    else:
        print(__doc__)
        sys.exit(1)
    print("LNK2 powered" if lnk2_is_powered() else "LNK2 OFF")
