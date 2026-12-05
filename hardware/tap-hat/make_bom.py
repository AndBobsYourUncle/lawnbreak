"""Write bom.csv (grouped by value + footprint) from design.py, with where each part comes from."""
import csv, collections, design
SOURCE = {
    "RB-0505S": "Mouser order", "LM393": "Mouser order", "6N137": "Mouser order (onsemi 6N137M)",
    "ADS1115": "Mouser order (Adafruit 1085)", "ISO1540": "Adafruit 4903",
    "HK19F-DC5V-SHG": "Amazon", "2N3904": "Amazon pack", "1N4148": "Amazon pack",
    "10k": "Mouser order", "100k": "Mouser order", "1M": "Mouser order", "47k": "Mouser order",
    "470": "Mouser order", "330": "Mouser order", "2.2k": "Mouser order", "1k": "Mouser order",
    "100n": "Mouser order", "10u": "Mouser order",
    "Controller XH-5": "JST XH kit (male 5P header)", "LNK2 1x5 RA": "1x5 right-angle header (Amazon)",
    "Pi GPIO 2x20": "2x20 female header (Amazon), solder on the BOTTOM",
    "LED red 3mm": "Mouser order (any 3 mm red LED)",
    "THRESH test pins": "break 3 pins off a male header strip",
    "TX EN jumper": "break 2 pins off a male header strip + 1 jumper cap",
}
rows = collections.OrderedDict()
for ref, value, kind, _ in design.PARTS:
    key = (value, kind)
    rows.setdefault(key, []).append(ref)
with open("bom.csv", "w", newline="") as f:
    w = csv.writer(f)
    w.writerow(["Qty", "Refs", "Value", "Footprint", "Source"])
    for (value, kind), refs in rows.items():
        src = SOURCE.get(value, "Mouser order" if kind == "TRIM" else "")
        if kind == "TRIM":
            value = "10k trimmer (Bourns 3362P)"
        if kind == "DIP8":
            src += " + 8-pin socket"
        w.writerow([len(refs), " ".join(refs), value, kind, src])
print(open("bom.csv").read())
