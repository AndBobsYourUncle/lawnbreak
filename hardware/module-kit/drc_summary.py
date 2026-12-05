"""Summarise a kicad-cli DRC JSON report. Cosmetic silkscreen findings are counted, not listed."""
import collections
import json
import sys

COSMETIC = {"silk_over_copper", "silk_edge_clearance", "text_height", "lib_footprint_issues"}   # silk_overlap fails: a label on an outline is unreadable

d = json.load(open(sys.argv[1]))
counts = collections.Counter(v["type"] for v in d["violations"])
unconnected = d.get("unconnected_items", [])
serious = [v for v in d["violations"] if v["type"] not in COSMETIC]
print("DRC:", dict(counts), "| unconnected:", len(unconnected))
for v in serious:
    print(f"  {v['severity'].upper():7s} {v['type']}: " + " / ".join(i["description"][:70] for i in v["items"]))
for v in unconnected:
    print("  UNCONNECTED: " + " / ".join(i["description"][:70] for i in v["items"]))
errors = [v for v in serious if v["severity"] == "error"] + unconnected
print("RESULT:", "PASS (no errors, no unconnected)" if not errors else f"{len(errors)} error(s) to fix")
sys.exit(1 if errors else 0)
