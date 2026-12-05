#!/bin/bash
# A test fleet on this Mac: several simulated controllers, each with its own id and name, each
# advertised over Bonjour as _lawnbreak._tcp so the app finds them like real modules.
#   tools/sim-fleet.sh          start (Ctrl-C stops them all)
set -e
cd "$(dirname "$0")/../firmware"
make -s sim
BIN=./build/rbmod-sim
SIMS=(
  "8101|sim-smith|Smith residence"
  "8102|sim-oak214|214 Oak St"
  "8103|sim-hoa-n|Hillcrest HOA north"
  "8104|sim-hoa-s|Hillcrest HOA south"
  "8105|sim-cabin|The cabin"
)
pids=()
trap 'kill ${pids[@]} 2>/dev/null; exit 0' INT TERM EXIT
for s in "${SIMS[@]}"; do
  IFS='|' read -r port id name <<<"$s"
  $BIN "$port" "$id" "$name" >/dev/null 2>&1 & pids+=($!)
  dns-sd -R "Lawnbreak on $name" _lawnbreak._tcp local "$port" "id=$id" >/dev/null 2>&1 & pids+=($!)
  echo "  $name  http://localhost:$port  ($id)"
done
echo "${#SIMS[@]} simulated controllers running. Ctrl-C to stop."
wait
