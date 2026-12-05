"""Build the tap HAT PCB from design.py using KiCad's pcbnew API.

Run with KiCad's bundled Python (see Makefile / README):
  KPY build_board.py place     -> tap-hat.kicad_pcb (placed, unrouted) + tap-hat.dsn
  KPY build_board.py import    -> imports tap-hat.ses (Freerouting), fills zones, saves

Coordinates are mm, origin = board top-left, +Y down (KiCad convention).
Mechanical data: docs/pcb/mechanical-refs.md.
"""
import math
import os
import sys

import pcbnew

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import design  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
PCB = os.path.join(HERE, "tap-hat.kicad_pcb")
DSN = os.path.join(HERE, "tap-hat.dsn")
SES = os.path.join(HERE, "tap-hat.ses")
FPLIB = os.path.join(os.path.dirname(sys.executable), "..", "..", "..", "..", "..", "SharedSupport", "footprints")
FPLIB = os.path.normpath(os.environ.get("KICAD_FPLIB", FPLIB))

OX, OY = 100.0, 100.0          # place the board away from the sheet origin
W, H = 65.0, 68.0              # HAT width; 12 mm overhang past the Pi's USB-C/HDMI edge


def P(x, y):
    return pcbnew.VECTOR2I(pcbnew.FromMM(OX + x), pcbnew.FromMM(OY + y))


def mm(v):
    return pcbnew.ToMM(v)


# ---------------------------------------------------------------- domains
# Barrier centreline (1.5 mm copper-free gap around it):
BARRIER_PATH = [(0, 26), (44, 26), (44, 29.25), (53.4, 29.25), (53.4, 6.5), (65, 6.5)]
PI_POLY = [(0, 0), (65, 0), (65, 5.75), (52.65, 5.75), (52.65, 28.5),
           (44.75, 28.5), (44.75, 25.25), (0, 25.25)]
PORT_POLY = [(0, 26.75), (43.25, 26.75), (43.25, 30.0), (54.15, 30.0),
             (54.15, 7.25), (65, 7.25), (65, 68), (0, 68)]
# Port-net pads that deliberately sit in the Pi area (DC-DC outputs; their traces cross).
DOMAIN_EXCEPTIONS = {("U1", "5"), ("U1", "6")}


def inside(poly, x, y):
    c = False
    n = len(poly)
    for i in range(n):
        x1, y1 = poly[i]
        x2, y2 = poly[(i + 1) % n]
        if (y1 > y) != (y2 > y) and x < (x2 - x1) * (y - y1) / (y2 - y1) + x1:
            c = not c
    return c


# ---------------------------------------------------------------- custom footprints
def _pad(fp, num, x, y, drill=1.0, size=1.8, square=False):
    pad = pcbnew.PAD(fp)
    pad.SetNumber(str(num))
    pad.SetAttribute(pcbnew.PAD_ATTRIB_PTH)
    pad.SetShape(pcbnew.PAD_SHAPE_RECT if square else pcbnew.PAD_SHAPE_CIRCLE)
    pad.SetSize(pcbnew.VECTOR2I(pcbnew.FromMM(size), pcbnew.FromMM(size)))
    pad.SetDrillSize(pcbnew.VECTOR2I(pcbnew.FromMM(drill), pcbnew.FromMM(drill)))
    pad.SetLayerSet(pad.PTHMask())
    pad.SetFPRelativePosition(pcbnew.VECTOR2I(pcbnew.FromMM(x), pcbnew.FromMM(y)))
    fp.Add(pad)


def _rect(fp, layer, x1, y1, x2, y2, width=0.12):
    for (a, b, c, d) in [(x1, y1, x2, y1), (x2, y1, x2, y2), (x2, y2, x1, y2), (x1, y2, x1, y1)]:
        seg = pcbnew.PCB_SHAPE(fp)
        seg.SetShape(pcbnew.SHAPE_T_SEGMENT)
        seg.SetLayer(layer)
        seg.SetWidth(pcbnew.FromMM(width))
        seg.SetStart(pcbnew.VECTOR2I(pcbnew.FromMM(a), pcbnew.FromMM(b)))
        seg.SetEnd(pcbnew.VECTOR2I(pcbnew.FromMM(c), pcbnew.FromMM(d)))
        fp.Add(seg)


def _finish(fp, name, cx1, cy1, cx2, cy2, silk=True):
    fp.SetFPID(pcbnew.LIB_ID("tap", name))
    _rect(fp, pcbnew.F_CrtYd, cx1, cy1, cx2, cy2, 0.05)
    if silk:
        _rect(fp, pcbnew.F_SilkS, cx1 + 0.1, cy1 + 0.1, cx2 - 0.1, cy2 - 0.1, 0.12)
    return fp


def fp_breakout(board, kind):
    """Adafruit 25.4 x 17.78 breakouts. Local origin = board centre; Eagle (x,y) -> (x-12.7, 8.89-y).
    Unrotated: Eagle bottom row (y=2.54) is at local y=+6.35."""
    fp = pcbnew.FOOTPRINT(board)
    if kind == "ADS1115":
        bottom = ["VIN", "GND", "SCL", "SDA", "ADDR", "ALRT"]       # x = 6.35..19.05
        top = ["AP", "A3", "A2", "A1", "A0", "AN"]
        xs = [6.35 + 2.54 * i for i in range(6)]
    else:  # ISO1540: side 1 bottom row, side 2 top row; order VCC, SCL, SDA, GND at x = 8.89..16.51
        bottom = ["VCC1", "SCL1", "SDA1", "GND1"]
        top = ["VCC2", "SCL2", "SDA2", "GND2"]
        xs = [8.89 + 2.54 * i for i in range(4)]
    for name, x in zip(bottom, xs):
        _pad(fp, name, x - 12.7, 6.35, square=(name in ("VIN", "VCC1")))
    for name, x in zip(top, xs):
        _pad(fp, name, x - 12.7, -6.35, square=(name == "VCC2"))
    return _finish(fp, f"Adafruit_{kind}", -12.95, -9.14, 12.95, 9.14)


def fp_relay(board):
    """HK19F / Omron G5V-2 pattern, 1.0 mm drills. Local origin = pin 1; coil end at y=0."""
    fp = pcbnew.FOOTPRINT(board)
    for num, x, y in [(1, 0, 0), (16, 7.62, 0), (4, 0, 7.62), (13, 7.62, 7.62),
                      (6, 0, 12.70), (11, 7.62, 12.70), (8, 0, 17.78), (9, 7.62, 17.78)]:
        _pad(fp, num, x, y, square=(num == 1))
    return _finish(fp, "Relay_HK19F_DPDT", -1.4, -1.4, 9.0, 19.0)


