#!/usr/bin/env bash
# Rebuild the tap HAT end to end: place -> autoroute -> import -> DRC -> renders.
# Needs: KiCad 10 (in ~/Applications/KiCad), Java 25+, Freerouting jar.
set -euo pipefail
cd "$(dirname "$0")"

KAPP="${KAPP:-$HOME/Applications/KiCad/KiCad.app/Contents}"
KPY="$KAPP/Frameworks/Python.framework/Versions/3.9/bin/python3"
KC="$KAPP/MacOS/kicad-cli"
JAVA="${JAVA:-/opt/homebrew/opt/openjdk/bin/java}"
FR="${FR:-$HOME/Applications/freerouting/freerouting-2.5.0.jar}"

python3 design.py
rm -f tap-hat.kicad_pro tap-hat.kicad_prl   # regenerated from build_board.py settings
"$KPY" build_board.py place 2>&1 | grep -v stdpbase
# Freerouting isn't deterministic: retry until DRC, isolation and silkscreen checks all pass.
ok=0
for attempt in 1 2 3 4 5 6 7 8; do
  echo "routing attempt $attempt"
  "$JAVA" -Djava.awt.headless=true -jar "$FR" -de tap-hat.dsn -do tap-hat.ses -mp 150 --gui.enabled=false 2>&1 \
    | grep -E "Auto-routing stage completed|ERROR" || true
  if ! "$KPY" build_board.py import 2>&1 | grep -v stdpbase; then
    # KiCad's SWIG bindings occasionally crash mid-import; start this attempt over
    echo "import crashed, retrying"
    "$KPY" build_board.py place 2>&1 | grep -v stdpbase >/dev/null
    continue
  fi
  "$KC" pcb drc --format json --severity-all -o drc.json tap-hat.kicad_pcb >/dev/null 2>&1 || true
  if python3 drc_summary.py drc.json && "$KPY" check_smd_clearance.py 2>&1 | grep -v stdpbase && "$KPY" check_isolation.py 2>&1 | grep -v stdpbase; then
    "$KPY" check_silk.py 2>&1 | grep -v stdpbase
    if "$KPY" check_isolation.py >/dev/null 2>&1 && "$KPY" check_silk.py >/dev/null 2>&1; then ok=1; break; fi
  fi
  "$KPY" build_board.py place 2>&1 | grep -v stdpbase >/dev/null   # fresh unrouted board for the next try
done
[ "$ok" = 1 ] || { echo "BUILD FAILED: no clean route after 8 attempts"; exit 1; }
mkdir -p renders
"$KC" pcb render --side top --width 1300 --height 1400 --background opaque --quality basic -o renders/top.png tap-hat.kicad_pcb >/dev/null
"$KC" pcb render --side bottom --width 1300 --height 1400 --background opaque --quality basic -o renders/bottom.png tap-hat.kicad_pcb >/dev/null
echo "renders in renders/"

# ---- fabrication outputs (JLCPCB-style: Gerbers + Excellon drill in one zip) ----
rm -rf fab && mkdir -p fab/gerbers
"$KC" pcb export gerbers --layers F.Cu,B.Cu,F.Mask,B.Mask,F.Silkscreen,B.Silkscreen,Edge.Cuts \
  --subtract-soldermask --no-x2 -o fab/gerbers/ tap-hat.kicad_pcb >/dev/null
"$KC" pcb export drill --format excellon --excellon-separate-th --generate-map --map-format pdf \
  -o fab/gerbers/ tap-hat.kicad_pcb >/dev/null
(cd fab/gerbers && zip -q -r ../tap-hat-gerbers.zip .)
"$KC" pcb export pdf --layers F.Fab,F.Silkscreen,Edge.Cuts,F.Courtyard --mode-single -o fab/assembly-top.pdf tap-hat.kicad_pcb >/dev/null 2>&1 || true
echo "fab outputs:"; ls fab fab/gerbers
