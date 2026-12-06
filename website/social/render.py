#!/usr/bin/env python3
"""Renders og-card.html to docs/images/og-card.jpg at 2x (2400x1260) with headless Chrome.

JPEG, not PNG: some apps (WhatsApp) skip preview images much over 300 KB."""
import tempfile
import os, subprocess
HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "..", "docs", "images", "og-card.jpg")
PNG = os.path.join(tempfile.mkdtemp(), "og-card.png")
CHROME = "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome"
subprocess.run([CHROME, "--headless=new", "--hide-scrollbars", "--force-device-scale-factor=2",
                "--window-size=1200,630", "--virtual-time-budget=8000", "--allow-file-access-from-files",
                f"--screenshot={PNG}", "file://" + os.path.join(HERE, "og-card.html")],
               check=True, capture_output=True)
subprocess.run(["sips", "-s", "format", "jpeg", "-s", "formatOptions", "74", PNG, "--out", os.path.abspath(OUT)],
               check=True, capture_output=True)
print(os.path.abspath(OUT), os.path.getsize(OUT) // 1024, "KB")
