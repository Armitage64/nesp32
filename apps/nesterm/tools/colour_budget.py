#!/usr/bin/env python3
"""What colour proper would need of the console's tiles, screen by screen,
for PETSCII as a BBS sent it (the bridge's term-in.bin).

    tools/colour_budget.py CAPTURE... [--nesp32 DIR]

Each capture is replayed through the firmware's own terminal (the host
library, built by `make host` at the top of nesp32), telnet's commands
taken out, and the screen is measured just before each CLR and at the
end. For each screen, by 8 by 8 tile of the text (a tile's pixels, each
the C64 colour of the character that lights it, or the background), and
by 16 by 16 square (the attributes'):

- squares: blank, of one colour, of two or more; the colours on the
  screen, and how many sets of colours its many-coloured squares have;
- the tiles each pattern table would need, the top table holding the
  text's first SPLIT rows and the bottom one the rest, for the split
  after row 10 (as now) to 14:
  - full: every tile that is not blank its own 2-bit tile, those alike
    held once (tile 0 is the blank);
  - hybrid: a square of one colour drawn as now, two of its tiles' pictures
    in one tile's two planes (half a tile each, none shared), and the
    tiles of the many-coloured squares full, those alike held once;
  - by index: full, but tiles alike by what the PPU holds, each pixel its
    colour's index in its square's palette (palettes(), below; a colour
    its palette lacks taking the palette's index 1), so that the same
    letters in two colours, each its palette's index 1, are one tile.

A pattern table has 253 tiles for the text (256, less the blank and the
two marks; the bottom table's sprites take two more, 251).

And the palettes: four of three colours, chosen greedily, each in turn the
three colours that show the most pixels in their own colour, a square
taking the palette that shows most of its pixels so (palettes()); the
share of the screen's lit pixels in their own colour then, against the
one colour a square of the version before.

    tools/colour_budget.py --dense    a screen of text, every line a colour
                                      (PLAN.md's words, at random)
"""

import argparse
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
COLUMNS, ROWS = 40, 25
TOP = 2                             # ring rows above the text
BUDGET = {0: 253, 1: 251}           # tiles for the text, by table
SPLITS = range(10, 15)
IAC, SB, SE = 255, 250, 240
CLR = 0x93


def untelnet(data):
    """The data a telnet stream carries, its commands taken out."""
    out = bytearray()
    at = 0
    while at < len(data):
        byte = data[at]
        if byte != IAC:
            out.append(byte)
            at += 1
            continue
        verb = data[at + 1] if at + 1 < len(data) else None
        if verb == IAC:
            out.append(IAC)
            at += 2
        elif verb == SB:
            end = data.find(bytes([IAC, SE]), at + 2)
            at = len(data) if end < 0 else end + 2
        elif verb is not None and verb >= 251:
            at += 3
        else:
            at += 2
    return bytes(out)


def screens(stick, console_class, data):
    """The screens the data shows: (cells, colours, lower) before each CLR,
    and the last."""
    console = console_class(stick, room=64, work=50)
    out = []

    def take():
        console.settle(most=20000)
        cells, _, _, lower, _ = stick.term_screen()
        if any(cell not in (0x20, 0x60) for line in cells for cell in line):
            out.append((cells, stick.term_colours(), lower))

    start = 0
    for at, byte in enumerate(data):
        if byte != CLR:
            continue
        feed(stick, console, data[start:at])
        take()
        start = at
    feed(stick, console, data[start:])
    take()
    return out


def feed(stick, console, data):
    while data:
        taken = stick.term_feed(data)
        data = data[taken:]
        console.settle(most=20000)


def pixels(fonts, cells, colours, lower):
    """The text's 200 lines of 240 pixels: each the colour of the character
    lighting it, or None."""
    glyphs = fonts[1 if lower else 0]
    lines = []
    for row in range(ROWS):
        for y in range(8):
            line = []
            for column in range(COLUMNS):
                cell = cells[row][column]
                bits = glyphs.get(cell & 0x7F, [0] * 8)[y]
                if cell & 0x80:
                    bits ^= 0xFC
                for x in range(6):
                    line.append(colours[row][column] if bits & (0x80 >> x) else None)
            lines.append(line)
    return lines


def indices(palette_list, square):
    """A square's palette (the one showing most of its pixels in their own
    colour) and each colour's index in it: {colour: 1 to 3}."""
    best, shown = 0, -1
    for at, palette in enumerate(palette_list):
        right = sum(n for c, n in square.items() if c in palette)
        if right > shown:
            best, shown = at, right
    order = sorted(palette_list[best]) if palette_list else []
    return {colour: (order.index(colour) + 1 if colour in order else 1) for colour in square}


def palettes(squares_pixels, count=4):
    """Greedy: count palettes of three colours, each the three that add the
    most pixels shown in their own colour. squares_pixels: for each square,
    {colour: pixels}. Returns (palettes, pixels shown right, pixels lit)."""
    from itertools import combinations

    colours = sorted(set().union(*[set(square) for square in squares_pixels]))
    candidates = [frozenset(three) for three in combinations(colours, min(3, len(colours)))]
    chosen = []
    best_for = [0] * len(squares_pixels)        # each square's pixels right so far
    for _ in range(count):
        best, gain = None, 0
        for candidate in candidates:
            more = sum(max(0, sum(n for c, n in square.items() if c in candidate) - best_for[at])
                       for at, square in enumerate(squares_pixels))
            if more > gain:
                best, gain = candidate, more
        if best is None:
            break
        chosen.append(best)
        for at, square in enumerate(squares_pixels):
            best_for[at] = max(best_for[at], sum(n for c, n in square.items() if c in best))
    lit = sum(sum(square.values()) for square in squares_pixels)
    return chosen, sum(best_for), lit


