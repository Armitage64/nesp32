#!/usr/bin/env python3
"""NESterm's fonts, from their text (apps/nesterm/fonts) to the ROM's binary.

    tools/font.py OUT             write the ROM's font, 2 KB, to OUT

A font's text is blocks of 16 characters, each begun by `@ XX`, its first
code in hex, and 8 rows: each character's 6 pixels, '#' lit and '.' not,
and a space between characters.

In the ROM a character is 8 bytes, a row a byte, its 6 pixels in bits 7
to 2, the leftmost in bit 7, and bits 1 and 0 clear: the console draws
four characters into three tiles by shifting and joining them. There are
256: codes $00 to $7F, then the same reversed (TERM_REVERSED, bit 7). The
placeholder font has $20 to $7F; below $20 is blank.

load() is for the tests too, which draw the screen from the font
themselves, as the PPU would show it, to check the console's.
"""

import argparse
import os

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..")
FONTS = os.path.join(ROOT, "fonts")

WIDTH = 6
HEIGHT = 8


def load(path=os.path.join(FONTS, "ascii.txt")):
    """{code: [8 rows, each 6 bits in bits 7 to 2]} of a font's text."""
    glyphs = {}
    with open(path) as handle:
        lines = [line.rstrip("\n") for line in handle]
    at = 0
    while at < len(lines):
        line = lines[at]
        at += 1
        if not line.startswith("@"):
            continue
        first = int(line[1:].strip(), 16)
        rows = lines[at:at + HEIGHT]
        at += HEIGHT
        cells = [row.split(" ") for row in rows]
        if len(cells) != HEIGHT or any(len(cell) != 16 for cell in cells):
            raise ValueError("%s: block @ %02X is not 8 rows of 16" % (path, first))
        for index in range(16):
            glyph = []
            for row in cells:
                pixels = row[index]
                if len(pixels) != WIDTH or set(pixels) - set(".#"):
                    raise ValueError("%s: @ %02X, character %d: %r" % (path, first, index, pixels))
                byte = 0
                for bit, pixel in enumerate(pixels):
                    if pixel == "#":
                        byte |= 0x80 >> bit
                glyph.append(byte)
            glyphs[first + index] = glyph
    return glyphs


def rom_font(glyphs):
    """The ROM's 2 KB: 128 characters, then the same reversed."""
    out = bytearray()
    for code in range(256):
        rows = glyphs.get(code & 0x7F, [0] * HEIGHT)
        out.extend(row ^ 0xFC if code & 0x80 else row for row in rows)
    return bytes(out)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("out")
    args = parser.parse_args()
    with open(args.out, "wb") as handle:
        handle.write(rom_font(load()))


if __name__ == "__main__":
    main()
