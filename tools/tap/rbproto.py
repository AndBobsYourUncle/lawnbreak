# Parts of this file (the command-name table, line layout and helpers) derive from adidoo's
# rainbird-esp-me3 tools (github.com/adidoo/rainbird-esp-me3, MIT, (c) 2026 adidoo).
# See LICENSE-adidoo-rainbird-esp-me3.txt in this folder.
"""Rain Bird accessory-port protocol helpers (ESP-ME3 and ESP-TM2). Pure Python, no Pi needed.

Two link layers share one connector (see research/02-protocol.md §5.2):
- "manchester": 2400 bit/s, 208 µs half-bits, TM2 framing  F5 F5 [F5] 1C len payload sum 1D,
  sum = (len + sum(payload)) & 0xFF. The ME3 speaks only this after a power-up.
- "uart": 9600 8N1, idle high, ME3 framing  1C len 00 payload crc 1D, crc = CRC-8/0x07 over
  len 00 payload. The controller switches to this after `0E 02`, until it loses power.
Both escape 1B/1C/1D between the delimiters as 1B 02 / 1B 01 / 1B 03.

Handshake (both): 06 A -> 86 T(A) B -> 07 T(B) -> 87.  T = 13 steps of a 32-bit LFSR with
feedback parity(x & 0x80718611); an all-zero result becomes FFFFFFFF.
Credits: T() from biggestchungus (HA thread 998452 post #18); ME3 confirmation and the
Manchester-then-UART start-up from adidooo (post #23, github.com/adidoo/rainbird-esp-me3, MIT).
"""

MASK = 0x80718611
UNESC = {0x01: 0x1C, 0x02: 0x1B, 0x03: 0x1D}
ESC = {0x1C: 0x01, 0x1B: 0x02, 0x1D: 0x03}

COMMANDS = {
    0x02: "ModelAndVersion", 0x03: "AvailableStations", 0x04: "CommandSupport", 0x05: "SerialNumber",
    0x06: "Challenge", 0x07: "ChallengeAnswer", 0x0B: "ControllerFirmwareVersion", 0x0C: "Object",
    0x0D: "Startup0D", 0x0E: "LinkMode", 0x10: "CurrentTime", 0x11: "SetCurrentTime",
    0x12: "CurrentDate", 0x13: "SetCurrentDate", 0x30: "WaterBudget", 0x31: "WaterBudgetSet",
    0x36: "RainDelayGet", 0x37: "RainDelaySet", 0x38: "ManuallyRunProgram", 0x39: "ManuallyRunStation",
    0x3A: "TestStations", 0x3B: "CurrentQueue", 0x3D: "StationFaults?", 0x3E: "CurrentRainSensorState",
    0x3F: "CurrentStationsActive", 0x40: "StopIrrigation", 0x42: "AdvanceStation",
    0x48: "CurrentIrrigationState", 0x49: "CurrentControllerStateSet", 0x4A: "ControllerEventTimestamp",
    0x4B: "StackManuallyRunStation", 0x4C: "CombinedControllerState", 0x62: "Flow?", 0x63: "FlowSensorGet",
    0x64: "FlowSensorSet",
}


# ---------------------------------------------------------------- handshake
def parity(x):
    return bin(x).count("1") & 1


def T(x, steps=13):
    for _ in range(steps):
        x = ((x << 1) & 0xFFFFFFFF) | parity(x & MASK)
        if x == 0:
            x = 0xFFFFFFFF
    return x


def T_inv(y, steps=13):
    """Inverse of T (ignoring the all-zero substitution, which never matters in practice)."""
    for _ in range(steps):
        lo, fb = y >> 1, y & 1
        y = lo | ((parity(lo & MASK) ^ fb) << 31)
    return y


# ---------------------------------------------------------------- checksums / escaping
def crc8(data, poly=0x07):
    c = 0
    for b in data:
        c ^= b
        for _ in range(8):
            c = ((c << 1) ^ poly) & 0xFF if c & 0x80 else (c << 1) & 0xFF
    return c


def unescape(body):
    out, i = bytearray(), 0
    while i < len(body):
        if body[i] == 0x1B and i + 1 < len(body):
            out.append(UNESC.get(body[i + 1], body[i + 1]))
            i += 2
        else:
            out.append(body[i])
            i += 1
    return bytes(out)


