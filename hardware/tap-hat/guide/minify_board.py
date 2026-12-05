"""Shrink a dump_board.py JSON to what the build guide's renderer uses (the BOARD constant).

Drops fields the guide never reads (footprint id, rotation, courtyard, line widths, nets), shortens
pad keys (shape -> s, drill -> d), rounds coordinates to 0.01 mm, and renames the four mounting
holes from "H" to "H<index>" so every ref is unique.
Usage: python3 minify_board.py board_full.json board.json
"""
import json
import sys


def r(v):
    if isinstance(v, float):
        return round(v, 2)
    if isinstance(v, list):
        return [r(x) for x in v]
    if isinstance(v, dict):
        return {k: r(x) for k, x in v.items()}
    return v


def shape(g):
    return r({k: v for k, v in g.items() if k != "w"})


def main(src, dst):
    a = json.load(open(src))
    out = {"w": r(a["w"]), "h": r(a["h"]), "edge": [shape(e) for e in a["edge"]], "text": r(a["text"]), "fps": []}
    for i, f in enumerate(a["fps"]):
        out["fps"].append({
            # the mounting holes are all "H": make their refs unique
            "ref": f["ref"] + str(i) if f["ref"] == "H" else f["ref"],
            "val": f["val"], "side": f["side"], "pos": r(f["pos"]), "bb": r(f["bb"]),
            "silk": [shape(g) for g in f["silk"]],
            "pads": [r({"n": p["n"], "p": p["p"], "sx": p["sx"], "sy": p["sy"], "rot": p["rot"],
                        "s": p["shape"], "d": p["drill"], "smd": p["smd"]}) for p in f["pads"]],
        })
    json.dump(out, open(dst, "w"), separators=(",", ":"))


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
