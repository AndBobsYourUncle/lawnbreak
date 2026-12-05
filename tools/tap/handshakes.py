#!/usr/bin/env python3
"""Power-cycle the LNK2 through the relay and record every UART handshake it makes.

Each cycle: LNK2 off for --off s, back on, sniff for --listen s. Every 06/86/07/87 exchange
is written to a CSV and checked against T(). The controller stays powered, so it stays in
UART mode and the LNK2 must open a new session each time.

Usage: handshakes.py [cycles=20] [--off 3] [--listen 25] [--csv path]
The LNK2 is always left powered on exit, including Ctrl+C.
"""
import csv
import os
import sys
from datetime import datetime

import rbproto as rb
import relay
import sniff


def opt(name, default):
    if name in sys.argv:
        return type(default)(sys.argv[sys.argv.index(name) + 1])
    return default


def _stop(signum, frame):
    raise KeyboardInterrupt   # background jobs ignore SIGINT, so SIGTERM must also restore the relay


def main():
    import signal
    signal.signal(signal.SIGTERM, _stop)
    print("NOTE: the ME3 handshakes in Manchester after every LNK2 restart (2026-11-24), which this "
          "UART-only collector cannot see. Run tap_edges alongside and decode with decode_edges.py.", flush=True)
    cycles = int(sys.argv[1]) if len(sys.argv) > 1 and sys.argv[1].isdigit() else 20
    off_s, listen_s = opt("--off", 3.0), opt("--listen", 25.0)
    path = opt("--csv", os.path.expanduser(f"~/rainbird/captures/handshakes_{datetime.now():%Y%m%d_%H%M%S}.csv"))
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    good = total = 0
    with open(path, "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["cycle", "time", "A", "TA", "B", "TB", "TA_ok", "TB_ok", "session_open", "frames_ok", "frames_bad"])
        try:
            for c in range(1, cycles + 1):
                st = {"A": None, "TA": None, "B": None, "TB": None, "open": False, "ok": 0, "bad": 0, "t": None}

                def emit(t, d, label, p, ok, note, raw):
                    st["ok" if ok else "bad"] += 1
                    if not ok or not p:
                        return
                    if d == "m2c" and p[0] == 0x06 and len(p) == 5 and st["A"] is None:
                        st["A"], st["t"] = int.from_bytes(p[1:5], "big"), t
                    elif d == "c2m" and p[0] == 0x86 and len(p) == 9 and st["TA"] is None:
                        st["TA"], st["B"] = int.from_bytes(p[1:5], "big"), int.from_bytes(p[5:9], "big")
                    elif d == "m2c" and p[0] == 0x07 and len(p) == 5 and st["TB"] is None:
                        st["TB"] = int.from_bytes(p[1:5], "big")
                    elif d == "c2m" and p[0] == 0x87:
                        st["open"] = True

                relay.cycle(off_s)
                sniff.run(emit, listen_s)
                ta_ok = st["A"] is not None and st["TA"] == rb.T(st["A"])
                tb_ok = st["B"] is not None and st["TB"] == rb.T(st["B"])
                hx = lambda v: "" if v is None else f"{v:08X}"
                w.writerow([c, "" if st["t"] is None else datetime.fromtimestamp(st["t"]).isoformat(timespec="milliseconds"),
                            hx(st["A"]), hx(st["TA"]), hx(st["B"]), hx(st["TB"]), ta_ok, tb_ok, st["open"], st["ok"], st["bad"]])
                f.flush()
                total += 1
                good += ta_ok and tb_ok and st["open"]
                print(f"cycle {c}/{cycles}: A={hx(st['A']) or '-'} T(A) {'ok' if ta_ok else 'NO'}, "
                      f"T(B) {'ok' if tb_ok else 'NO'}, session {'open' if st['open'] else 'NOT open'}, "
                      f"frames {st['ok']} ok / {st['bad']} bad", flush=True)
        except KeyboardInterrupt:
            print("stopped")
        finally:
            relay.lnk2_power(True)
    print(f"{good}/{total} handshakes complete and matching T() -> {path}")


if __name__ == "__main__":
    main()
