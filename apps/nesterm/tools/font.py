#!/usr/bin/env python3
"""NESterm's fonts, from their text (apps/nesterm/fonts) to the firmware's C.

    tools/font.py                 write the firmware's term_font.c
    tools/font.py --check         fail if term_font.c is not what the fonts make

A font's text is blocks of 16 characters, each begun by `@ XX`, its first
code in hex, and 8 rows: each character's 6 pixels, '#' lit and '.' not,
and a space between characters. A character is 8 bytes in the C, a row a
byte, its 6 pixels in bits 7 to 2, the leftmost in bit 7.

load() is for the tests too, which draw the screen from the font
themselves, as the PPU would show it, to check the firmware's.
"""

import argparse
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..")
FONTS = os.path.join(ROOT, "fonts")
NESP32 = os.path.abspath(os.environ.get("NESP32", os.path.join(ROOT, "..", "..")))
OUT = os.path.join(NESP32, "firmware", "components", "nesp_services", "term_font.c")

WIDTH = 6
HEIGHT = 8
FIRST = 0x20                # the placeholder font's first code
COUNT = 0x60                # $20 to $7F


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


def c_source(glyphs):
    out = ["/* NESterm's placeholder font, from apps/nesterm/fonts/ascii.txt by",
           " * apps/nesterm/tools/font.py: do not edit. Characters $20 to $7F, 8",
           " * rows of 6 pixels each, in bits 7 to 2 (term.c). */",
           "#include <stdint.h>",
           "",
           "const uint8_t nesp_term_font[%d][%d] = {" % (COUNT, HEIGHT)]
    for code in range(FIRST, FIRST + COUNT):
        rows = ", ".join("0x%02X" % byte for byte in glyphs[code])
        out.append("    {%s},   /* $%02X */" % (rows, code))
    out.append("};")
    return "\n".join(out) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    source = c_source(load())
    if args.check:
        with open(OUT) as handle:
            if handle.read() != source:
                sys.exit("%s is not what the fonts make: run tools/font.py" % OUT)
        return
    with open(OUT, "w") as handle:
        handle.write(source)


if __name__ == "__main__":
    main()
