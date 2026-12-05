#!/usr/bin/env python3
"""Decode a tap_edges capture into Rain Bird frames. Handles both link layers in one file.

Each burst of activity on a line is classified by its pulse widths: 9600 UART (104 µs bits) or
2400 bit/s Manchester (208 µs half-bits). So a capture that spans a controller power-up shows
the Manchester handshake, the `0E 02` switch, then the UART session.

Usage:
  decode_edges.py capture.txt [--stats] [--raw]
  decode_edges.py --test           self-test on synthetic signals (runs anywhere)
"""
import bisect
import statistics
import sys

import rbproto as rb

UART_BIT = 1e6 / 9600          # 104.17 µs
HALF = 1e6 / 2400 / 2          # 208.33 µs
SILENCE = 3000                 # µs of idle that ends a burst
CHANNELS = (("A", "c2m", "ctrl→mod"), ("B", "m2c", "mod→ctrl"))


# ------------------------------------------------------------------ input
def load(path):
    """Returns (header dict, {"A": [(t_us, level)], "B": [...]}), keeping only changes per channel."""
    hdr, ch = {}, {"A": [], "B": []}
    with open(path) as f:
        for line in f:
            if line.startswith("#"):
                for tok in line[1:].split():
                    if "=" in tok:
                        k, v = tok.split("=", 1)
                        hdr[k] = v
                continue
            tn, a, b = line.split()
            t = int(tn) / 1000.0
            for key, lv in (("A", int(a)), ("B", int(b))):
                if not ch[key] or ch[key][-1][1] != lv:
                    ch[key].append((t, lv))
    return hdr, ch


def runs(changes, t_end=None):
    """[(t, level)] -> [(level, duration_us, start_us)]. The last run lasts until t_end."""
    out = []
    for i, (t, lv) in enumerate(changes):
        nxt = changes[i + 1][0] if i + 1 < len(changes) else (t_end if t_end is not None else t)
        out.append((lv, nxt - t, t))
    return out


def idle_level(rs):
    tot = {0: 0.0, 1: 0.0}
    for lv, d, _ in rs:
        tot[lv] += d
    return 1 if tot[1] >= tot[0] else 0


def bursts(rs, idle):
    """Split runs into bursts separated by any steady level longer than SILENCE.
    Yields (burst, idle level of that burst). The idle level is the level of the silence before it
    (UART idles high, the ME3's power-up Manchester idles low, so it can differ within one capture)."""
    cur, before = [], idle
    for r in rs:
        lv, d, t = r
        if d > SILENCE:
            if cur:
                yield cur, before
            cur, before = [], lv
        else:
            cur.append(r)
    if cur:
        yield cur, before


