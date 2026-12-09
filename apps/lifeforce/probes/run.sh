#!/bin/sh
# Life Force in Mesen with no window, before there is a netplay ROM.
#
#   probes/run.sh one ROM OUT [STAGE] [FRAMES]   frame.lua on one ROM
#   probes/run.sh stages                         each stage on three builds
#   probes/run.sh passes                         the two sprite passes, each stage
#
# from apps/lifeforce, with baserom.nes there. `stages` builds the original
# and two with the controller read made 2500 and 3100 cycles longer (a
# session's exchange at 14 cycles a bit and at 21), each with a still main
# loop (probes/delayrom.py), plays 6000 frames of each stage for two on
# each, and prints probes/lags.py's table. Output in build/probe/.
# MESEN is the Mesen program (default: the one in /Applications).
set -e
cd "$(dirname "$0")/.."
mesen=${MESEN:-/Applications/Mesen.app/Contents/MacOS/Mesen}

one() {
  rom=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
  mkdir -p "$2"
  out=$(cd "$2" && pwd)
  PROBE_OUT=$out PROBE_STAGE=${3:--1} PROBE_LAST=${4:-6000} \
    "$mesen" --testrunner --timeout=900 "$rom" "$(pwd)/probes/frame.lua" > "$out/mesen.log" 2>&1 || true
}

case $1 in
one) shift; one "$@" ;;
stages)
  d=build/probe
  mkdir -p $d
  python3 probes/delayrom.py baserom.nes $d/orig.nes 0 --noidle
  python3 probes/delayrom.py baserom.nes $d/d2500.nes 2500 --noidle
  python3 probes/delayrom.py baserom.nes $d/d3100.nes 3100 --noidle
  for b in orig d2500 d3100; do
    for st in 0 1 2 3 4 5; do one $d/$b.nes $d/$b-st$st $st 6000 & done
    wait
  done
  python3 probes/lags.py $d orig d2500 d3100 ;;
passes)
  # The game's sprite pass and net/sprites.inc's, each in the netplay ROM
  # with an exchange's cycles burned and no menu (make probe-roms): the
  # same game tick by tick, and the frames that stand still with each.
  d=build/probe
  make -s probe-roms
  for b in net_slow net_fast; do
    for st in 0 1 2 3 4 5; do one $d/$b.nes $d/$b-st$st $st 6000 & done
    wait
  done
  python3 probes/lags.py $d net_slow net_fast ;;
*) echo "usage: probes/run.sh one ROM OUT [STAGE] [FRAMES] | stages | passes"; exit 1 ;;
esac
