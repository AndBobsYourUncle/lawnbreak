#!/usr/bin/env bash
# How the app's footnotes and captions break at common iPhone widths (375 SE/mini, 393/402, 430/440 Max), in
# the real font, at the default text size (13 pt) and a step larger (15 pt). FLAG: a one-line caption that wraps, or a paragraph ending on a short last line.
# Rewrite flagged strings (shorter is better) until they're clean at 393-440; 375 is a bonus.
set -euo pipefail
cd "$(dirname "$0")"
out=$(mktemp -d)
python3 extract.py ../../ios/Lawnbreak > /dev/null && mv strings.json "$out/"
DEVELOPER_DIR=${DEVELOPER_DIR:-/Applications/Xcode.app/Contents/Developer} swiftc -O measure.swift -o "$out/measure" 2>/dev/null
for size in 13 15; do
  echo "== ${size} pt"
  FIT_SIZE=$size "$out/measure" "$out/strings.json" | grep -A1 "${1:-FLAG}" || echo "nothing flagged"
done