def fp_sip7(board):
    """RECOM RB SIP-7: pins 1,2,4,5,6 at 0/2.54/7.62/10.16/12.70. Pin 1 is 2.0 from the body end.
    The 1.27 face offset side is unverified, so the courtyard covers both possibilities."""
    fp = pcbnew.FOOTPRINT(board)
    for num, x in [(1, 0), (2, 2.54), (4, 7.62), (5, 10.16), (6, 12.70)]:
        _pad(fp, num, x, 0, square=(num == 1))
    return _finish(fp, "RECOM_RB_SIP7", -2.1, -4.8, 17.7, 4.8)


def fp_trim(board):
    """Bourns 3362P: pins 1 and 3 5.08 apart, wiper 2 centred and offset 2.54. Body 6.60 x 6.99.
    Body position from the Bourns 3362 datasheet's 3362P drawing: the pin-1/3 row is 3.53 from the
    body edge AWAY from pin 2, so the body spans -3.53 .. +3.46 in y, and the pins are centred in x
    (0.76 from each side). v1 guessed -2.4 .. +4.7, so the real body sat 1.1 mm further from pin 2
    than the silk: RV2 hit U2's socket (2026-11-24 build). The courtyard adds 0.25 all round."""
    fp = pcbnew.FOOTPRINT(board)
    _pad(fp, 1, 0, 0, drill=0.8, size=1.5, square=True)
    _pad(fp, 3, 5.08, 0, drill=0.8, size=1.5)
    _pad(fp, 2, 2.54, 2.54, drill=0.8, size=1.5)
    return _finish(fp, "Bourns_3362P", -1.01, -3.78, 6.09, 3.71)


CUSTOM = {"ADS1115": lambda b: fp_breakout(b, "ADS1115"), "ISO1540": lambda b: fp_breakout(b, "ISO1540"),
          "RELAY": fp_relay, "SIP7": fp_sip7, "TRIM": fp_trim}

# design.py pin names -> footprint pad numbers
PINMAP = {
    "K1": {"COIL+": "1", "COIL-": "16", "COM1": "4", "NC1": "6", "NO1": "8",
           "COM2": "13", "NC2": "11", "NO2": "9"},
    "D1": {"K": "1", "A": "2"},
    "Q1": {"E": "1", "B": "2", "C": "3"},    # onsemi 2N3904BU: E-B-C
    "D2": {"K": "1", "A": "2"},              # LED_D3.0mm: pad 1 (square) = cathode, flat side
}

# Override some stock footprints with smaller/standing variants.
FP_OVERRIDE = {
    "R": "Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P2.54mm_Vertical",
    "DO35": "Diode_THT:D_DO-35_SOD27_P2.54mm_Vertical_AnodeUp",
}

# ---------------------------------------------------------------- placement (centre x, y, rot deg)
# "C" = place by pad-bbox centre. Rotations verified by the checks in place_all().
PLACE = {
    # Pi header: socket on the bottom, pin 1 at (8.37, 4.77), pin 2 at (8.37, 2.23)
    "J3": ("PIN1", 8.37, 4.77, None),
    # straddling parts along the barrier (y = 26)
    "K1": ("PIN1", 2.6, 22.0, 0),            # coil (Pi) on top, contacts below
    "U3": ("C", 17.0, 26.0, 90),
    "U4": ("C", 28.0, 26.0, 90),
    "U5": ("C", 39.0, 26.0, 270),            # rotated 180 vs U3/U4: LED side is the Pi side
    "A2": ("C", 53.7, 23.4, 270),            # ISO1540, side 1 left (Pi), side 2 right (port)
    # Pi side
    "U1": ("PIN1", 16.0, 11.5, 0),
    "Q1": ("C", 6.8, 9.2, 0),
    "R13": ("C", 12.0, 9.4, 90),
    "R14": ("C", 10.4, 14.6, 0),
    "D1": ("C", 3.6, 14.2, 0),
    "R5": ("C", 35.4, 9.4, 90),
    "R6": ("C", 38.6, 9.4, 90),
    "C6": ("C", 42.0, 10.6, 90),
    "C2": ("C", 16.6, 18.4, 0),
    "C7": ("C", 24.6, 18.4, 0),
    "R7": ("C", 36.0, 18.4, 0),
    "D2": ("C", 41.9, 17.5, 0),              # relay LED (v2), in the free pocket by U5
    "R18": ("C", 36.6, 14.6, 0),
    # port side
    "U2": ("C", 17.5, 37.4, 90),
    "J4": ("C", 15.8, 57.3, 90),             # threshold test pins under the trimmers: A GND B left to right
    "C8": ("C", 33.6, 34.8, 0),              # v2: shifted left 2.4 mm to make room for JP1
    "JP1": ("C", 41.3, 34.4, 90),            # TX enable jumper (cap off while the LNK2 is fitted)
    "RV1": ("C", 4.6, 46.3, 0),             # v2: +0.5 mm: corrected body sits between K1 and the mounting hole
    "RV2": ("C", 12.3, 48.1, 0),            # v2: +1.5 mm, clear of U2's socket
    "R1": ("C", 18.6, 47.0, 90),
    "R2": ("C", 21.7, 47.0, 90),
    "R3": ("C", 24.8, 47.0, 90),
    "R4": ("C", 27.9, 47.0, 90),
    "C5": ("C", 14.5, 52.6, 0),
    "C3": ("C", 23.4, 53.2, 0),
    "C4": ("C", 28.6, 53.4, 90),
    "A1": ("C", 45.2, 46.7, 180),            # ADS1115: digital row up (toward the ISO1540)
    "R10": ("C", 33.8, 58.6, 90),
    "R11": ("C", 37.4, 58.6, 90),
    "R12": ("C", 41.0, 58.6, 90),
    "R15": ("C", 44.6, 58.6, 90),
    "R16": ("C", 48.2, 58.6, 90),
    "R17": ("C", 51.8, 58.6, 90),
    "C9": ("C", 55.6, 59.6, 90),
    "J1": ("PIN1", 9.6, 63.4, 0),            # XH-5 to the controller, bottom-left
    "J2": ("PIN1", 38.16, 64.0, -90),        # LNK2 right-angle header; pads run right-to-left, pins off the bottom edge
}


def load_fp(board, ref, kind):
    if kind in CUSTOM:
        return CUSTOM[kind](board)
    libname = FP_OVERRIDE.get(kind, design.FP[kind])
    lib, name = libname.split(":")
    fp = pcbnew.FootprintLoad(os.path.join(FPLIB, lib + ".pretty"), name)
    if fp is None:
        raise SystemExit(f"footprint not found: {libname}")
    return fp