def measure(lit):
    """The screen's tiles and squares, as the module's docstring says."""
    tiles = {}                      # (row, tile column): its 64 pixels
    for row in range(ROWS):
        for column in range(30):
            tiles[row, column] = tuple(lit[8 * row + y][8 * column + x]
                                       for y in range(8) for x in range(8))
    squares = {}                    # (down, across): the colours of its pixels
    counts = {}                     # and how many of each
    for (row, column), tile in tiles.items():
        key = ((row + TOP) // 2, (column + 1) // 2)
        squares.setdefault(key, set()).update(colour for colour in tile if colour is not None)
        for colour in tile:
            if colour is not None:
                counts.setdefault(key, {})
                counts[key][colour] = counts[key].get(colour, 0) + 1
    kinds = {"blank": 0, "one": 0, "many": 0}
    for colours in squares.values():
        kinds["blank" if not colours else "one" if len(colours) == 1 else "many"] += 1
    sets = {frozenset(colours) for colours in squares.values() if len(colours) > 1}
    on_screen = set().union(*squares.values())
    need = {}
    for split in SPLITS:
        for table, rows in ((0, range(0, split)), (1, range(split, ROWS))):
            full, many, packed = set(), set(), 0
            for row in rows:
                for column in range(30):
                    tile = tiles[row, column]
                    if all(colour is None for colour in tile):
                        continue
                    full.add(tile)
                    if len(squares[(row + TOP) // 2, (column + 1) // 2]) > 1:
                        many.add(tile)
                    else:
                        packed += 1
            need[split, table] = (len(full), len(many) + (packed + 1) // 2)
    square_pixels = [counts[key] for key in counts]
    chosen, right, lit_count = palettes(square_pixels)
    index_of = {key: indices(chosen, counts[key]) for key in counts}
    for split in SPLITS:
        for table, rows in ((0, range(0, split)), (1, range(split, ROWS))):
            held = set()
            for row in rows:
                for column in range(30):
                    tile = tiles[row, column]
                    if all(colour is None for colour in tile):
                        continue
                    key = ((row + TOP) // 2, (column + 1) // 2)
                    held.add(tuple(0 if colour is None else index_of[key][colour]
                                   for colour in tile))
            need[split, table] = need[split, table] + (len(held),)
    one = sum(max(square.values()) for square in square_pixels)     # a colour a square, at best
    share = (100 * right // lit_count, 100 * one // lit_count) if lit_count else (100, 100)
    return kinds, len(on_screen), len(sets), need, share


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("captures", nargs="*")
    parser.add_argument("--dense", action="store_true",
                        help="a screen of text, each line its colour, made up")
    parser.add_argument("--nesp32", default=os.path.join(HERE, "..", "..", ".."))
    args = parser.parse_args()
    root = os.path.abspath(args.nesp32)
    sys.path[:0] = [os.path.join(root, "tests"), os.path.join(root, "host"),
                    os.path.join(root, "build"), HERE]
    import font
    import nesp_proto as p
    from nesp import Stick
    from test_term import Console

    fonts = font.load_all()
    print("tables' tiles for the text: top %d, bottom %d" % (BUDGET[0], BUDGET[1]))
    print("screen  squares blank/one/many  colours  sets  right%  "
          + "  ".join("split %d: full / hybrid / by index" % split for split in SPLITS))
    number = 0
    streams = [untelnet(open(path, "rb").read()) for path in args.captures]
    if args.dense:
        import random
        rng = random.Random(1)
        colour_codes = [0x05, 0x1C, 0x1E, 0x1F, 0x81, 0x9E, 0x9F, 0x9C]
        # Real English, for how often its letters fall alike: the plan's own.
        with open(os.path.join(HERE, "..", "PLAN.md")) as handle:
            words = [word.encode() for word in handle.read().split() if word.isalpha()]
        stream = bytes([CLR, 0x0E])
        for line in range(ROWS - 1):
            text = b""
            while len(text) < COLUMNS - 1:
                text += rng.choice(words).lower() + b" "
            stream += bytes([colour_codes[line % len(colour_codes)]]) + text[:COLUMNS - 1] + b"\r"
        streams.append(stream)
    for data in streams:
        stick = Stick()
        stick.term_demo(0)
        stick.term_settings_first(False)
        stick.term_emulation(0)
        assert stick.hello(services=[p.NESP_SVC_TERM]).ok
        for cells, colours, lower in screens(stick, Console, data):
            number += 1
            kinds, colour_count, set_count, need, share = measure(
                pixels(fonts, cells, colours, lower))
            columns = []
            for split in SPLITS:
                (top_full, top_hybrid, top_index), (bottom_full, bottom_hybrid, bottom_index) = \
                    need[split, 0], need[split, 1]

                def mark(count, table):
                    return "%d%s" % (count, "!" if count > BUDGET[table] else "")
                columns.append("%s+%s / %s+%s / %s+%s" % (
                    mark(top_full, 0), mark(bottom_full, 1), mark(top_hybrid, 0),
                    mark(bottom_hybrid, 1), mark(top_index, 0), mark(bottom_index, 1)))
            print("%4d    %3d/%3d/%3d          %2d      %3d   %3d/%3d %s" % (
                number, kinds["blank"], kinds["one"], kinds["many"], colour_count, set_count,
                share[0], share[1],
                "  ".join("%-31s" % column for column in columns)))
            text = ["".join(chr(c & 0x7F) if 0x20 <= (c & 0x7F) < 0x40 or 1 <= (c & 0x7F) <= 26
                            else "." for c in line) for line in cells]
            print("        " + " | ".join(line.strip()[:20] for line in text if line.strip())[:110])
    print("(! over the table's tiles)")


if __name__ == "__main__":
    main()
