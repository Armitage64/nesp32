#!/bin/sh
# Runs a probe of R.C. Pro-Am II in Mesen, with no window.
#
#   probes/run.sh profile|ram|shop|attrs|chr|split|ppuread|chunks [RACE] [FROM TO]
#
# from apps/rcproam2, with baserom.nes there. RACE is $0750's value (0-39,
# default 0). Output in build/probe-NAME-RACE/. MESEN is the Mesen program
# (default: the one in /Applications). ROM is the ROM to run (default
# baserom.nes, the original; attrs runs on the netplay ROM too).
set -e
cd "$(dirname "$0")/.."
name=$1
race=${2:-0}
[ -f "probes/$name.lua" ] || { echo "usage: probes/run.sh profile|ram|shop|attrs|chr|split|ppuread|chunks [RACE] [FROM TO]"; exit 1; }
rom=${ROM:-baserom.nes}
[ -f "$rom" ] || { echo "no $rom"; exit 1; }
out="build/probe-$name-$race${ROM:+-$(basename "$rom" .nes)}"
mkdir -p "$out"
cat probes/common.lua "probes/$name.lua" > "$out/run.lua"
[ -n "$3" ] && export PROBE_FROM=$3
[ -n "$4" ] && export PROBE_TO=$4
PROBE_OUT=$(cd "$out" && pwd) PROBE_RACE=$race \
  "${MESEN:-/Applications/Mesen.app/Contents/MacOS/Mesen}" --testrunner --timeout=600 \
  "$(pwd)/$rom" "$out/run.lua"
ls "$out"