def pad_bbox_centre(fp):
    xs = [mm(p.GetPosition().x) for p in fp.Pads()]
    ys = [mm(p.GetPosition().y) for p in fp.Pads()]
    return (min(xs) + max(xs)) / 2, (min(ys) + max(ys)) / 2


def pad_xy(pad):
    return mm(pad.GetPosition().x) - OX, mm(pad.GetPosition().y) - OY


def add_line(board, layer, pts, width=0.15, closed=False):
    seq = list(zip(pts, pts[1:] + (pts[:1] if closed else [])))
    for (x1, y1), (x2, y2) in seq:
        s = pcbnew.PCB_SHAPE(board)
        s.SetShape(pcbnew.SHAPE_T_SEGMENT)
        s.SetLayer(layer)
        s.SetWidth(pcbnew.FromMM(width))
        s.SetStart(P(x1, y1))
        s.SetEnd(P(x2, y2))
        board.Add(s)


def add_arc(board, layer, cx, cy, r, a0, width=0.1):
    s = pcbnew.PCB_SHAPE(board)
    s.SetShape(pcbnew.SHAPE_T_ARC)
    s.SetLayer(layer)
    s.SetWidth(pcbnew.FromMM(width))
    s.SetCenter(P(cx, cy))
    s.SetStart(P(cx + r * math.cos(math.radians(a0)), cy + r * math.sin(math.radians(a0))))
    s.SetArcAngleAndEnd(pcbnew.EDA_ANGLE(90, pcbnew.DEGREES_T), True)
    board.Add(s)


def add_text(board, layer, x, y, txt, size=1.0, mirror=False, bold=False, angle=0):
    t = pcbnew.PCB_TEXT(board)
    t.SetTextAngle(pcbnew.EDA_ANGLE(angle, pcbnew.DEGREES_T))
    t.SetText(txt)
    t.SetLayer(layer)
    t.SetPosition(P(x, y))
    t.SetTextSize(pcbnew.VECTOR2I(pcbnew.FromMM(size), pcbnew.FromMM(size)))
    t.SetTextThickness(pcbnew.FromMM(max(0.16, size * (0.2 if bold else 0.15))))
    if mirror:
        t.SetMirrored(True)
    board.Add(t)


def add_dot(board, x, y, r, layer=None):
    s = pcbnew.PCB_SHAPE(board)
    s.SetShape(pcbnew.SHAPE_T_CIRCLE)
    s.SetLayer(layer if layer is not None else pcbnew.F_SilkS)
    s.SetFilled(True)
    s.SetWidth(pcbnew.FromMM(0.16))          # JLC minimum silk line (check_silk.py)
    s.SetCenter(P(x, y))
    s.SetEnd(P(x + r, y))
    board.Add(s)


def add_zone(board, net, layer, poly, priority=0):
    z = pcbnew.ZONE(board)
    z.SetLayer(layer)
    z.SetNet(net)
    z.SetAssignedPriority(priority)
    z.SetLocalClearance(pcbnew.FromMM(0.4))
    z.SetMinThickness(pcbnew.FromMM(0.25))
    z.SetPadConnection(pcbnew.ZONE_CONNECTION_THERMAL)
    z.SetThermalReliefGap(pcbnew.FromMM(0.4))
    z.SetThermalReliefSpokeWidth(pcbnew.FromMM(0.5))
    z.SetIslandRemovalMode(pcbnew.ISLAND_REMOVAL_MODE_ALWAYS)
    ol = z.Outline()
    ol.NewOutline()
    for x, y in poly:
        ol.Append(pcbnew.FromMM(OX + x), pcbnew.FromMM(OY + y))
    board.Add(z)


def add_keepout_circle(board, x, y, r):
    z = pcbnew.ZONE(board)
    z.SetIsRuleArea(True)
    z.SetDoNotAllowTracks(True)
    z.SetDoNotAllowVias(True)
    z.SetDoNotAllowZoneFills(True)
    z.SetDoNotAllowPads(False)
    z.SetDoNotAllowFootprints(False)
    ls = pcbnew.LSET()
    ls.AddLayer(pcbnew.F_Cu)
    ls.AddLayer(pcbnew.B_Cu)
    z.SetLayerSet(ls)
    ol = z.Outline()
    ol.NewOutline()
    for i in range(16):
        a = 2 * math.pi * i / 16
        ol.Append(pcbnew.FromMM(OX + x + r * math.cos(a)), pcbnew.FromMM(OY + y + r * math.sin(a)))
    board.Add(z)


def rounded_rect(x0, y0, x1, y1, r, n=6):
    pts = []
    for cx, cy, a0 in [(x1 - r, y0 + r, 270), (x1 - r, y1 - r, 0), (x0 + r, y1 - r, 90), (x0 + r, y0 + r, 180)]:
        for i in range(n + 1):
            a = math.radians(a0 + 90 * i / n)
            pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    return pts


def _rule_area(board, poly):
    z = pcbnew.ZONE(board)
    z.SetIsRuleArea(True)
    z.SetDoNotAllowTracks(True)
    z.SetDoNotAllowVias(True)
    z.SetDoNotAllowZoneFills(False)
    z.SetDoNotAllowPads(False)
    z.SetDoNotAllowFootprints(False)
    ls = pcbnew.LSET()
    ls.AddLayer(pcbnew.F_Cu)
    ls.AddLayer(pcbnew.B_Cu)
    z.SetLayerSet(ls)
    ol = z.Outline()
    ol.NewOutline()
    for x, y in poly:
        ol.Append(pcbnew.FromMM(OX + x), pcbnew.FromMM(OY + y))
    board.Add(z)
    return z


def add_edge_keepout(board, m=0.6, r=3.0):
    """Track/via keep-out margin along the edge, built from simple polygons (Freerouting drops
    polygon holes, and it doesn't know KiCad's copper-to-edge clearance)."""
    ri = r - m
    # straight strips between the corner arcs
    _rule_area(board, [(r, -1), (W - r, -1), (W - r, m), (r, m)])
    _rule_area(board, [(r, H - m), (W - r, H - m), (W - r, H + 1), (r, H + 1)])
    _rule_area(board, [(-1, r), (m, r), (m, H - r), (-1, H - r)])
    _rule_area(board, [(W - m, r), (W + 1, r), (W + 1, H - r), (W - m, H - r)])
    # corners: everything outside the inset arc
    for cx, cy, a0, ox, oy in [(r, r, 180, -1, -1), (W - r, r, 270, W + 1, -1),
                               (W - r, H - r, 0, W + 1, H + 1), (r, H - r, 90, -1, H + 1)]:
        arc = [(cx + ri * math.cos(math.radians(a0 + 90 * i / 8)),
                cy + ri * math.sin(math.radians(a0 + 90 * i / 8))) for i in range(9)]
        _rule_area(board, arc + [(arc[-1][0], oy) if a0 in (180, 0) else (ox, arc[-1][1]), (ox, oy),
                                 (ox, arc[0][1]) if a0 in (180, 0) else (arc[0][0], oy)])


