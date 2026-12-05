"""Silkscreen fab checks (JLC DFM): lines >= 0.16 mm; no silk (any shape, any visible text) within
0.15 mm of a drilled hole (via or pad); no label on a pad/via."""
import os, sys
import pcbnew
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from build_board import PCB
M = pcbnew.FromMM
SILK = (pcbnew.F_SilkS, pcbnew.B_SilkS)
b = pcbnew.LoadBoard(PCB)

vias = [(v.GetPosition(), v.GetWidth(pcbnew.F_Cu) // 2) for v in b.GetTracks() if v.GetClass() == "PCB_VIA"]
drills = [(v.GetPosition(), v.GetDrillValue() // 2, "via") for v in b.GetTracks() if v.GetClass() == "PCB_VIA"]
drills += [(p.GetPosition(), max(p.GetDrillSize().x, p.GetDrillSize().y) // 2, f"{f.GetReference()}.{p.GetNumber()}")
           for f in b.GetFootprints() for p in f.Pads() if p.GetDrillSize().x > 0]
pads = vias + [(p.GetPosition(), max(p.GetSize().x, p.GetSize().y) // 2) for f in b.GetFootprints() for p in f.Pads()]

items = []
for f in b.GetFootprints():
    items += [(f.GetReference(), g) for g in f.GraphicalItems()] + [(f.GetReference(), f.Reference())]
items += [("board", d) for d in b.GetDrawings()]

thin, near, lab = 0, [], []
for name, it in items:
    if it.GetLayer() not in SILK or (hasattr(it, "IsVisible") and not it.IsVisible()):
        continue
    if it.GetClass() == "PCB_SHAPE":
        thin += it.GetWidth() < M(0.16)
    poly = pcbnew.SHAPE_POLY_SET()
    it.TransformShapeToPolygon(poly, it.GetLayer(), 0, M(0.005), pcbnew.ERROR_INSIDE)
    for pos, r, hn in drills:
        if poly.Collide(pcbnew.VECTOR2I(pos), r + M(0.15)):
            near.append(f"{name}~{hn}")
    if it.GetClass() in ("PCB_TEXT", "PCB_FIELD"):
        bb = it.GetBoundingBox()
        if any(bb.GetLeft() - r < p.x < bb.GetRight() + r and bb.GetTop() - r < p.y < bb.GetBottom() + r for (p, r) in pads):
            lab.append(it.GetText())
print(f"silk: near holes {len(near)} {near}, lines < 0.16 mm {thin}, labels on pads/vias {lab}")
sys.exit(1 if (near or thin or lab) else 0)
