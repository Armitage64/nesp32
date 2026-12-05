#!/bin/sh
# Runs a probe of R.C. Pro-Am II in Mesen, with no window.
#
#   probes/run.sh profile|ram|shop [RACE] [FROM TO]
#
# from apps/rcproam2, with baserom.nes there. RACE is $0750's value (0-39,
# default 0). Output in build/probe-NAME-RACE/. MESEN is the Mesen program
# (default: the one in /Applications).
set -e
cd "$(dirname "$0")/.."
name=$1
race=${2:-0}
[ -f "probes/$name.lua" ] || { echo "usage: probes/run.sh profile|ram|shop [RACE] [FROM TO]"; exit 1; }
[ -f baserom.nes ] || { echo "no baserom.nes"; exit 1; }
out="build/probe-$name-$race"
mkdir -p "$out"
cat probes/common.lua "probes/$name.lua" > "$out/run.lua"
[ -n "$3" ] && export PROBE_FROM=$3
[ -n "$4" ] && export PROBE_TO=$4
PROBE_OUT=$(cd "$out" && pwd) PROBE_RACE=$race \
  "${MESEN:-/Applications/Mesen.app/Contents/MacOS/Mesen}" --testrunner --timeout=600 \
  "$(pwd)/baserom.nes" "$out/run.lua"
ls "$out"
