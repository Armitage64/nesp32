#!/usr/bin/env python3
"""Where the race's split comes, frame by frame, in a session on the
simulated consoles: the line of the picture at which player 1's console
puts the playfield's screen in ($5105 = NT_A), against the line it is
meant for (sprite 0's, $0200, and NET_SPLIT_BELOW), and whether that
frame's NMI took a part of the digest (net/digest.inc).

    split_lines.py NET_ROM NET_DBG [--race 1] [--frames 1200]

Printed: the split's lateness in lines, as a count of frames for each,
for the NMIs with a digest's part and those without; and the latest.
A split some lines late shows the status bar's screen (black below its 8
lines) over the playfield's top: a black bar that grows and shrinks.
"""

import argparse
import collections
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import bench  # noqa: E402  (and the tests' and nesp32's paths)
from console import LINE_CYCLES, VBLANK_CYCLES, Console  # noqa: E402

MMC5_NT = 0x5105
NT_A = 0x00
SPRITE0_Y = 0x0200
SPLIT_BELOW = 2


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("rom")
    parser.add_argument("dbg")
    parser.add_argument("--race", type=int, default=1)
    parser.add_argument("--frames", type=int, default=1200)
    args = parser.parse_args()

    from netplay import Table
    from test_lockstep import to_race

    table = Table(lambda **kwargs: Console(args.rom, args.dbg, **kwargs))
    table.start()
    for _ in range(600):
        if all(c.ram[bench.NMI_MODE_NUMBER] == bench.INITIALS_MODE for c in table.consoles):
            break
        table.run(1)
    for console in table.consoles:
        console.ram[0x0750] = args.race - 1
    table.run(30)
    to_race(table)
    for _ in range(bench.START_FRAMES):
        if all(bench.under_way(c) for c in table.consoles):
            break
        table.run(1)
    table.run(bench.SETTLE)

    nes = table.consoles[0]
    first, count = nes.labels.get("CHECK_FIRST", 0), nes.labels.get("NET_DIGEST_PARTS", 0)
    splits = {}                 # frame: (line, meant)
    write = nes.write_mmc5

    def written(address, value):
        if address == MMC5_NT and value == NT_A and nes.ram[bench.NMI_MODE_NUMBER] == 0:
            frame = len(nes.frames)
            if frame not in splits:
                line = (nes.now - nes.frame.start - VBLANK_CYCLES) / LINE_CYCLES - 1
                splits[frame] = (line, nes.ram[SPRITE0_Y] + SPLIT_BELOW)
        write(address, value)
    nes.write_mmc5 = written

    parts = set()               # frames whose NMI took a digest's part
    catches = set()             # frames whose NMI caught up (net_decide_catch)
    hooks = nes.hooks
    hooks[nes.labels["net_decide_catch"]] = (None, lambda console: catches.add(len(console.frames)))
    if "net_digest_for" in nes.labels:          # not in builds before the digest in parts
        hooks[nes.labels["net_digest_for"]] = (None, lambda console: (
            parts.add(len(console.frames)) if (console.mpu.a - first) & 0xFF < count else None))

    for pads in bench.driving(args.frames):
        table.run(1, pads)

    late = {True: collections.Counter(), False: collections.Counter()}
    worst = (0, None)
    for frame, (line, meant) in splits.items():
        lines = int(round(line - meant))
        late[frame in parts][max(lines, 0)] += 1
        if lines > worst[0]:
            worst = (lines, frame)
    for part in (True, False):
        print("%s: %d frames; lines late: %s" % (
            "with a digest's part" if part else "without", sum(late[part].values()),
            " ".join("%d:%d" % pair for pair in sorted(late[part].items()))))
    print("latest: %d lines, frame %s" % worst)
    # And when the picture was turned on, past the vblank's end, in lines.
    on = collections.Counter()
    for frame in nes.frames[-args.frames:]:
        if frame.turned_on is not None:
            on[int((frame.turned_on - VBLANK_CYCLES) // LINE_CYCLES)] += 1
    print("the picture on at line (frames): %s" % " ".join("%d:%d" % pair for pair in sorted(on.items())))
    for frame, (line, meant) in sorted(splits.items()):
        if line - meant > 3:
            before = nes.frames[frame - 1] if frame >= 1 else None
            print("  frame %d: split %.0f lines late (line %.0f, meant %d); catch-up %s; "
                  "the frame before %s" % (
                      frame, line - meant, line, meant, frame in catches,
                      "had no NMI" if before is not None and before.lag else "had its NMI"))


if __name__ == "__main__":
    main()