# The only place copper may cross the barrier: the DC-DC output pair (P_5V / P_GND),
# which leaves U1 in the Pi area. Window sits between the U3 and U4 sockets.
BARRIER_WINDOW_X = (21.2, 23.8)


def add_barrier_keepout(board, half=0.4):
    """No tracks/vias in a strip along the barrier path, except the U1-output window."""
    segs = list(zip(BARRIER_PATH, BARRIER_PATH[1:]))
    for (x1, y1), (x2, y2) in segs:
        if y1 == y2:  # horizontal
            lo, hi = sorted((x1, x2))
            spans = [(lo, hi)]
            if y1 == BARRIER_PATH[0][1]:
                wa, wb = BARRIER_WINDOW_X
                spans = [(lo, wa), (wb, hi)]
            for a, b in spans:
                _rule_area(board, [(a - half, y1 - half), (b + half, y1 - half), (b + half, y1 + half), (a - half, y1 + half)])
        else:          # vertical
            lo, hi = sorted((y1, y2))
            _rule_area(board, [(x1 - half, lo - half), (x1 + half, lo - half), (x1 + half, hi + half), (x1 - half, hi + half)])


def setup_rules(board):
    ds = board.GetDesignSettings()
    ds.SetCopperLayerCount(2)
    nc = ds.m_NetSettings.GetDefaultNetclass()
    nc.SetClearance(pcbnew.FromMM(0.2))
    nc.SetTrackWidth(pcbnew.FromMM(0.25))
    nc.SetViaDiameter(pcbnew.FromMM(0.7))
    nc.SetViaDrill(pcbnew.FromMM(0.35))
    ds.m_MinClearance = pcbnew.FromMM(0.15)
    ds.m_TrackMinWidth = pcbnew.FromMM(0.15)
    ds.m_ViasMinSize = pcbnew.FromMM(0.6)
    ds.m_MinThroughDrill = pcbnew.FromMM(0.3)
    ds.m_CopperEdgeClearance = pcbnew.FromMM(0.5)
    ds.m_HoleClearance = pcbnew.FromMM(0.25)


