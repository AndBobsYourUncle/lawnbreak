#!/usr/bin/env python3
"""Talk to the ME3 as the module, through the tap HAT's transmit path (SJ5 bridged, LNK2 removed).

Phase 1, Manchester (2400 bit/s, TM2 framing), bit-banged by ./mtx on GPIO12:
    06 A -> 86 T(A) B -> 07 T(B) -> 87 -> 04 04 -> 0D -> 0E 02 (switch to UART)
Phase 2, UART 9600: GPIO12 becomes UART5 TX (/dev/ttyAMA5); replies arrive on /dev/ttyAMA3.
    Read-only by default: 02 model/version, 0B firmware, 10 time, 12 date, 3F 00 active zones.
    --zone N --minutes M also runs one zone (4B 00 N M), watches it, and stops it (40).

Usage:
  talk.py --check capture.txt     compare our Manchester encoder with the LNK2's real bursts (no TX)
  talk.py --dry                   print what would be sent, send nothing
  talk.py [--zone N --minutes M]  the real thing
The waveform conventions below (IDLE, ONE, preamble) were matched to the LNK2's own bursts with --check.
"""
import os
import random
import subprocess
import sys
import tempfile
import time

import decode_edges as de
import rbproto as rb

HERE = os.path.dirname(os.path.abspath(__file__))
MTX = os.path.join(HERE, "mtx")
HALF_US = 1e6 / 2400 / 2

# Waveform conventions, as levels on port pin 4 (= GPIO12 level = GPIO9 level).
IDLE = 0          # level between bursts in Manchester mode
ONE = (1, 0)      # half-bit pair for a 1 bit (a 0 bit is the reverse); MSB first


# ------------------------------------------------------------------ Manchester encoder
def halfbits(payload):
    hb = []
    for byte in rb.build_tm2(payload):
        for k in range(7, -1, -1):
            hb += list(ONE) if (byte >> k) & 1 else [1 - ONE[0], 1 - ONE[1]]
    return hb


def strip_idle(hb):
    """Drop idle-level half-bits at either end: on the wire they merge into the silence."""
    i, j = 0, len(hb)
    while i < j and hb[i] == IDLE:
        i += 1
    while j > i and hb[j - 1] == IDLE:
        j -= 1
    return hb[i:j]


def check(capture):
    """For every module->controller Manchester burst in a tap_edges capture, decode it, re-encode the
    payload with halfbits(), and compare half-bit by half-bit with what the LNK2 really sent."""
    hdr, ch = de.load(capture)
    t_end = max(c[-1][0] for c in ch.values() if c)
    rs = de.runs(ch["B"], t_end)
    good = bad = 0
    for burst, idle in de.bursts(rs, de.idle_level(rs)):
        if de.classify(burst) != "manchester":
            continue
        stream, frames, bias = de.manchester_decode(burst, idle)
        seen = de.half_bits(burst, bias, idle)
        if not frames or seen is None:
            print(f"  t={burst[0][2] / 1e3:9.1f} ms  undecodable burst")
            bad += 1
            continue
        payloads = [p for _, p, ok, _ in frames if ok]
        mine = []
        for p in payloads:
            mine += halfbits(p)
        same = strip_idle(mine) == strip_idle(seen)
        good += same
        bad += not same
        print(f"  t={burst[0][2] / 1e3:9.1f} ms  idle={idle}  {' + '.join(p.hex(' ') for p in payloads):30s} "
              f"{'MATCH' if same else 'DIFFERENT'}  (opto bias {bias:+.0f} us)")
        if not same:
            print("     LNK2:", "".join(map(str, strip_idle(seen))))
            print("     ours:", "".join(map(str, strip_idle(mine))))
    print(f"{good} bursts match, {bad} differ or undecodable")
    return bad == 0 and good > 0


def send_manchester(payloads, listen_ms=150, dry=False):
    """Send one burst carrying the given frames back to back; return the controller's decoded frames."""
    hb = []
    for p in payloads:
        hb += halfbits(p)
    print("  →", " + ".join(f"{p.hex(' ')} ({rb.name(p)})" for p in payloads), flush=True)
    if dry:
        return []
    with tempfile.NamedTemporaryFile(suffix=".txt", delete=False) as f:
        path = f.name
    subprocess.run([MTX, f"{HALF_US:.3f}", str(IDLE), "".join(map(str, hb)), str(listen_ms), path], check=True)
    hdr, ch = de.load(path)
    events, _ = de.decode(ch, t_end=float(hdr["duration_s"]) * 1e6)
    os.unlink(path)
    echo = [p for _, d, _, m, p, ok, _ in events if d == "m2c" and ok]
    if echo != list(payloads):
        print("  ! our own burst read back as", [p.hex(" ") for p in echo], flush=True)
    replies = [(p, ok, note) for _, d, _, m, p, ok, note in events if d == "c2m"]
    for p, ok, note in replies:
        print(f"  ← {p.hex(' ')} ({rb.name(p)}){'' if ok else ' BAD ' + note}", flush=True)
    return [p for p, ok, _ in replies if ok]


