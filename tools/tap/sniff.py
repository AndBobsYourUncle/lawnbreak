#!/usr/bin/env python3
# Parts of this file (the command-name table, line layout and helpers) derive from adidoo's
# rainbird-esp-me3 tools (github.com/adidoo/rainbird-esp-me3, MIT, (c) 2026 adidoo).
# See LICENSE-adidoo-rainbird-esp-me3.txt in this folder.
"""Live sniffer for the ME3's 9600-baud UART link, through the tap HAT (receive only).

  /dev/ttyAMA3 = UART3 RX = GPIO5 = channel A = port pin 2 = controller -> module
  /dev/ttyAMA4 = UART4 RX = GPIO9 = channel B = port pin 4 = module -> controller

Prints one line per frame and checks each handshake against T(). Logs to
~/rainbird/captures/sniff_<date>.log unless a path is given.
This only sees the UART phase. To see the Manchester phase after a controller power-up,
run tap_edges and decode_edges.py.

Usage: sniff.py [log] [--raw] [--seconds N]
"""
import os
import select
import sys
import time
from datetime import datetime

import serial  # python3-serial

import rbproto as rb

PORTS = (("/dev/ttyAMA3", "c2m", "ctrl→mod"), ("/dev/ttyAMA4", "m2c", "mod→ctrl"))
FRAME_GAP = 0.05   # s of silence that abandons a partial frame


class FrameReader:
    def __init__(self, direction, label, emit):
        self.d, self.label, self.emit = direction, label, emit
        self.buf, self.t0, self.last = bytearray(), None, 0.0

    def feed(self, data, t):
        if self.buf and t - self.last > FRAME_GAP:
            self.flush(t, "incomplete")
        for b in data:
            if b == 0x1C:
                if self.buf:
                    self.flush(t, "incomplete")
                self.buf, self.t0 = bytearray([b]), t
            elif self.buf:
                self.buf.append(b)
                if b == 0x1D:
                    p, ok, note = rb.parse_uart_body(bytes(self.buf[1:-1]))
                    self.emit(self.t0, self.d, self.label, p, ok, note, bytes(self.buf))
                    self.buf = bytearray()
            else:
                self.emit(t, self.d, self.label, bytes([b]), False, "outside frame", bytes([b]))
        self.last = t

    def flush(self, t, why):
        if self.buf:
            self.emit(self.t0, self.d, self.label, bytes(self.buf), False, why, bytes(self.buf))
            self.buf = bytearray()


def open_ports():
    out = []
    for dev, d, label in PORTS:
        s = serial.Serial(dev, 9600, bytesize=8, parity="N", stopbits=1, timeout=0)
        s.reset_input_buffer()
        out.append((s, d, label))
    return out


def run(emit, seconds=None, stop=lambda: False):
    """Read both ports until `seconds` pass or stop() is true. emit(t, d, label, payload, ok, note, raw)."""
    ports = open_ports()
    readers = {s.fileno(): (s, FrameReader(d, label, emit)) for s, d, label in ports}
    end = time.time() + seconds if seconds else None
    try:
        while not stop() and (end is None or time.time() < end):
            ready, _, _ = select.select(list(readers), [], [], 0.05)
            t = time.time()
            for fd in ready:
                s, r = readers[fd]
                data = s.read(4096)
                if data:
                    r.feed(data, t)
            for s, r in readers.values():
                if r.buf and t - r.last > FRAME_GAP:
                    r.flush(t, "incomplete")
    finally:
        for s, _ in readers.values():
            s.close()


def stamp(t):
    return datetime.fromtimestamp(t).strftime("%H:%M:%S.%f")[:-3]


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    raw = "--raw" in sys.argv
    seconds = None
    if "--seconds" in sys.argv:
        seconds = float(sys.argv[sys.argv.index("--seconds") + 1])
        args = [a for a in args if a != sys.argv[sys.argv.index("--seconds") + 1]]
    log = args[0] if args else os.path.expanduser(f"~/rainbird/captures/sniff_{datetime.now():%Y%m%d_%H%M%S}.log")
    os.makedirs(os.path.dirname(os.path.abspath(log)), exist_ok=True)
    hs = rb.HandshakeTracker()
    counts = {"ok": 0, "bad": 0}
    with open(log, "a") as f:
        def out(line):
            print(line, flush=True)
            f.write(line + "\n")
            f.flush()

        def emit(t, d, label, p, ok, note, rawb):
            counts["ok" if ok else "bad"] += 1
            line = f"{stamp(t)} {label} {p.hex(' ').upper():<40} {rb.name(p) if ok else ''}"
            if not ok:
                line += f"  !! {note}"
            if raw:
                line += f"   [{rawb.hex(' ').upper()}]"
            out(line.rstrip())
            if ok:
                m = hs.feed(d, p)
                if m:
                    out(f"{'':12} {m}")

        out(f"# sniff.py {datetime.now().isoformat(timespec='seconds')} -> {log}")
        try:
            run(emit, seconds)
        except KeyboardInterrupt:
            pass
        out(f"# frames ok {counts['ok']}, bad {counts['bad']}")


if __name__ == "__main__":
    main()
