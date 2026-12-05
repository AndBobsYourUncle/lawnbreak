"""Report the minimum distance from each SMD pad to any plated hole (THT pad or via) — JLC 'tht to smd'."""
import os, sys
import pcbnew
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from build_board import PCB
b = pcbnew.LoadBoard(PCB)
smd = [(f.GetReference(), p) for f in b.GetFootprints() for p in f.Pads() if p.GetAttribute() == pcbnew.PAD_ATTRIB_SMD]
holes = [("pad " + f.GetReference(), p.GetEffectiveShape(pcbnew.F_Cu)) for f in b.GetFootprints() for p in f.Pads()
         if p.GetAttribute() == pcbnew.PAD_ATTRIB_PTH]
holes += [("via", v.GetEffectiveShape(pcbnew.F_Cu)) for v in b.GetTracks() if v.GetClass() == "PCB_VIA"]
worst = 99
for ref, p in smd:
    ps = p.GetEffectiveShape(pcbnew.F_Cu)
    for what, hs in holes:
        for c in (0.5, 0.8, 1.0, 1.2, 1.5):
            if ps.Collide(hs, pcbnew.FromMM(c)):
                if c < 1.5:
                    print(f"  {ref}.{p.GetNumber()} within {c} mm of {what}")
                worst = min(worst, c)
                break
print("min SMD-to-hole clearance bucket:", "≥1.5 mm" if worst == 99 else f"<{worst} mm")
