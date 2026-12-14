#!/bin/sh
# The fast sprite pass against the game's, in sessions between two Mesens
# (tools/mesen_pair.py, probes/session.lua) with both ships powered up:
# stages 1 and 3, the netplay ROM and the _slow one, four sessions at once.
#
#   probes/run.sh is for one Mesen; this is from apps/lifeforce, after make.
#   FRAMES (default 6500) each. Output in build/pairs/; probes/pair.py's
#   summary of each at the end.
set -e
cd "$(dirname "$0")/.."
top=$(cd ../.. && pwd)
frames=${FRAMES:-6500}
for rom in net net_slow; do
  for stage in 0 2; do
    SESSION_POWER=1 SESSION_STAGE=$stage python3 "$top/tools/mesen_pair.py" \
      "build/lifeforce_$rom.nes" probes/session.lua --frames "$frames" \
      --out "build/pairs/$rom-st$stage" > "build/pairs-$rom-st$stage.log" 2>&1 &
  done
done
wait
for rom in net net_slow; do
  for stage in 0 2; do
    echo "== $rom, stage $((stage + 1))"
    python3 probes/pair.py "build/pairs/$rom-st$stage"
  done
done
