#!/usr/bin/env bash
# Build the module kit build guide:  build-guide.html
#   ./make_guide.sh            use board.json as is
#   ./make_guide.sh --dump     first re-dump board.json from ../module-kit.kicad_pcb
# The renderer and board dump are the tap HAT guide's (../../tap-hat/guide), so the guides draw boards the same way.
set -euo pipefail
cd "$(dirname "$0")"
KPY="${KPY:-$HOME/Applications/KiCad/KiCad.app/Contents/Frameworks/Python.framework/Versions/3.9/bin/python3}"
if [ "${1:-}" = "--dump" ]; then
  tmp="$(mktemp -d)"
  "$KPY" ../../tap-hat/guide/dump_board.py ../module-kit.kicad_pcb "$tmp/full.json" 2>&1 | grep -v stdpbase | tail -1
  python3 ../../tap-hat/guide/minify_board.py "$tmp/full.json" board.json
  rm -rf "$tmp"
fi
python3 - <<'PY'
t = open("build-guide.template.html").read()
assert t.count("__BOARD__") == 1
open("build-guide.html", "w").write(t.replace("__BOARD__", open("board.json").read()))
print("build-guide.html written")
PY