def place_all():
    board = pcbnew.BOARD()
    setup_rules(board)

    nets = {}

    def net(name):
        if name not in nets:
            n = pcbnew.NETINFO_ITEM(board, name)
            board.Add(n)
            nets[name] = n
        return nets[name]

    problems = []
    for ref, value, kind, pins in design.PARTS:
        fp = load_fp(board, ref, kind)
        fp.SetReference(ref)
        fp.SetValue(value)
        board.Add(fp)
        how, x, y, rot = PLACE[ref]
        if ref == "J3":
            fp.SetPosition(P(x, y))
            fp.Flip(fp.GetPosition(), pcbnew.FLIP_DIRECTION_LEFT_RIGHT)
            # find the rotation that puts pin 2 on the board-edge row and pin 39 to the right
            for r in (0, 90, 180, 270):
                fp.SetOrientationDegrees(r)
                pads = {p.GetNumber(): pad_xy(p) for p in fp.Pads()}
                p2, p39 = pads["2"], pads["39"]
                if abs(p2[0] - 8.37) < 0.05 and abs(p2[1] - 2.23) < 0.05 and abs(p39[0] - 56.63) < 0.05:
                    break
            else:
                problems.append("J3: no rotation matches the HAT header position")
        else:
            fp.SetOrientationDegrees(rot)
            if how == "PIN1":
                fp.SetPosition(P(x, y))
                p1 = [p for p in fp.Pads() if p.GetNumber() in ("1",)]
                if p1:  # move so pad 1 lands exactly on (x, y)
                    px, py = pad_xy(p1[0])
                    fp.Move(pcbnew.VECTOR2I(pcbnew.FromMM(x - px), pcbnew.FromMM(y - py)))
            else:
                fp.SetPosition(P(x, y))
                cx, cy = pad_bbox_centre(fp)
                fp.Move(pcbnew.VECTOR2I(pcbnew.FromMM(OX + x - cx), pcbnew.FromMM(OY + y - cy)))

        # nets
        pmap = PINMAP.get(ref, {})
        wanted = {str(pmap.get(k, k)): v for k, v in pins.items()}
        padnums = {p.GetNumber() for p in fp.Pads()}
        for k in wanted:
            if k not in padnums:
                problems.append(f"{ref}: design pin {k} not on footprint (pads {sorted(padnums)})")
        for pad in fp.Pads():
            n = wanted.get(pad.GetNumber())
            if n:
                pad.SetNet(net(n))
                # domain check
                px, py = pad_xy(pad)
                port = n.startswith("P_")
                ok = inside(PORT_POLY if port else PI_POLY, px, py)
                if not ok and (ref, pad.GetNumber()) not in DOMAIN_EXCEPTIONS:
                    problems.append(f"{ref}.{pad.GetNumber()} ({n}) at ({px:.2f},{py:.2f}) is outside the "
                                    f"{'PORT' if port else 'PI'} area")
            if px_out(pad):
                problems.append(f"{ref}.{pad.GetNumber()} pad off the board at {pad_xy(pad)}")

    # board outline, rounded corners R3
    r = 3.0
    add_line(board, pcbnew.Edge_Cuts, [(r, 0), (W - r, 0)], 0.1)
    add_line(board, pcbnew.Edge_Cuts, [(W, r), (W, H - r)], 0.1)
    add_line(board, pcbnew.Edge_Cuts, [(W - r, H), (r, H)], 0.1)
    add_line(board, pcbnew.Edge_Cuts, [(0, H - r), (0, r)], 0.1)
    add_arc(board, pcbnew.Edge_Cuts, r, r, r, 180)
    add_arc(board, pcbnew.Edge_Cuts, W - r, r, r, 270)
    add_arc(board, pcbnew.Edge_Cuts, W - r, H - r, r, 0)
    add_arc(board, pcbnew.Edge_Cuts, r, H - r, r, 90)

    # mounting holes (NPTH 2.75) + 3.1 mm copper keep-outs
    for (x, y) in [(3.5, 3.5), (61.5, 3.5), (3.5, 52.5), (61.5, 52.5)]:
        fp = pcbnew.FootprintLoad(os.path.join(FPLIB, "MountingHole.pretty"), "MountingHole_2.7mm_M2.5")
        fp.SetPosition(P(x, y))
        fp.SetReference("H")
        fp.Reference().SetVisible(False)
        board.Add(fp)
        add_keepout_circle(board, x, y, 3.1)

    add_edge_keepout(board)
    add_barrier_keepout(board)
    for fp in board.GetFootprints():
        if fp.GetReference().startswith("SJ"):
            x0, y0, x1, y1 = _bb(fp)
            z = _rule_area(board, [(x0 - 1.3, y0 - 1.3), (x1 + 1.3, y0 - 1.3), (x1 + 1.3, y1 + 1.3), (x0 - 1.3, y1 + 1.3)])
            z.SetDoNotAllowTracks(False)   # tracks fine; only vias are kept away

    # Ground pours are added AFTER routing (cmd_import). If they exist before export, Freerouting
    # treats them as planes that already connect every ground pin and skips those connections.

    # silkscreen
    add_text(board, pcbnew.F_SilkS, 6.2, 18.0, "PI SIDE", 0.9, bold=True)
    add_text(board, pcbnew.F_SilkS, 27.5, 40.5, "PORT SIDE", 0.9, bold=True)
    add_text(board, pcbnew.F_SilkS, 15.0, 59.6, "TO CONTROLLER, 1 = RED", 0.8)
    add_text(board, pcbnew.F_SilkS, 6.3, 63.4, "1", 0.8, bold=True)      # J1 pin 1 (left)
    add_text(board, pcbnew.F_SilkS, 22.9, 63.4, "5", 0.8, bold=True)     # J1 pin 5
    add_text(board, pcbnew.F_SilkS, 48.6, 65.6, "LNK2: BUTTON DOWN", 0.8, bold=True)
    add_text(board, pcbnew.F_SilkS, 40.0, 64.0, "1", 0.8, bold=True)     # J2 pin 1 (right: counts the other way)
    add_text(board, pcbnew.F_SilkS, 26.2, 64.0, "5", 0.8, bold=True)
    add_text(board, pcbnew.F_SilkS, 8.2, 57.3, "THRESH", 0.8)
    j4 = {p.GetNumber(): pad_xy(p) for f in board.GetFootprints() if f.GetReference() == "J4" for p in f.Pads()}
    if not j4["1"][0] < j4["2"][0] < j4["3"][0]:
        problems.append("J4: pin 1 should be on the left")
    for num, lbl in (("1", "A"), ("2", "GND"), ("3", "B")):
        add_text(board, pcbnew.F_SilkS, j4[num][0], 55.3, lbl, 0.8)
    add_text(board, pcbnew.F_SilkS, 41.3, 32.4, "TX", 0.8, bold=True)
    add_text(board, pcbnew.F_SilkS, 41.2, 20.2, "LNK2 OFF", 0.8)
    # pin-1 dots beside every chip (v1 builders had to infer pin 1 from the socket notch).
    # Try spots around pad 1 and keep the first one clear of all silk lines and pads.
    silk_boxes = []
    for f in board.GetFootprints():
        for g in f.GraphicalItems():
            if g.GetClass() != "PCB_SHAPE" or g.GetLayer() != pcbnew.F_SilkS:
                continue
            if g.GetShape() == pcbnew.SHAPE_T_RECTANGLE:     # not split yet: use its four edges
                x0, y0, x1, y1 = _bb(g)
                silk_boxes += [(x0 - .25, y0 - .25, x1 + .25, y0 + .25), (x0 - .25, y1 - .25, x1 + .25, y1 + .25),
                               (x0 - .25, y0 - .25, x0 + .25, y1 + .25), (x1 - .25, y0 - .25, x1 + .25, y1 + .25)]
            else:
                silk_boxes.append(_bb(g, 0.25))
    pad_boxes = [_bb(p, 0.3) for f in board.GetFootprints() for p in f.Pads()]
    for f in board.GetFootprints():
        if f.GetReference() not in ("U1", "U2", "U3", "U4", "U5"):
            continue
        pads = {p.GetNumber(): pad_xy(p) for p in f.Pads()}
        (px, py), (qx, qy) = pads["1"], pads["2"]
        cx, cy = [sum(v) / len(v) for v in zip(*pads.values())]
        ax, ay = px - qx, py - qy                       # along the row, away from pin 2
        n = (ax * ax + ay * ay) ** 0.5
        ax, ay = ax / n, ay / n
        bx, by = -ay, ax                                # across the row, pointing away from the centre
        if (px + bx - cx) ** 2 + (py + by - cy) ** 2 < (px - cx) ** 2 + (py - cy) ** 2:
            bx, by = -bx, -by
        cands = [(px + d * bx, py + d * by) for d in (1.9, 2.2, 2.6)]
        cands += [(px + d * ax, py + d * ay) for d in (2.2, 2.6, 3.0)]
        cands += [(px + d * (ax + bx) / 1.414, py + d * (ay + by) / 1.414) for d in (2.4, 2.8, 3.2)]
        # last resort: inside the socket outline, between pin 1 and the opposite row (visible
        # while the socket is fitted; the notch then confirms it)
        cands += [(px - d * bx, py - d * by) for d in (2.0, 2.4)]
        for ox, oy in cands:
            box = (ox - 0.35, oy - 0.35, ox + 0.35, oy + 0.35)
            if not any(_overlap(box, b) for b in silk_boxes + pad_boxes):
                break
        else:
            print(f"silk: no clear spot for {f.GetReference()}'s pin-1 dot")
            continue
        add_dot(board, ox, oy, 0.35)
        silk_boxes.append((ox - 0.6, oy - 0.6, ox + 0.6, oy + 0.6))
        _rule_area(board, [(ox - 0.8, oy - 0.8), (ox + 0.8, oy - 0.8), (ox + 0.8, oy + 0.8), (ox - 0.8, oy + 0.8)])
    # maker's mark on the bottom, in an area reserved before routing (no B.Cu tracks/vias),
    # between A1's two header rows
    mx0, my0, mx1, my1 = 33.2, 43.2, 57.2, 49.4
    z = pcbnew.ZONE(board)
    z.SetIsRuleArea(True)
    z.SetDoNotAllowTracks(True)
    z.SetDoNotAllowVias(True)
    z.SetDoNotAllowZoneFills(False)
    z.SetDoNotAllowPads(False)
    z.SetDoNotAllowFootprints(False)
    z.SetLayer(pcbnew.B_Cu)
    ol = z.Outline()
    ol.NewOutline()
    for x, y in [(mx0, my0), (mx1, my0), (mx1, my1), (mx0, my1)]:
        ol.Append(pcbnew.FromMM(OX + x), pcbnew.FromMM(OY + y))
    board.Add(z)
    add_text(board, pcbnew.B_SilkS, (mx0 + mx1) / 2, 45.4, "RAINBIRD TAP HAT v2", 1.4, mirror=True, bold=True)
    add_text(board, pcbnew.B_SilkS, (mx0 + mx1) / 2, 48.0, "2026-11", 0.9, mirror=True)

    tidy_silk(board)
    pcbnew.SaveBoard(PCB, board)
    return board, problems


