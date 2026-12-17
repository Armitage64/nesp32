#!/usr/bin/env python3
"""NESterm's fonts, from their text (apps/nesterm/fonts) to the ROM's binary.

    tools/font.py OUT             write the ROM's fonts, 4 of 2 KB, to OUT
    tools/font.py --png OUT.png   draw them, to look at
    tools/font.py --c OUT.h       the same 128 characters of each, for the
                                  nesp32 (term_font.h), which draws them too
                                  to know which tiles are alike

The fonts, by their number (TERM_FONT_*, the $C3 run's): 0 PETSCII's upper
case and graphics set, 1 its lower and upper case set, both by C64 screen
code; 2 ASCII, for the settings screen and the ASCII terminal at 40
columns; 3 (TERM_FONT_WIDE) CP437 in 3 by 8, for 80 columns.

A font's text is blocks of 16 characters, each begun by `@ XX`, its first
code in hex, and 8 rows: each character's 6 pixels, '#' lit and '.' not,
and a space between characters.

In the ROM a character is 8 bytes, a row a byte, its 6 pixels in bits 7
to 2, the leftmost in bit 7, and bits 1 and 0 clear: the console draws
four characters into three tiles by shifting and joining them. There are
256: codes $00 to $7F, then the same reversed (TERM_REVERSED, bit 7). The
ASCII font has $20 to $7F; below $20 is blank.

The wide font (fonts/cp437-3x8.txt) is the same with 3 pixels a row, in
bits 7 to 5, and all 256 codes CP437's: none reversed, which the console
does itself (eight characters into three tiles).

load() is for the tests too, which draw the screen from the font
themselves, as the PPU would show it, to check the console's.
"""

import argparse
import os
import struct
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..")
FONTS = os.path.join(ROOT, "fonts")

WIDTH = 6
HEIGHT = 8
NAMES = ("petscii-upper", "petscii-lower", "ascii")     # by TERM_FONT_*
WIDE = "cp437-3x8"                                      # TERM_FONT_WIDE's
WIDE_WIDTH = 3


def load(path=os.path.join(FONTS, "ascii.txt"), width=WIDTH):
    """{code: [8 rows, each `width` bits from bit 7]} of a font's text."""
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
                if len(pixels) != width or set(pixels) - set(".#"):
                    raise ValueError("%s: @ %02X, character %d: %r" % (path, first, index, pixels))
                byte = 0
                for bit, pixel in enumerate(pixels):
                    if pixel == "#":
                        byte |= 0x80 >> bit
                glyph.append(byte)
            glyphs[first + index] = glyph
    return glyphs


def load_all():
    """Each font's glyphs, by its number."""
    return [load(os.path.join(FONTS, name + ".txt")) for name in NAMES]


def load_wide():
    """The wide font's glyphs: 256, each row's 3 pixels in bits 7 to 5."""
    return load(os.path.join(FONTS, WIDE + ".txt"), WIDE_WIDTH)


def rom_wide(glyphs):
    """The ROM's 2 KB of the wide font: 256 characters as they are."""
    return bytes(row for code in range(256) for row in glyphs[code])


def rom_font(glyphs):
    """The ROM's 2 KB: 128 characters, then the same reversed."""
    out = bytearray()
    for code in range(256):
        rows = glyphs.get(code & 0x7F, [0] * HEIGHT)
        out.extend(row ^ 0xFC if code & 0x80 else row for row in rows)
    return bytes(out)


