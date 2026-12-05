"""Report courtyard overlaps between top-side parts on the placed board (before routing)."""
import pcbnew
from build_board import PCB, _courtyard_bb, _overlap
import sys
b = pcbnew.LoadBoard(sys.argv[1] if len(sys.argv) > 1 else PCB)
fps = [f for f in b.GetFootprints() if not f.IsFlipped() and f.GetReference() != "H"]
bad = 0
for i, f in enumerate(fps):
    for g in fps[i + 1:]:
        a, c = _courtyard_bb(f), _courtyard_bb(g)
        ox, oy = min(a[2], c[2]) - max(a[0], c[0]), min(a[3], c[3]) - max(a[1], c[1])
        if ox > 0 and oy > 0:
            bad += 1
            print(f"courtyard overlap {f.GetReference()} / {g.GetReference()}: {ox:.2f} x {oy:.2f} mm")
print(f"{bad} courtyard overlap(s)")