def first(replies, op):
    return next((p for p in replies if p and p[0] == op), None)


def manchester_session(dry):
    a = random.getrandbits(32)
    print(f"Manchester handshake, A={a:08X}")
    r = []
    for attempt in range(3):          # the LNK2 also sends its first 06 twice; the first often goes unanswered
        r = send_manchester([bytes([0x06]) + a.to_bytes(4, "big")], dry=dry)
        if dry or first(r, 0x86):
            break
        time.sleep(0.06)
    if dry:
        b = 0x12345678
    else:
        p = first(r, 0x86)
        if not p or len(p) != 9:
            sys.exit("no 86 reply: stopping (nothing has changed on the controller)")
        ta, b = int.from_bytes(p[1:5], "big"), int.from_bytes(p[5:9], "big")
        print(f"  T(A) {'OK' if ta == rb.T(a) else 'MISMATCH'}, B={b:08X}")
    r = send_manchester([bytes([0x07]) + rb.T(b).to_bytes(4, "big")], dry=dry)
    if not dry and not first(r, 0x87):
        sys.exit("no 87: the controller did not accept T(B)")
    send_manchester([b"\x04\x04", b"\x04\x04"], dry=dry)
    send_manchester([b"\x0D"], dry=dry)
    send_manchester([b"\x0E\x02", b"\x0E\x02"], dry=dry)


# ------------------------------------------------------------------ UART phase
class Uart:
    def __init__(self):
        import serial
        subprocess.run(["pinctrl", "set", "12", "a4"], check=True)   # GPIO12 -> TXD5
        self.tx = serial.Serial("/dev/ttyAMA5", 9600, timeout=0)
        self.rx = serial.Serial("/dev/ttyAMA3", 9600, timeout=0)
        self.rx.reset_input_buffer()

    def request(self, payload, wait=0.4):
        self.rx.reset_input_buffer()
        self.tx.write(rb.build_uart(payload))
        self.tx.flush()
        buf, end = bytearray(), time.time() + wait
        while time.time() < end:
            buf += self.rx.read(256)
            if buf.endswith(b"\x1D") and buf.count(0x1C):
                break
            time.sleep(0.005)
        frames = rb.frames_in(bytes(buf), "uart")
        out = [p for _, p, ok, _ in frames if ok]
        shown = ", ".join(f"{p.hex(' ')} ({rb.name(p)})" for p in out) or f"nothing ({bytes(buf).hex(' ') or 'silence'})"
        print(f"  → {payload.hex(' ')} ({rb.name(payload)})   ← {shown}", flush=True)
        return out[0] if out else None


def opt(name, default=None):
    return type(default)(sys.argv[sys.argv.index(name) + 1]) if name in sys.argv else default


def main():
    if "--check" in sys.argv:
        return 0 if check(sys.argv[sys.argv.index("--check") + 1]) else 1
    dry = "--dry" in sys.argv
    zone, minutes = opt("--zone", 0), opt("--minutes", 1)
    if not dry:
        subprocess.run(["pinctrl", "set", "12", "op", "dh" if IDLE else "dl"], check=True)
        time.sleep(0.5)   # a module holds pin 4 at the Manchester idle level before its first 06
    try:
        manchester_session(dry)
        if dry:
            return 0
        time.sleep(0.05)
        u = Uart()
        print("UART 9600")
        for p in (b"\x02", b"\x0B", b"\x10", b"\x12", b"\x3F\x00"):
            u.request(p)
            time.sleep(0.1)
        if zone:
            print(f"Run zone {zone} for {minutes} min")
            u.request(bytes([0x4B, 0x00, zone, minutes]))
            # Queue page 1 stayed empty on the first Pi run; the LNK2 always reads page 0 first.
            # So: page 1 alone twice, then page 0 + page 1 each second.
            for i in range(8):
                time.sleep(1.0)
                u.request(b"\x3F\x00")
                if i >= 2:
                    u.request(b"\x3B\x00")
                u.request(b"\x3B\x01")
            print("Stop")
            u.request(b"\x40")
            time.sleep(1.0)
            u.request(b"\x3F\x00")
    finally:
        if not dry:
            subprocess.run(["pinctrl", "set", "12", "a4"], check=True)   # back to UART TX: idle high, opto off
    return 0


if __name__ == "__main__":
    sys.exit(main())
