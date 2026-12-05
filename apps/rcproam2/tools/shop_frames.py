#!/usr/bin/env python3
"""What probes/shop.lua kept of the upgrades' shop: the frames that jump,
and how late each frame's picture is turned on.

    shop_frames.py DIR

DIR has the probe's s-FRAME.png and shop.txt. For each screenshot that
differs from the one before: how many pixels, in which rows, and whether
the whole picture moved (rows from the top to the foot: a jump; a
panel's drawing is a part of it). Then, from shop.txt, where $2001 turned
the picture on ($18), counted in dots from line 241, against the
pre-render line's copy of the vertical scroll (dot 280): the latest, and
the frames at or past it, which jump unless the PPU's address is the
whole place already (README.md, the shop, NET_SHOP_V). And from the NMI to
the first $2006 of a picture's part ($10-$1F, $A09B): what comes before it.

The original's and a session's are compared by running each and this on
each (two Mesens in a session, the same script, for the netplay ROM).
Only the standard library: tools/png_diff.py at the top reads the PNGs.
"""

import glob
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "..", "tools"))
from png_diff import load  # noqa: E402

DOTS = 341
COPY = (261 - 241) * DOTS + 280         # the pre-render line's dot 280
WHOLE = 200                             # rows changed: the picture moved


def dots(line, dot):
    """Dots from the start of line 241; the pre-render line is 261."""
    return ((261 if line == -1 else line) - 241) * DOTS + dot


def pictures(folder):
    files = sorted(glob.glob(os.path.join(folder, "s-*.png")))
    prev = None
    jumps = 0
    for path in files:
        width, height, rows = load(path)
        if prev is not None:
            changed = [y for y in range(height) if rows[y] != prev[y]]
            if changed:
                pixels = sum(1 for y in changed for x in range(width) if rows[y][x] != prev[y][x])
                whole = len(changed) >= WHOLE
                jumps += whole
                print("%s %6d pixels, rows %d-%d%s" % (os.path.basename(path), pixels,
                                                       changed[0], changed[-1],
                                                       "  the whole picture" if whole else ""))
        prev = rows
    print("%d frames, %d with the whole picture changed (%d rows or more)"
          % (len(files), jumps, WHOLE))


def timing(path):
    frames, cur = [], None
    for text in open(path):
        m = re.match(r"F (\d+)", text)
        if m:
            cur = {"f": int(m.group(1))}
            frames.append(cur)
            continue
        m = re.match(r"\s+(\w+)(?:=([0-9A-F]{2}))? @(-?\d+),(\d+)", text)
        if not m or cur is None:
            continue
        name, value, line, dot = m.group(1), m.group(2), int(m.group(3)), int(m.group(4))
        if 0 <= line < 241 and name != "NMI":
            continue                    # the split's, in the picture
        at = dots(line, dot)
        if name == "NMI":
            cur.setdefault("nmi", at)
        elif name == "2001" and value == "18":
            cur.setdefault("on", at)
        elif name == "2006" and 0x10 <= int(value, 16) <= 0x1F:
            cur.setdefault("part", at)
    on = [f for f in frames if "on" in f and "nmi" in f]
    if not on:
        print("no picture turned on in shop.txt")
        return
    parts = [f["part"] - f["nmi"] for f in on if "part" in f]
    if parts:
        print("NMI to a part's first $2006: %d to %d cycles, in %d frames"
              % (min(parts) // 3, max(parts) // 3, len(parts)))
    latest = max(on, key=lambda f: f["on"])
    print("the picture on at the latest in frame %d, %+d dots from the copy"
          % (latest["f"], latest["on"] - COPY))
    late = [f["f"] for f in on if f["on"] >= COPY]
    print("on at or past the copy in %d of %d frames%s" % (len(late), len(on),
                                                            ": %s" % late[:24] if late else ""))


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__.strip().splitlines()[2].strip())
    folder = sys.argv[1]
    pictures(folder)
    shop = os.path.join(folder, "shop.txt")
    if os.path.exists(shop):
        timing(shop)


if __name__ == "__main__":
    main()