def png(fonts, scale=3):
    """A picture of the fonts, a row of 16 characters at a time, each font
    under the last and its reversed half after it: a PNG's bytes."""
    gap = 2
    across = 16 * (WIDTH + gap) + gap
    rows = []
    for glyphs in fonts:
        for line in range(16):          # 256 codes, 16 a line
            for y in range(HEIGHT + gap):
                pixels = [0] * across
                if y < HEIGHT:
                    for column in range(16):
                        code = 16 * line + column
                        bits = glyphs.get(code & 0x7F, [0] * HEIGHT)[y]
                        if code & 0x80:
                            bits ^= 0xFC
                        for x in range(WIDTH):
                            if bits & (0x80 >> x):
                                pixels[gap + column * (WIDTH + gap) + x] = 1
                rows.append(pixels)
        rows.extend([[0] * across] * (2 * gap))
    width, height = across * scale, len(rows) * scale
    raw = bytearray()
    for pixels in rows:
        line = bytearray([0])
        for pixel in pixels:
            line.extend((0xA0, 0xA0, 0xFF) * scale if pixel else (0x20, 0x20, 0x80) * scale)
        raw.extend(bytes(line) * scale)

    def chunk(kind, data):
        return (struct.pack(">I", len(data)) + kind + data
                + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF))
    return (b"\x89PNG\r\n\x1a\n"
            + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(bytes(raw), 9)) + chunk(b"IEND", b""))


def c_header(fonts, wide=None):
    """The fonts for the nesp32's firmware: codes $00 to $7F of each, 8 rows
    a character (reversed, the firmware turns them over itself); and the
    wide font's 256."""
    if wide is None:
        wide = load_wide()
    lines = [
        "/* NESterm's fonts, as the console draws them: made by",
        " * apps/nesterm/tools/font.py --c from apps/nesterm/fonts. Do not edit;",
        " * tests/test_term_font.py checks it is the fonts' text. By TERM_FONT_*,",
        " * then the code ($00 to $7F), then the row: 6 pixels in bits 7 to 2. */",
        "static const uint8_t term_font[%d][128][8] = {" % len(fonts),
    ]
    for number, glyphs in enumerate(fonts):
        lines.append("    {   /* %s */" % NAMES[number])
        for code in range(128):
            rows = glyphs.get(code, [0] * HEIGHT)
            lines.append("        {%s}," % ", ".join("0x%02X" % row for row in rows))
        lines.append("    },")
    lines.append("};")
    lines += [
        "",
        "/* Each character's lit pixels in the columns a tile's half takes of it",
        " * (TERM_COUNT_*): all six, the first two, the last four, the first four",
        " * and the last two. Turned over, a character has the rest of them. */",
        "static const uint8_t term_font_counts[%d][128][%d] = {" % (len(fonts), len(COUNT_RANGES)),
    ]
    for number, glyphs in enumerate(fonts):
        lines.append("    {   /* %s */" % NAMES[number])
        for code in range(128):
            rows = glyphs.get(code, [0] * HEIGHT)
            counts = []
            for first, end in COUNT_RANGES:
                mask = sum(0x80 >> column for column in range(first, end))
                counts.append(sum(bin(row & mask).count("1") for row in rows))
            lines.append("        {%s}," % ", ".join("%d" % count for count in counts))
        lines.append("    },")
    lines.append("};")
    lines += [
        "",
        "/* TERM_FONT_WIDE's 256 characters, CP437 in 3 by 8: 3 pixels in bits 7",
        " * to 5. Reversed, the firmware turns them over itself. */",
        "static const uint8_t term_font_wide[256][8] = {",
    ]
    for code in range(256):
        lines.append("    {%s}," % ", ".join("0x%02X" % row for row in wide[code]))
    lines.append("};")
    return ("\n".join(lines) + "\n").encode()


# The columns of a character a tile's half takes (term.c's TERM_COUNT_*):
# from the first to before the end.
COUNT_RANGES = ((0, 6), (0, 2), (2, 6), (0, 4), (4, 6))


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("out")
    parser.add_argument("--png", action="store_true", help="draw the fonts to look at")
    parser.add_argument("--c", action="store_true", help="the fonts as C, for the nesp32")
    args = parser.parse_args()
    fonts = load_all()
    if args.png:
        data = png(fonts)
    elif args.c:
        data = c_header(fonts)
    else:
        data = b"".join(rom_font(glyphs) for glyphs in fonts) + rom_wide(load_wide())
    with open(args.out, "wb") as handle:
        handle.write(data)


if __name__ == "__main__":
    main()