def escape(body):
    out = bytearray()
    for b in body:
        out += bytes([0x1B, ESC[b]]) if b in ESC else bytes([b])
    return bytes(out)


# ---------------------------------------------------------------- frames
def build_uart(payload):
    inner = bytes([len(payload), 0x00]) + bytes(payload)
    return b"\x1C" + escape(inner + bytes([crc8(inner)])) + b"\x1D"


def build_tm2(payload, reply=False):
    body = bytes([len(payload)]) + bytes(payload)
    body += bytes([(len(payload) + sum(payload)) & 0xFF])
    return b"\xF5" * (3 if reply else 2) + b"\x1C" + escape(body) + b"\x1D"


def parse_uart_body(raw):
    """raw = bytes between 1C and 1D (still escaped). Returns (payload, ok, note)."""
    c = unescape(raw)
    if len(c) < 3:
        return c, False, "short"
    n, role, payload, crc = c[0], c[1], c[2:-1], c[-1]
    ok_len, ok_crc = n == len(payload), crc8(c[:-1]) == crc
    note = "" if ok_len and ok_crc else ("len" if not ok_len else "crc")
    if role != 0:
        note = (note + f" role={role:02X}").strip()
    return payload, ok_len and ok_crc, note


def parse_tm2_body(raw):
    c = unescape(raw)
    if len(c) < 2:
        return c, False, "short"
    n, payload, chk = c[0], c[1:-1], c[-1]
    ok = n == len(payload) and chk == (n + sum(payload)) & 0xFF
    return payload, ok, "" if ok else "sum"


def frames_in(stream, mode):
    """Split a byte stream into frames. Returns list of (start_index, payload, ok, note)."""
    out, i = [], 0
    parse = parse_uart_body if mode == "uart" else parse_tm2_body
    while i < len(stream):
        if stream[i] == 0x1C:
            j = bytes(stream).find(b"\x1D", i + 1)
            if j < 0:
                out.append((i, bytes(stream[i + 1:]), False, "unterminated"))
                break
            p, ok, note = parse(bytes(stream[i + 1:j]))
            out.append((i, p, ok, note))
            i = j + 1
        else:
            i += 1
    return out


def name(payload):
    if not payload:
        return "?"
    op = payload[0]
    if op == 0x01 and len(payload) >= 2:
        return "ACK " + COMMANDS.get(payload[1], f"{payload[1]:02X}")
    if op == 0x00 and len(payload) >= 2:
        return "NAK " + COMMANDS.get(payload[1], f"{payload[1]:02X}")
    if op in COMMANDS:
        return COMMANDS[op]
    if op & 0x80 and (op & 0x7F) in COMMANDS:
        return "re " + COMMANDS[op & 0x7F]
    return f"{op:02X}?"


class HandshakeTracker:
    """Feed decoded frames in time order; reports each 06/86/07/87 exchange and checks T()."""

    def __init__(self):
        self.a = self.b = self.ta = None

    def feed(self, direction, payload):
        """direction: 'm2c' (module->controller) or 'c2m'. Returns a message string or None."""
        if not payload:
            return None
        op = payload[0]
        if direction == "m2c" and op == 0x06 and len(payload) == 5:
            self.a, self.b, self.ta = int.from_bytes(payload[1:5], "big"), None, None
            return None
        if direction == "c2m" and op == 0x86 and len(payload) == 9:
            self.ta, self.b = int.from_bytes(payload[1:5], "big"), int.from_bytes(payload[5:9], "big")
            if self.a is None:
                return f"handshake: 86 without a seen 06 (T_inv(T(A)) = {T_inv(self.ta):08X})"
            ok = T(self.a) == self.ta
            return f"handshake: A={self.a:08X} T(A) {'OK' if ok else f'MISMATCH (expected {T(self.a):08X})'} B={self.b:08X}"
        if direction == "m2c" and op == 0x07 and len(payload) == 5:
            tb = int.from_bytes(payload[1:5], "big")
            if self.b is None:
                return f"handshake: 07 {tb:08X} without a seen 86"
            ok = T(self.b) == tb
            return f"handshake: T(B) {'OK' if ok else f'MISMATCH (expected {T(self.b):08X}, got {tb:08X})'}"
        if direction == "c2m" and op == 0x87:
            return "handshake: 87, session open"
        return None
