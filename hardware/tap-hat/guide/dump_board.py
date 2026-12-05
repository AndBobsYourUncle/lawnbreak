"""Dump a KiCad board to JSON for the build guide (run with KiCad's bundled Python).
Usage: KPY dump_board.py board.kicad_pcb out_full.json   (then minify_board.py)
"""
import json, sys, pcbnew
b = pcbnew.LoadBoard(sys.argv[1]); mm = pcbnew.ToMM
bb = b.GetBoardEdgesBoundingBox()
ox, oy = bb.GetX(), bb.GetY()
P = lambda v: [round(mm(v.x - ox), 3), round(mm(v.y - oy), 3)]
def shape_geo(g):
    s = g.GetShape()
    if s == pcbnew.SHAPE_T_SEGMENT: return {"t": "l", "a": P(g.GetStart()), "b": P(g.GetEnd()), "w": round(mm(g.GetWidth()), 3)}
    if s == pcbnew.SHAPE_T_RECTANGLE: return {"t": "r", "a": P(g.GetStart()), "b": P(g.GetEnd()), "w": round(mm(g.GetWidth()), 3)}
    if s == pcbnew.SHAPE_T_CIRCLE: return {"t": "c", "c": P(g.GetCenter()), "r": round(mm(g.GetRadius()), 3), "w": round(mm(g.GetWidth()), 3)}
    if s == pcbnew.SHAPE_T_ARC: return {"t": "a", "a": P(g.GetStart()), "m": P(g.GetArcMid()), "b": P(g.GetEnd()), "w": round(mm(g.GetWidth()), 3)}
    if s == pcbnew.SHAPE_T_POLY:
        pts = []
        ps = g.GetPolyShape()
        for i in range(ps.OutlineCount()):
            o = ps.Outline(i)
            pts.append([P(o.CPoint(j)) for j in range(o.PointCount())])
        return {"t": "p", "pts": pts, "w": round(mm(g.GetWidth()), 3), "fill": bool(g.IsFilled())}
    return None
out = {"w": round(mm(bb.GetWidth()), 3), "h": round(mm(bb.GetHeight()), 3), "edge": [], "fps": [], "text": []}
for d in b.GetDrawings():
    if d.GetLayer() == pcbnew.Edge_Cuts and d.GetClass() == "PCB_SHAPE":
        out["edge"].append(shape_geo(d))
    elif d.GetLayer() in (pcbnew.F_SilkS, pcbnew.B_SilkS) and d.GetClass() == "PCB_TEXT":
        out["text"].append({"s": d.GetText(), "p": P(d.GetPosition()), "side": "B" if d.GetLayer() == pcbnew.B_SilkS else "F"})
holes = []
for f in b.GetFootprints():
    side = "B" if f.IsFlipped() else "F"
    silk, crt = [], []
    for g in f.GraphicalItems():
        if g.GetClass() != "PCB_SHAPE": continue
        L = g.GetLayer()
        if L in (pcbnew.F_SilkS, pcbnew.B_SilkS):
            x = shape_geo(g); x and silk.append(x)
    cb = f.GetCourtyard(pcbnew.B_CrtYd if f.IsFlipped() else pcbnew.F_CrtYd).BBox() if f.GetCourtyard(pcbnew.F_CrtYd).OutlineCount() or f.GetCourtyard(pcbnew.B_CrtYd).OutlineCount() else None
    pads = []
    for p in f.Pads():
        s = p.GetSize(pcbnew.F_Cu) if hasattr(p, "GetSize") else p.GetSize()
        pads.append({"n": p.GetNumber(), "p": P(p.GetPosition()), "sx": round(mm(s.x), 3), "sy": round(mm(s.y), 3),
                     "rot": round(p.GetOrientation().AsDegrees(), 1),
                     "shape": {pcbnew.PAD_SHAPE_CIRCLE: "c", pcbnew.PAD_SHAPE_RECTANGLE: "r", pcbnew.PAD_SHAPE_OVAL: "o", pcbnew.PAD_SHAPE_ROUNDRECT: "rr"}.get(p.GetShape(pcbnew.F_Cu) if True else 0, "o"),
                     "drill": round(mm(p.GetDrillSize().x), 3), "net": p.GetNetname(), "smd": p.GetDrillSize().x == 0})
    bbx = f.GetBoundingBox(False)
    out["fps"].append({"ref": f.GetReference(), "val": f.GetValue(), "fp": str(f.GetFPID().GetLibItemName()), "side": side,
                       "pos": P(f.GetPosition()), "rot": round(f.GetOrientation().AsDegrees(), 1),
                       "bb": [P(bbx.GetOrigin()), P(bbx.GetEnd())],
                       "crt": [P(cb.GetOrigin()), P(cb.GetEnd())] if cb else None,
                       "silk": silk, "pads": pads})
json.dump(out, open(sys.argv[2], "w"))
for f in out["fps"]: print(f["ref"], f["val"], f["fp"], f["side"], f["pos"], f["rot"], len(f["pads"]), "silk", len(f["silk"]))
print("board", out["w"], out["h"], "edges", len(out["edge"]), "texts", [t["s"] for t in out["text"]])