def _bb(item, grow=0.0):
    b = item.GetBoundingBox()
    return (mm(b.GetLeft()) - OX - grow, mm(b.GetTop()) - OY - grow,
            mm(b.GetRight()) - OX + grow, mm(b.GetBottom()) - OY + grow)


def _overlap(a, b):
    ox, oy = min(a[2], b[2]) - max(a[0], b[0]), min(a[3], b[3]) - max(a[1], b[1])
    return ox * oy if ox > 0 and oy > 0 else 0.0


def _dist(pt, b):
    dx = max(b[0] - pt[0], 0, pt[0] - b[2])
    dy = max(b[1] - pt[1], 0, pt[1] - b[3])
    return (dx * dx + dy * dy) ** 0.5


def _courtyard_bb(fp):
    cy = fp.GetCourtyard(pcbnew.F_CrtYd)
    if cy.OutlineCount():
        b = cy.BBox()
        return (mm(b.GetLeft()) - OX, mm(b.GetTop()) - OY, mm(b.GetRight()) - OX, mm(b.GetBottom()) - OY)
    return _bb(fp)


def _seg_point_dist(ax, ay, bx, by, px, py):
    dx, dy = bx - ax, by - ay
    L = dx * dx + dy * dy
    t = 0.0 if L == 0 else max(0.0, min(1.0, ((px - ax) * dx + (py - ay) * dy) / L))
    qx, qy = ax + t * dx, ay + t * dy
    return ((px - qx) ** 2 + (py - qy) ** 2) ** 0.5