def classify(burst):
    ds = sorted(d for _, d, _ in burst)
    if len(ds) < 6:
        return None
    short = ds[len(ds) // 10]
    return "uart" if short < 150 else "manchester"


# ------------------------------------------------------------------ UART
def uart_bytes(burst, idle):
    """Sample 8N1 bytes (LSB first). Levels are normalised so idle = 1."""
    starts = [t for _, _, t in burst]
    levels = [lv if idle == 1 else 1 - lv for lv, _, _ in burst]
    end = burst[-1][2] + burst[-1][1]

    def at(t):
        if t >= end:
            return 1
        return levels[max(0, bisect.bisect_right(starts, t) - 1)]

    out, i, t_next = [], 0, -1e18
    for k, (lv, d, t) in enumerate(burst):
        if levels[k] != 0 or t < t_next:
            continue
        v = 0
        for b in range(8):
            v |= at(t + (1.5 + b) * UART_BIT) << b
        stop = at(t + 9.5 * UART_BIT)
        out.append((t, v, stop))
        t_next = t + 9.0 * UART_BIT   # next start bit can't begin before the stop bit
    return out


# ------------------------------------------------------------------ Manchester
def opto_bias(burst):
    """Optos stretch one level and shorten the other. Estimate from single-half-bit pulses."""
    hi = [d for lv, d, _ in burst if lv == 1 and 0.5 * HALF < d < 1.5 * HALF]
    lo = [d for lv, d, _ in burst if lv == 0 and 0.5 * HALF < d < 1.5 * HALF]
    if len(hi) < 3 or len(lo) < 3:
        return 0.0
    return (statistics.median(hi) - statistics.median(lo)) / 2


def half_bits(burst, bias, idle):
    out = []
    for lv, d, _ in burst:
        d = d - bias if lv == 1 else d + bias
        n = round(d / HALF)
        if n not in (1, 2) or abs(d - n * HALF) > 0.35 * n * HALF:
            return None
        out += [lv] * n
    return out


def manchester_decode(burst, idle):
    """Try both phases, both polarities, and a first/last half-bit merged into the idle line; keep the best.
    (The ME3's replies start with a half-bit at the idle level, so it vanishes into the silence before
    the burst: seen on the first real capture, 2026-11-24.)"""
    bias = opto_bias(burst)
    best = (0, None, None)
    for pre, extra in ((0, 0), (0, 1), (1, 0), (1, 1)):
        half_idle = (idle, HALF + bias * (1 if idle else -1), 0)
        b = ([half_idle] if pre else []) + list(burst) + ([half_idle] if extra else [])
        hb = half_bits(b, bias, idle)
        if hb is None:
            continue
        for phase in (0, 1):
            for inv in (False, True):
                bits = []
                for i in range(phase, len(hb) - 1, 2):
                    x, y = hb[i], hb[i + 1]
                    if inv:
                        x, y = 1 - x, 1 - y
                    if x == y:
                        bits = None
                        break
                    bits.append(1 if (x, y) == (1, 0) else 0)
                if not bits:
                    continue
                stream = bytes(int("".join(map(str, bits[i:i + 8])), 2) for i in range(0, len(bits) - 7, 8))
                fr = rb.frames_in(stream, "tm2")
                score = sum(2 if ok else 1 for _, _, ok, _ in fr) + (1 if stream.startswith(b"\xF5\xF5") else 0)
                if score > best[0]:
                    best = (score, stream, fr)
    return best[1], best[2], bias


# ------------------------------------------------------------------ main decode
def decode(ch, raw=False, t_end=None):
    """Returns (events, stats). events: (t_us, dir, label, mode, payload, ok, note).
    t_end: when the recording stopped (µs). Without it, the last level on the busiest channel
    gets zero length, which breaks a burst that runs to the end of a short recording."""
    if t_end is None:
        t_end = max((c[-1][0] for c in ch.values() if c), default=0)
    events, stats = [], {}
    for key, d, label in CHANNELS:
        rs = runs(ch[key], t_end)
        if not rs:
            continue
        idle = idle_level(rs)
        st = stats[key] = {"idle": idle, "uart": 0, "manchester": 0, "bad": 0, "bias": [], "pulses": []}
        for b, idle in bursts(rs, st["idle"]):
            mode = classify(b)
            if mode is None:
                st["bad"] += 1
                continue
            st[mode] += 1
            st["pulses"] += [dd for _, dd, _ in b]
            if mode == "uart":
                by = uart_bytes(b, idle)
                stream = bytes(v for _, v, _ in by)
                if raw:
                    events.append((b[0][2], d, label, mode, stream, True, "raw"))
                fr = rb.frames_in(stream, "uart")
                bad_stop = any(s == 0 for _, _, s in by)
                if not fr:
                    events.append((b[0][2], d, label, mode, stream, False, "no frame"))
                for idx, p, ok, note in fr:
                    t = by[idx][0]
                    events.append((t, d, label, mode, p, ok, (note + (" stopbit" if bad_stop else "")).strip()))
            else:
                stream, fr, bias = manchester_decode(b, idle)
                st["bias"].append(bias)
                if stream is None:
                    events.append((b[0][2], d, label, mode, b"", False, f"undecoded burst ({len(b)} runs)"))
                    continue
                if raw:
                    events.append((b[0][2], d, label, mode, stream, True, "raw"))
                if not fr:
                    events.append((b[0][2], d, label, mode, stream, False, "no frame"))
                for _, p, ok, note in fr:
                    events.append((b[0][2], d, label, mode, p, ok, note))
    events.sort(key=lambda e: e[0])
    return events, stats


def print_events(events, hdr):
    hs = rb.HandshakeTracker()
    for t, d, label, mode, p, ok, note in events:
        flag = "" if ok else f"  !! {note}"
        if note == "raw":
            print(f"{t / 1e6:11.6f} {label} {mode[:4]:4} raw {p.hex(' ').upper()}")
            continue
        print(f"{t / 1e6:11.6f} {label} {mode[:4]:4} {p.hex(' ').upper():<40} {rb.name(p)}{flag}")
        if ok:
            msg = hs.feed(d, p)
            if msg:
                print(f"{'':11} {msg}")


def print_stats(stats, hdr):
    for k in ("duration_s", "edges", "max_poll_gap_us", "gaps_over_50us"):
        if k in hdr:
            print(f"# {k} = {hdr[k]}")
    for key, d, label in CHANNELS:
        st = stats.get(key)
        if not st:
            print(f"# {key} ({label}): no activity")
            continue
        p = sorted(st["pulses"])
        pct = (lambda q: p[int(q * (len(p) - 1))]) if p else (lambda q: 0)
        print(f"# {key} ({label}): idle={'high' if st['idle'] else 'LOW (inverted?)'} bursts: uart {st['uart']}, "
              f"manchester {st['manchester']}, too short {st['bad']}; pulse µs p5/p50/p95 = "
              f"{pct(.05):.0f}/{pct(.5):.0f}/{pct(.95):.0f}"
              + (f"; Manchester opto bias {statistics.median(st['bias']):+.0f} µs" if st["bias"] else ""))


# ------------------------------------------------------------------ synthetic signals (tests)
def synth_uart(payload, t0, idle=1, stretch_hi=0.0, gap_bits=0):
    """[(t_us, level)] for one ME3 UART frame. stretch_hi lengthens high levels (opto distortion)."""
    lv_seq = []
    for byte in rb.build_uart(payload):
        lv_seq += [0] + [(byte >> i) & 1 for i in range(8)] + [1] * (1 + gap_bits)
    return _to_changes(lv_seq, UART_BIT, t0, idle, stretch_hi)


def synth_tm2(payload, t0, reply=False, idle=0, stretch_hi=0.0):
    hb = []
    for byte in rb.build_tm2(payload, reply):
        for k in range(7, -1, -1):
            hb += [1, 0] if (byte >> k) & 1 else [0, 1]
    # line idles low (in Manchester "space") before and after
    return _to_changes(hb + [0, 0], HALF, t0, idle, stretch_hi, idle_level_is_zero=True)


def _to_changes(seq, unit, t0, idle, stretch_hi, idle_level_is_zero=False):
    if idle == 0 and not idle_level_is_zero:
        seq = [1 - x for x in seq]
    out, t, prev = [], t0, None
    i = 0
    while i < len(seq):
        j = i
        while j < len(seq) and seq[j] == seq[i]:
            j += 1
        if seq[i] != prev:
            out.append((t, seq[i]))
            prev = seq[i]
        dur = (j - i) * unit
        t += dur + (stretch_hi if seq[i] == 1 else -stretch_hi)
        i = j
    return out, t


def self_test():
    cases = 0
    fails = 0

    def check(cond, what):
        nonlocal cases, fails
        cases += 1
        if not cond:
            fails += 1
        print(("ok   " if cond else "FAIL ") + what)

    check(rb.T(0x12345678) == 0x8ACF17EB, "T(0x12345678) = 8ACF17EB")
    check(rb.T_inv(0x8ACF17EB) == 0x12345678, "T_inv round trip")
    check(rb.crc8(bytes([0x01, 0x00, 0x87])) == 0xF7, "CRC-8 of 01 00 87 = F7 (captured 1C 01 00 87 F7 1D)")
    check(rb.build_uart([0x40]) == bytes.fromhex("1C 01 00 40 AC 1D"), "UART frame for 40 = 1C 01 00 40 AC 1D")
    check(rb.build_uart([0x39, 0x00, 0x03, 0x01]) == bytes.fromhex("1C 04 00 39 00 03 01 93 1D"), "UART frame for 39 00 03 01")
    tm2 = bytes.fromhex("CC0C381D0DB7EA00000101FFFF000000")
    check((0x10 + sum(tm2)) & 0xFF == 0xEB, "TM2 checksum of the captured 16-byte frame = EB")
    p = [0x86, 0x1C, 0x1B, 0x1D, 0x00, 1, 2, 3, 4]
    check(rb.frames_in(rb.build_uart(p), "uart")[0][1] == bytes(p), "escaping round trip")

    # A synthetic session: Manchester handshake + 0E 02, then UART handshake + polls.
    A, B = 0xA1B2C3D4, 0x01020304
    script = [
        ("tm2", "B", [0x06] + list(A.to_bytes(4, "big")), False),
        ("tm2", "A", [0x86] + list(rb.T(A).to_bytes(4, "big")) + list(B.to_bytes(4, "big")), True),
        ("tm2", "B", [0x07] + list(rb.T(B).to_bytes(4, "big")), False),
        ("tm2", "A", [0x87], True),
        ("tm2", "B", [0x0E, 0x02], False),
        ("tm2", "A", [0x8E, 0x02], True),
        ("uart", "B", [0x06] + list(A.to_bytes(4, "big")), False),
        ("uart", "A", [0x86] + list(rb.T(A).to_bytes(4, "big")) + list(B.to_bytes(4, "big")), True),
        ("uart", "B", [0x07] + list(rb.T(B).to_bytes(4, "big")), False),
        ("uart", "A", [0x87], True),
        ("uart", "B", [0x3F, 0x00], False),
        ("uart", "A", [0xBF, 0x00, 0x1C, 0x00, 0x00, 0x00], True),
    ]
    for stretch in (0.0, 40.0):
        ch = {"A": [(0.0, 1)], "B": [(0.0, 1)]}
        t = 10000.0
        for mode, key, payload, reply in script:
            if mode == "tm2":
                # Manchester line idles low; drop the channel low first, then back high after
                ch[key].append((t - 5000, 0))
                chg, t2 = synth_tm2(payload, t, reply, stretch_hi=stretch)
                ch[key] += chg
                ch[key].append((t2 + 5000, 1))
                t = t2 + 20000
            else:
                chg, t2 = synth_uart(payload, t, stretch_hi=stretch * 0.4)
                ch[key] += chg
                t = t2 + 20000
        for key in ch:
            dedup = []
            for e in ch[key]:
                if not dedup or dedup[-1][1] != e[1]:
                    dedup.append(e)
            ch[key] = dedup
        ev, _ = decode(ch)
        got = [(e[3], e[1], list(e[4])) for e in ev if e[5] and e[6] != "raw"]
        want = [("manchester" if m == "tm2" else "uart", "c2m" if k == "A" else "m2c", p) for m, k, p, _ in script]
        check(got == want, f"mixed Manchester+UART session decodes (opto stretch {stretch:.0f} µs)")
        if got != want:
            for g in got:
                print("     got", g)
        hs, msgs = rb.HandshakeTracker(), []
        for e in ev:
            m = hs.feed(e[1], e[4])
            if m:
                msgs.append(m)
        check(sum("OK" in m for m in msgs) == 4, "handshake tracker verifies T(A) and T(B) in both sessions")
    print(f"{cases - fails}/{cases} passed")
    return fails == 0


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 1
    if sys.argv[1] == "--test":
        return 0 if self_test() else 1
    hdr, ch = load(sys.argv[1])
    events, stats = decode(ch, raw="--raw" in sys.argv)
    print_events(events, hdr)
    if "--stats" in sys.argv or not events:
        print_stats(stats, hdr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
