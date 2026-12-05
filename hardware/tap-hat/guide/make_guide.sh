#!/usr/bin/env bash
# Build one version of the tap HAT build guide:  guide/<ver>/build-guide.html
#
#   ./make_guide.sh v2            use guide/v2/board.json as is
#   ./make_guide.sh v2 --dump     first re-dump board.json from the board file
#
# Board file: v2 = ../tap-hat.kicad_pcb.
# The guide's renderer draws the board from board.json, which is pasted into the template at __BOARD__.
set -euo pipefail
cd "$(dirname "$0")"
ver="${1:?usage: make_guide.sh v2 [--dump]}"
KPY="${KPY:-$HOME/Applications/KiCad/KiCad.app/Contents/Frameworks/Python.framework/Versions/3.9/bin/python3}"

if [ "${2:-}" = "--dump" ]; then
  tmp="$(mktemp -d)"
  case "$ver" in
    v2) cp ../tap-hat.kicad_pcb "$tmp/board.kicad_pcb" ;;
    *) echo "no board file known for $ver"; exit 1 ;;
  esac
  "$KPY" dump_board.py "$tmp/board.kicad_pcb" "$tmp/full.json" 2>&1 | grep -v stdpbase | tail -1
  python3 minify_board.py "$tmp/full.json" "$ver/board.json"
  rm -rf "$tmp"
fi

python3 - "$ver" <<'PY'
import sys
v = sys.argv[1]
t = open(f"{v}/build-guide.template.html").read()
assert t.count("__BOARD__") == 1, "template must contain __BOARD__ exactly once"
open(f"{v}/build-guide.html", "w").write(t.replace("__BOARD__", open(f"{v}/board.json").read()))
print(f"{v}/build-guide.html written")
PY
