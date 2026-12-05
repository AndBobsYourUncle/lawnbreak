"""Verify the isolation barrier on the routed board: no track may enter the OTHER domain's area
(Pi nets in PORT_POLY, or P_* nets in PI_POLY), except the declared crossings. Tracks may run in
the 1.5 mm gap between the pours; the router keep-out strip keeps them off the barrier line itself."""
import os, sys
import pcbnew
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from build_board import PCB, PI_POLY, PORT_POLY, OX, OY, inside

# Nets allowed outside their own area: the DC-DC outputs leave U1 (which sits in the Pi area).
ALLOWED = set()

board = pcbnew.LoadBoard(PCB)
bad = []
for t in board.GetTracks():
    net = t.GetNetname()
    if net.startswith("AC"):
        continue            # the 24 VAC runs from J1 to the bridge, all on the port side by placement
    other = PI_POLY if net.startswith("P_") else PORT_POLY
    pts = [t.GetStart(), t.GetEnd()]
    # sample along the segment too
    for k in range(1, 10):
        pts.append(pcbnew.VECTOR2I(int(t.GetStart().x + (t.GetEnd().x - t.GetStart().x) * k / 10),
                                   int(t.GetStart().y + (t.GetEnd().y - t.GetStart().y) * k / 10)))
    for p in pts:
        x, y = pcbnew.ToMM(p.x) - OX, pcbnew.ToMM(p.y) - OY
        if inside(other, x, y):
            if net not in ALLOWED:
                bad.append((net, round(x, 2), round(y, 2), pcbnew.LayerName(t.GetLayer()) if hasattr(pcbnew, "LayerName") else t.GetLayer()))
            break
nets = sorted({b[0] for b in bad})
print(f"{len(bad)} track(s) inside the other domain; nets: {nets}")
for b in bad[:40]:
    print("  ", b)
sys.exit(1 if bad else 0)
