#!/usr/bin/env python3
"""When the race turns its picture on, frame by frame, on the simulated
consoles: the line of the frame at which the race's NMI writes PPUMASK
with the picture shown, past the vblank's end (before it, the top of the
picture is black: the black bar above the status bar). The original and
the netplay ROM, each in the same race from its own title, no session.

    picture_on.py ROM DBG NET_ROM NET_DBG [--race 1] [--frames 1500]

Printed for each ROM: the frames by the line the picture came on at.
"""

import argparse
import collections
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import bench  # noqa: E402  (and the tests' and nesp32's paths)
import same_race  # noqa: E402
from console import LINE_CYCLES, VBLANK_CYCLES, Console  # noqa: E402

PPUMASK = 0x2001
SHOWN = 0x18


def lines(rom, dbg, race, frames, net):
    nes = Console(rom, dbg)
    if net:
        same_race.to_race(nes, race)
    else:
        from drive import POKE_AT, title_script
        for frame, pads in enumerate(title_script(2), 1):
            if frame == POKE_AT:
                nes.ram[0x0750] = race
            nes.run(1, pads=pads)
            if frame > POKE_AT and nes.ram[0x0755] == 0:
                break
    nes.run(bench.SETTLE)
    seen = {}
    write = nes.write_io

    def written(address, value):
        if address & 0x2007 == PPUMASK and value & SHOWN and nes.ram[0x0755] == 0:
            frame = len(nes.frames)
            if frame not in seen:
                seen[frame] = (nes.now - nes.frame.start - VBLANK_CYCLES) / LINE_CYCLES
        write(address, value)
    nes.write_io = written
    for pads in bench.driving(frames):
        nes.run(1, pads=pads)
    return collections.Counter(int(line) for line in seen.values())


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("rom")
    parser.add_argument("dbg")
    parser.add_argument("net_rom")
    parser.add_argument("net_dbg")
    parser.add_argument("--race", type=int, default=1)
    parser.add_argument("--frames", type=int, default=1500)
    args = parser.parse_args()
    for name, rom, dbg, net in (("original", args.rom, args.dbg, False),
                                ("netplay", args.net_rom, args.net_dbg, True)):
        counts = lines(rom, dbg, args.race - 1, args.frames, net)
        print("%s: the picture on at line (frames): %s" % (
            name, " ".join("%d:%d" % pair for pair in sorted(counts.items()))), flush=True)


if __name__ == "__main__":
    main()