def tidy_silk(board, with_vias=False):
    """Clip silk outlines around pads (first pass) or vias (second pass, after routing), then place
    every reference label where it overlaps nothing.
    The via pass uses plain geometry: KiCad's SWIG shape-collision calls misbehave on routed boards."""
    CLR = pcbnew.FromMM(0.25)
    allpads = [] if with_vias else [p for f in board.GetFootprints() for p in f.Pads()]
    vias = [(v.GetPosition().x, v.GetPosition().y, v.GetWidth(pcbnew.F_Cu) // 2)
            for v in board.GetTracks() if v.GetClass() == "PCB_VIA"] if with_vias else []

    def hits(pt, half_w):
        x, y = pt
        for (vx, vy, vr) in vias:
            if ((x - vx) ** 2 + (y - vy) ** 2) ** 0.5 < vr + CLR + half_w:
                return True
        v = pcbnew.VECTOR2I(int(x), int(y))
        for pd in allpads:
            if pd.GetEffectiveShape(pcbnew.F_Cu).Collide(v, CLR + half_w):
                return True
            if pd.GetDrillSizeX() > 0 and pd.GetEffectiveHoleShape().Collide(v, CLR + half_w):
                return True
        return False

    for f in board.GetFootprints():
        # split silk rectangles (e.g. DIP socket outlines) into 4 segments so they can be clipped
        for g in list(f.GraphicalItems()):
            if (g.GetClass() == "PCB_SHAPE" and g.GetLayer() in (pcbnew.F_SilkS, pcbnew.B_SilkS)
                    and g.GetShape() == pcbnew.SHAPE_T_RECTANGLE):
                (x0, y0), (x1, y1) = (g.GetStart().x, g.GetStart().y), (g.GetEnd().x, g.GetEnd().y)
                layer, width = g.GetLayer(), g.GetWidth()
                f.Remove(g)
                for a, c in (((x0, y0), (x1, y0)), ((x1, y0), (x1, y1)), ((x1, y1), (x0, y1)), ((x0, y1), (x0, y0))):
                    seg = pcbnew.PCB_SHAPE(f)
                    seg.SetShape(pcbnew.SHAPE_T_SEGMENT)
                    seg.SetLayer(layer)
                    seg.SetWidth(width)
                    seg.SetStart(pcbnew.VECTOR2I(*a))
                    seg.SetEnd(pcbnew.VECTOR2I(*c))
                    f.Add(seg)
        for g in list(f.GraphicalItems()):
            if g.GetClass() != "PCB_SHAPE" or g.GetLayer() not in (pcbnew.F_SilkS, pcbnew.B_SilkS):
                continue
            if g.GetWidth() < pcbnew.FromMM(0.16):
                g.SetWidth(pcbnew.FromMM(0.16))
            hw = g.GetWidth() // 2
            if with_vias:
                if g.GetShape() != pcbnew.SHAPE_T_SEGMENT:
                    poly = pcbnew.SHAPE_POLY_SET()   # arcs/circles: drop if their stroke nears a via
                    g.TransformShapeToPolygon(poly, g.GetLayer(), 0, pcbnew.FromMM(0.005), pcbnew.ERROR_INSIDE)
                    if any(poly.Collide(pcbnew.VECTOR2I(vx, vy), vr + CLR) for (vx, vy, vr) in vias):
                        f.Remove(g)
                    continue
                sx, sy, ex, ey = g.GetStart().x, g.GetStart().y, g.GetEnd().x, g.GetEnd().y
                touch = any(_seg_point_dist(sx, sy, ex, ey, vx, vy) < vr + CLR + hw for (vx, vy, vr) in vias)
            else:
                gs = g.GetEffectiveShape()
                touch = any(gs.Collide(pd.GetEffectiveShape(pcbnew.F_Cu), CLR) or
                            (pd.GetDrillSizeX() > 0 and gs.Collide(pd.GetEffectiveHoleShape(), CLR))
                            for pd in allpads)
            if not touch:
                continue
            if g.GetShape() != pcbnew.SHAPE_T_SEGMENT:
                f.Remove(g)          # arcs/circles touching a pad: drop (rare)
                continue
            # clip the segment: keep only the stretches that clear every pad/via
            sx, sy, ex, ey = g.GetStart().x, g.GetStart().y, g.GetEnd().x, g.GetEnd().y
            length = ((ex - sx) ** 2 + (ey - sy) ** 2) ** 0.5
            n = max(2, int(length / pcbnew.FromMM(0.05)))
            pts = [(sx + (ex - sx) * i / n, sy + (ey - sy) * i / n) for i in range(n + 1)]
            free = [not hits(pt, hw) for pt in pts]
            spans, st = [], None
            for i, ok in enumerate(free + [False]):
                if ok and st is None:
                    st = i
                if not ok and st is not None:
                    spans.append((st, i - 1))
                    st = None
            layer, width = g.GetLayer(), g.GetWidth()
            f.Remove(g)
            for i0, i1 in spans:
                if (i1 - i0) * length / n < pcbnew.FromMM(0.4):
                    continue
                seg = pcbnew.PCB_SHAPE(f)
                seg.SetShape(pcbnew.SHAPE_T_SEGMENT)
                seg.SetLayer(layer)
                seg.SetWidth(width)
                seg.SetStart(pcbnew.VECTOR2I(int(pts[i0][0]), int(pts[i0][1])))
                seg.SetEnd(pcbnew.VECTOR2I(int(pts[i1][0]), int(pts[i1][1])))
                f.Add(seg)

    if with_vias:
        # nudge free-standing silk labels off vias/pads (vias move between routing runs)
        circles = vias + [(pd.GetPosition().x, pd.GetPosition().y, max(pd.GetSize().x, pd.GetSize().y) // 2)
                          for f in board.GetFootprints() for pd in f.Pads()]
        m = pcbnew.FromMM(0.2)

        def clear(t):
            bb = t.GetBoundingBox()
            return not any(bb.GetLeft() - r - m < x < bb.GetRight() + r + m and
                           bb.GetTop() - r - m < y < bb.GetBottom() + r + m for (x, y, r) in circles)

        for d in board.GetDrawings():
            if d.GetClass() != "PCB_TEXT" or d.GetLayer() not in (pcbnew.F_SilkS, pcbnew.B_SilkS) or clear(d):
                continue
            home = d.GetPosition()
            offs = sorted({(dx * 0.25, dy * 0.25) for dx in range(-8, 9) for dy in range(-8, 9)},
                          key=lambda o: o[0] ** 2 + o[1] ** 2)
            for dx, dy in offs:
                d.SetPosition(pcbnew.VECTOR2I(home.x + pcbnew.FromMM(dx), home.y + pcbnew.FromMM(dy)))
                if clear(d):
                    break
            else:
                d.SetPosition(home)
                print(f"silk: could not clear label {d.GetText()!r}")

    fps = [f for f in board.GetFootprints() if f.GetReference() != "H"]
    for f in fps:
        if f.IsFlipped():
            f.Reference().SetVisible(False)   # only the Pi header (J3) is on the bottom; its label sat on its pins
    top_fps = [f for f in fps if not f.IsFlipped()]
    crt = {f.GetReference(): _courtyard_bb(f) for f in top_fps}
    pads = [_bb(p, 0.35) for f in fps for p in f.Pads()]
    if with_vias:
        pads += [_bb(v, 0.35) for v in board.GetTracks() if v.GetClass() == "PCB_VIA"]

    # barrier silk (currently disabled below): the path minus every courtyard it passes through
    seg_boxes = []
    for (x1, y1), (x2, y2) in zip(BARRIER_PATH, BARRIER_PATH[1:]):
        horiz = y1 == y2
        lo, hi = sorted((x1, x2) if horiz else (y1, y2))
        cuts = []
        for (a, b, c, d) in crt.values():
            if horiz and b - 0.3 <= y1 <= d + 0.3:
                cuts.append((a - 0.3, c + 0.3))
            if not horiz and a - 0.3 <= x1 <= c + 0.3:
                cuts.append((b - 0.3, d + 0.3))
        spans, cur = [], lo
        for ca, cb in sorted(cuts):
            if cb <= cur or ca >= hi:
                continue
            if ca > cur:
                spans.append((cur, ca))
            cur = max(cur, cb)
        if cur < hi:
            spans.append((cur, hi))
        for a, b in spans:
            if True:             # parts cover nearly the whole barrier; the pour gap + PI/PORT labels mark it instead
                continue
            pts = [(a, y1), (b, y1)] if horiz else [(x1, a), (x1, b)]
            add_line(board, pcbnew.F_SilkS, pts, 0.2)
            seg_boxes.append((min(p[0] for p in pts) - 0.2, min(p[1] for p in pts) - 0.2,
                              max(p[0] for p in pts) + 0.2, max(p[1] for p in pts) + 0.2))

    # board-level texts already placed are obstacles too
    placed = [_bb(d, 0.15) for d in board.GetDrawings()
              if d.GetClass() == "PCB_TEXT" and d.GetLayer() == pcbnew.F_SilkS]
    placed += seg_boxes
    # every footprint's silk lines too, so labels don't land on outlines (A1/A2 breakout frames)
    placed += [_bb(g, 0.1) for f in board.GetFootprints() for g in f.GraphicalItems()
               if g.GetClass() == "PCB_SHAPE" and g.GetLayer() == pcbnew.F_SilkS]

    inner = (0.8, 0.8, W - 0.8, H - 0.8)
    BIG = {"U1", "U2", "U3", "U4", "U5", "K1", "A1", "A2", "RV1", "RV2"}
    order = sorted(top_fps, key=lambda f: -((crt[f.GetReference()][2] - crt[f.GetReference()][0]) *
                                           (crt[f.GetReference()][3] - crt[f.GetReference()][1])))
    for fp in order:
        ref = fp.Reference()
        name = fp.GetReference()
        fp.Value().SetVisible(False)
        if name in ("J4", "JP1"):
            ref.SetVisible(False)          # labelled by function (TH A / GND / TH B, TX) instead
            continue
        x0, y0, x1, y1 = crt[name]
        cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
        best = None
        for size in (0.8, 0.65):
            ref.SetTextSize(pcbnew.VECTOR2I(pcbnew.FromMM(size), pcbnew.FromMM(size)))
            ref.SetTextThickness(pcbnew.FromMM(max(0.16, size * 0.15)))
            cands = []
            if name in BIG:
                cands += [(cx, cy, 0), (cx, cy - 2.0, 0), (cx, cy + 2.0, 0)]
            for k in (0.8, 1.4, 2.0):
                g = size * k
                cands += [(cx, y0 - g, 0), (cx, y1 + g, 0), (x0 - g * 1.4, cy, 90), (x1 + g * 1.4, cy, 90),
                          (x0 - g * 3.0, cy, 0), (x1 + g * 3.0, cy, 0),
                          (x0, y0 - g, 0), (x1, y0 - g, 0), (x0, y1 + g, 0), (x1, y1 + g, 0)]
            for (tx, ty, ang) in cands:
                ref.SetTextAngle(pcbnew.EDA_ANGLE(ang, pcbnew.DEGREES_T))
                ref.SetPosition(P(tx, ty))
                tb = _bb(ref)
                score = 0.0
                if tb[0] < inner[0] or tb[1] < inner[1] or tb[2] > inner[2] or tb[3] > inner[3]:
                    score += 1000
                score += 10 * sum(_overlap(tb, pb) for pb in pads)
                score += 5 * sum(_overlap(tb, ob) for ob in placed)
                score += 3 * sum(_overlap(tb, cb) for r, cb in crt.items() if r != name)
                # never closer to another part than to its own (avoid swapped-part mistakes)
                lx, ly = (tb[0] + tb[2]) / 2, (tb[1] + tb[3]) / 2
                own = _dist((lx, ly), crt[name])
                other = min(_dist((lx, ly), cb) for r, cb in crt.items() if r != name)
                if other < own + 0.3:
                    score += 2.0 + (own - other)
                score += 0.01 * (size == 0.65)
                if best is None or score < best[0]:
                    best = (score, tx, ty, ang, size)
        score, tx, ty, ang, size = best
        ref.SetTextSize(pcbnew.VECTOR2I(pcbnew.FromMM(size), pcbnew.FromMM(size)))
        ref.SetTextThickness(pcbnew.FromMM(max(0.16, size * 0.15)))
        ref.SetTextAngle(pcbnew.EDA_ANGLE(ang, pcbnew.DEGREES_T))
        ref.SetPosition(P(tx, ty))
        placed.append(_bb(ref, 0.15))
        if score > 0.5:
            print(f"silk: {name} label still overlaps (score {score:.1f})")


def px_out(pad):
    x, y = pad_xy(pad)
    return not (0.5 < x < W - 0.5 and 0.5 < y < H - 0.5)


def patch_project_rules():
    """pcbnew.SaveBoard doesn't persist BOARD_DESIGN_SETTINGS minimums into the .kicad_pro,
    so write the fab limits there directly (JLCPCB 2-layer standard: 0.127 mm track/space)."""
    import json
    pro = PCB.replace(".kicad_pcb", ".kicad_pro")
    d = json.load(open(pro))
    rules = d.setdefault("board", {}).setdefault("design_settings", {}).setdefault("rules", {})
    rules.update({"min_track_width": 0.15, "min_clearance": 0.15, "min_copper_edge_clearance": 0.5,
                  "min_via_diameter": 0.6, "min_through_hole_diameter": 0.3, "min_hole_clearance": 0.25})
    json.dump(d, open(pro, "w"), indent=2)


def cmd_place():
    board, problems = place_all()
    board = pcbnew.LoadBoard(PCB)
    ok = pcbnew.ExportSpecctraDSN(board, DSN)
    print(f"saved {os.path.basename(PCB)}; DSN export {'ok' if ok else 'FAILED'}")
    for p in problems:
        print("PROBLEM:", p)
    print(f"{len(problems)} problem(s)")


def place_makers_mark(board):
    """Put the bottom-side name/date where it covers the least bottom copper (tracks, vias, pads).
    Routing differs run to run, so this runs after the SES import."""
    lines = [("RAINBIRD TAP HAT v2", 1.4, True, 0.0), ("2026-11", 0.9, False, 3.0)]
    w, h = 24.0, 4.6                               # approx. block size, mm
    items = []   # (x0, y0, x1, y1, weight)
    for t in board.GetTracks():
        if t.IsOnLayer(pcbnew.B_Cu):
            bb = t.GetBoundingBox()
            items.append((mm(bb.GetLeft()) - OX - 0.2, mm(bb.GetTop()) - OY - 0.2,
                          mm(bb.GetRight()) - OX + 0.2, mm(bb.GetBottom()) - OY + 0.2, 1.0))
    for fp in board.GetFootprints():
        for pad in fp.Pads():
            bb = pad.GetBoundingBox()
            items.append((mm(bb.GetLeft()) - OX - 0.8, mm(bb.GetTop()) - OY - 0.8,
                          mm(bb.GetRight()) - OX + 0.8, mm(bb.GetBottom()) - OY + 0.8, 3.0))
    best = None
    for cx10 in range(int((1 + w / 2) * 10), int((W - 1 - w / 2) * 10), 5):
        for cy10 in range(300, int((H - 1 - h) * 10), 5):
            cx, cy = cx10 / 10, cy10 / 10
            x0, y0, x1, y1 = cx - w / 2, cy - 1.0, cx + w / 2, cy - 1.0 + h
            pads_hit = 0
            area = 0.0
            for (a, b, c, d, wt) in items:
                ox, oy = min(x1, c) - max(x0, a), min(y1, d) - max(y0, b)
                if ox > 0 and oy > 0:
                    area += wt * ox * oy
            score = area + 0.02 * abs(cx - 45.2)    # prefer the centre of the A1 area on ties
            if best is None or score < best[0]:
                best = (score, cx, cy)
    _, cx, cy = best
    for txt, size, bold, dy in lines:
        add_text(board, pcbnew.B_SilkS, cx, cy + dy, txt, size, mirror=True, bold=bold)
    print(f"maker's mark at ({cx:.1f}, {cy:.1f}), copper overlap {best[0]:.2f} mm^2")


def cmd_import():
    board = pcbnew.LoadBoard(PCB)
    if not pcbnew.ImportSpecctraSES(board, SES):
        raise SystemExit("SES import failed")
    # Freerouting necks traces down to squeeze past pads; keep everything >= 0.15 mm (JLC-safe)
    widened = 0
    for t in board.GetTracks():
        if t.GetClass() == "PCB_TRACK" and t.GetWidth() < pcbnew.FromMM(0.15):
            t.SetWidth(pcbnew.FromMM(0.15))
            widened += 1
    if widened:
        print(f"widened {widened} necked track segment(s) to 0.15 mm")
    tidy_silk(board, with_vias=True)   # vias exist now: clip outlines and move labels off them
    # ground pours per domain, both layers; the 1.5 mm gap between them is the isolation barrier
    for layer in (pcbnew.F_Cu, pcbnew.B_Cu):
        add_zone(board, board.FindNet("GND"), layer, PI_POLY)
        add_zone(board, board.FindNet("P_GND"), layer, PORT_POLY)
    filler = pcbnew.ZONE_FILLER(board)
    filler.Fill(board.Zones())
    pcbnew.SaveBoard(PCB, board)
    patch_project_rules()
    tracks = [t for t in board.GetTracks()]
    print(f"imported routes: {sum(1 for t in tracks if t.GetClass() == 'PCB_TRACK')} tracks, "
          f"{sum(1 for t in tracks if t.GetClass() == 'PCB_VIA')} vias; zones filled")


if __name__ == "__main__":
    {"place": cmd_place, "import": cmd_import}[sys.argv[1]]()
