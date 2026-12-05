#!/usr/bin/env python3
"""A netplay session between two headless Mesens, at the console's frame
rate, each driven by a Lua script of the game's own.

    mesen_pair.py ROM SCRIPT.lua [--frames N] [--out DIR] [--unpaced]
                  [--timeout SECONDS] [--bridge-arg ARG ...]

One bridge (host/mesen/nesp32_bridge.py, from `make host`) is the nesp32
of both, on a free TCP port, with its PEER on a free UDP port
(--peer-port), so a Mesen already playing on this computer with its own
bridge on 6502 is left alone. Side 0 is to host by address and side 1 to
join: both nesp32s are this computer, so the address a JOIN screen fills
in is the host's already. Nothing reaches the rendezvous unless the
script picks HOST GAME's room.

Each Mesen's frames are paced to the NES's 60.0988 a second in real time
(--unpaced: as fast as Mesen goes). The network between the two runs in
real time whatever the emulator does, so a session's start, its line's
rate and its delay are only as on hardware when paced; a long soak with
random buttons is tools/mesen_soak.py's.

SCRIPT.lua runs in both, after a header that gives it:

    SIDE        0 or 1
    OUT         its side's folder in --out (side0/, side1/), to write in
    L           the ROM's net_* and nesp_* labels, from the ROM's .dbg
    peek(a)     a byte: the console's RAM below $0800, else the CPU's map
    frame       the frame, from 1 at power-on (the header's endFrame
                callback counts it before the script's)
    pad         the buttons held on controller 1 from the next input poll:
                a table such as {start = true}; the script sets it
    shot(name)  a screenshot to OUT/name
    stop(code)  the end of this side (also at --frames)

apps/rcproam2/probes/session.lua is one: the menu, the initials screen,
a race and the shop, with what each frame's session did. Each side's
Mesen output is in side0/mesen.out, the bridge's log in bridge.log.

    tools/mesen_pair.py apps/rcproam2/build/rcproam2_net.nes \\
        apps/rcproam2/probes/session.lua --frames 6000 --out build/pair

MESEN is the Mesen program (default: the one in /Applications).
"""

import argparse
import os
import re
import socket
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import mesen_run  # noqa: E402

FRAME_RATE = 60.0988                    # an NTSC NES's frames a second
LABEL = re.compile(r"^(net|nesp)_\w+$")


def labels(dbg):
    """The ROM's net_* and nesp_* labels from ld65's debug file."""
    found = {}
    with open(dbg) as handle:
        for line in handle:
            if not line.startswith("sym\t"):
                continue
            fields = dict(field.split("=", 1) for field in line[4:].strip().split(",")
                          if "=" in field)
            name = fields.get("name", "").strip('"')
            if LABEL.match(name) and "val" in fields and name not in found:
                found[name] = int(fields["val"], 16)
    return found


def free_udp_port():
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def header(side, port, out, frames, found, paced):
    table = ",\n  ".join("%s = 0x%04X" % (name, value) for name, value in sorted(found.items()))
    return mesen_run.lua_bridge(port) + """
SIDE = %d
OUT = %s
L = {
  %s
}
frame = 0
pad = {}
local LAST = %d
local PACED = %s
local FRAME_RATE = %r
local CPU = emu.memType.nesMemory or emu.memType.cpu
local RAM = emu.memType.nesInternalRam
function peek(a)
  if a < 0x800 then return emu.read(a, RAM) end
  return emu.read(a, CPU)
end
function shot(name)
  local f = assert(io.open(OUT .. "/" .. name, "wb"))
  f:write(emu.takeScreenshot())
  f:close()
end
local stopping = {}
function at_stop(fn) stopping[#stopping + 1] = fn end
function stop(code)
  for _, fn in ipairs(stopping) do pcall(fn) end
  emu.stop(code or 0)
end
local socket = require("socket.core")
local t0 = socket.gettime()
emu.addEventCallback(function()
  if next(pad) ~= nil then emu.setInput(pad, 0) end
end, emu.eventType.inputPolled)
emu.addEventCallback(function()
  frame = frame + 1
  if PACED then
    local due = t0 + frame / FRAME_RATE
    local now = socket.gettime()
    if due > now then socket.sleep(due - now) end
  end
  if frame >= LAST then stop(0) end
end, emu.eventType.endFrame)
-- The game's script:
""" % (side, mesen_run.lua_str(out), table, frames, "true" if paced else "false", FRAME_RATE)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("rom")
    ap.add_argument("script")
    ap.add_argument("--frames", type=int, default=3600, help="from power-on (3600: a minute)")
    ap.add_argument("--out", default="build/mesen-pair")
    ap.add_argument("--unpaced", action="store_true")
    ap.add_argument("--timeout", type=float)
    ap.add_argument("--bridge-arg", action="append", default=[])
    args = ap.parse_args()

    rom = os.path.abspath(args.rom)
    dbg = os.path.splitext(rom)[0] + ".dbg"
    found = labels(dbg) if os.path.exists(dbg) else {}
    if not found:
        print("no net_ or nesp_ labels: no %s" % dbg, file=sys.stderr)
    with open(args.script) as handle:
        body = handle.read()
    out = os.path.abspath(args.out)
    os.makedirs(out, exist_ok=True)
    timeout = args.timeout or (args.frames / FRAME_RATE * 1.5 + 120)

    port = mesen_run.free_port()
    more = list(args.bridge_arg)
    if "--peer-port" not in more:
        more += ["--peer-port", str(free_udp_port())]
    bridge = mesen_run.start_bridge(port, out, None, more)
    procs, logs = [], []
    began = time.time()
    try:
        for side in (0, 1):
            folder = os.path.join(out, "side%d" % side)
            os.makedirs(folder, exist_ok=True)
            script = os.path.join(folder, "run.lua")
            with open(script, "w") as handle:
                handle.write(header(side, port, folder, args.frames, found, not args.unpaced))
                handle.write(body)
            log = open(os.path.join(folder, "mesen.out"), "w")
            logs.append(log)
            procs.append(subprocess.Popen(
                [mesen_run.MESEN, "--testrunner", "--timeout=%d" % (timeout + 10), rom, script],
                stdout=log, stderr=subprocess.STDOUT))
        for proc in procs:
            proc.wait(timeout=timeout)
    except subprocess.TimeoutExpired:
        print("Mesen ran past %g s" % timeout, file=sys.stderr)
    finally:
        for proc in procs:
            if proc.poll() is None:
                proc.kill()
        for log in logs:
            log.close()
        bridge.terminate()
        bridge.wait()
    codes = [proc.returncode for proc in procs]
    print("%d frames in %d s; Mesen stopped with %s; in %s"
          % (args.frames, time.time() - began, codes, out))
    sys.exit(0 if codes == [0, 0] else 1)


if __name__ == "__main__":
    main()
