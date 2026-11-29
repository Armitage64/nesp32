#!/usr/bin/env python3
"""Write NESpedia's tiles, its search screen and the numbers the ROM needs.

    tools/gen_screen.py build [--preview search.png] [--reader reader.png]

    chr.bin       8 KB of tiles, used for the background and the sprites
    screen.bin    nametable 1: the header and the search screen
    screen.inc    layout constants for nes/*.s

The header is the jukebox's (apps/jukebox/tools/gen_ui.py): nesp32's logo
(nes/lib/logo.py) and the program's name under it in the 5 x 7 font. That
font is the jukebox's too, with small letters added, since this screen is
for reading.

Tiles:

    $00          blank
    $01          one pixel: sprite 0, which marks where the header ends
    $02          the scroll thumb
    $03-$1F, $80-$9F   the header's logo and name, and the search box
    $20-$7F      the font at its ASCII codes, in colour 3 (white), and at
                 $7F the shift key's arrow
    $A0-$FF      the font again in colour 1 (blue): a character with bit 7
                 set. Headings in an article, and the keys of the keyboard.

The reader shows the header from nametable 1 and the article from nametable
0 under it, changing the scroll where sprite 0 is hit (nes/split.inc).
Sprite 0 is one pixel on the header's last line, over a pixel of the
background put there for it (the mark), and black, so neither is seen. It
is there and not higher up so that the split's last write comes a few dozen
cycles after the hit: the same cycles are 3 dots each on an NTSC console
and 3.2 on a PAL one, and the further apart the two, the further apart
they land (docs/PAL.md). Where along the line it is, and SPLIT_DELAY, are
worked out here so that both land in the hblank.
"""

import argparse
import os
import struct
import sys
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "..", "..", "..", "nes", "lib"))

import keyboard  # noqa: E402
import logo  # noqa: E402
from keyboard import (ALT, CURSOR_CHAR, FONT, KEY_STEP, KEYS, PULSE, SHIFT_CHAR,  # noqa: E402,F401
                      SPACE_TEXT, attribute_cell, glyph)
from stick import COLUMNS, QUERY_MAX  # noqa: E402

SCREEN_COLUMNS = 32
SCREEN_ROWS = 30

# --- layout, in tiles ---------------------------------------------------------

LOGO_ROW, LOGO_ROWS = logo.ROW, logo.ROWS
TITLE_ROW = logo.TITLE_ROW          # under the logo, in the 5 x 7 font, centered
TITLE_TEXT = "NESPEDIA"
TITLE_TOP = 1                       # pixels down that row that its letters start
HEADER_ROWS = 8                     # rows 0 to 7; the logo's palettes cover them

TEXT_COLUMN = 2                     # the article: COLUMNS wide from here
WINDOW_ROWS = SCREEN_ROWS - HEADER_ROWS     # 22 lines of it show under the header
RING_ROWS = SCREEN_ROWS             # nametable 0 holds 30 lines, as a ring

PROMPT_ROW, PROMPT_TEXT = 10, "SEARCH"    # over the field's first character
FIELD_COLUMN, FIELD_ROW = 1, 12     # QUERY_MAX wide
# A box round the field, one pixel thick, in the text palette's blue. The
# field fills the screen but for a column each side, so the box's sides are
# in those columns, as far in from the screen's edges as they will go.
BOX_COLOR = 1
BOX_LEFT, BOX_RIGHT = 5, 8 * 32 - 6             # x of its sides
BOX_TOP, BOX_BOTTOM = 8 * (FIELD_ROW - 1) + 4, 8 * (FIELD_ROW + 1) + 2    # y of its top and bottom
KEY_COLUMN, KEY_ROW = 6, 15         # the first key; the rest are KEY_STEP apart
STATUS_COLUMN, STATUS_ROW = 2, 24   # COLUMNS wide
HELP = ((26, "A : TYPE   B : DELETE"), (28, "START : SEARCH"))
HELP_CART = "START : SEARCH   SELECT : MENU"   # on the cartridge, Select is its menu
DEFAULT_QUERY = "NES"

THUMB_X = 244                       # the scroll thumb, right of the text
THUMB_TRAVEL = 8 * WINDOW_ROWS - 8  # pixels from its top place to its lowest

# --- tiles ---------------------------------------------------------------------

TILE_BLANK = 0x00
TILE_SPRITE0 = 0x01
TILE_THUMB = 0x02
PICTURE_TILES = list(range(0x03, 0x20)) + list(range(0x80, 0xA0))

BACKDROP = 0x0F
PALETTES = (
    (0x21, 0x10, 0x30),     # 0: text white, headings and keys blue
    (0x30, 0x10, 0x30),     # 1: the key under the cursor; its colour 1 pulses
    (0x16, 0x00, 0x30),     # 2: the logo's 32, red and white
    logo.PALETTE,           # 3: the rest of the logo, and the name
)
PALETTE_TEXT, PALETTE_CURSOR, PALETTE_RED, PALETTE_LOGO = 0, 1, 2, 3
# The cursor's key is shown by giving its 2 x 2 tiles PALETTE_CURSOR, whose
# colour 1 (the keys' colour) the ROM steps through keyboard.PULSE, white
# to blues and back. Every key has such a square to itself.
PULSE_ADDRESS = 0x3F00 + 4 * PALETTE_CURSOR + 1
ATTRIBUTES = 0x27C0                 # nametable 1's
KEYBOARD = keyboard.Keyboard(KEY_COLUMN, KEY_ROW, FIELD_COLUMN, FIELD_ROW, STATUS_COLUMN,
                             STATUS_ROW, COLUMNS, QUERY_MAX, DEFAULT_QUERY, PALETTE_CURSOR,
                             0x2400)
SPACE_ROW, SPACE_COLUMN = KEYBOARD.space_row, KEYBOARD.space_column
key_column = KEYBOARD.key_column
field_text = KEYBOARD.field_text
key_attribute = KEYBOARD.key_attribute
shift_attribute = KEYBOARD.shift_attribute
space_attributes = KEYBOARD.space_attributes
TITLE_COLOR = logo.CYAN             # of the logo's palette
SPRITE_PALETTE = (BACKDROP, 0x10, 0x30)     # colour 1 is sprite 0's: as the backdrop, unseen



def empty_tile():
    return [[0] * 8 for _ in range(8)]


def font_tile(char, color=3):
    tile = empty_tile()
    for y, row in enumerate(glyph(char)):
        for x, on in enumerate(row):
            if on:
                tile[y][x + 1] = color
    return tile


def sprite0_tile():
    tile = empty_tile()
    tile[0][0] = 1
    return tile


def thumb_tile():
    tile = empty_tile()
    for y in range(8):
        for x in range(2, 6):
            tile[y][x] = 3 if 0 < y < 7 else 2
    return tile


def cut_tiles(pixels):
    """Split a picture into rows of 8 x 8 tiles."""
    return [[[row[x:x + 8] for row in pixels[y:y + 8]] for x in range(0, len(pixels[0]), 8)]
            for y in range(0, len(pixels), 8)]


def tile_bytes(tile):
    planes = bytearray(16)
    for y, row in enumerate(tile):
        for x, color in enumerate(row):
            planes[y] |= (color & 1) << (7 - x)
            planes[8 + y] |= (color >> 1) << (7 - x)
    return bytes(planes)


class Screen:
    """The tile set and one nametable being laid out."""

    def __init__(self):
        self.tiles = {TILE_BLANK: tile_bytes(empty_tile()),
                      TILE_SPRITE0: tile_bytes(sprite0_tile()),
                      TILE_THUMB: tile_bytes(thumb_tile())}
        for code in range(0x20, 0x80):
            self.tiles[code] = tile_bytes(font_tile(chr(code)))
            self.tiles[code | ALT] = tile_bytes(font_tile(chr(code), 1))
        self.shared = {}                # tile bytes -> index, for the pictures
        self.free = list(PICTURE_TILES)
        self.names = bytearray([TILE_BLANK]) * (SCREEN_COLUMNS * SCREEN_ROWS)
        self.attributes = bytearray(64)

    def put(self, column, row, tile):
        self.names[row * SCREEN_COLUMNS + column] = tile

    def text(self, column, row, text, alt=False):
        for offset, char in enumerate(text):
            self.put(column + offset, row, ord(char) | (ALT if alt else 0))

    def centered(self, row, text, alt=False):
        self.text((SCREEN_COLUMNS - len(text)) // 2, row, text, alt)

    def picture(self, column, row, pixels):
        for dy, tiles in enumerate(cut_tiles(pixels)):
            for dx, tile in enumerate(tiles):
                data = tile_bytes(tile)
                if data == self.tiles[TILE_BLANK]:
                    continue
                if data not in self.shared:
                    if not self.free:
                        raise ValueError("out of tiles for the header")
                    self.shared[data] = self.free.pop(0)
                    self.tiles[self.shared[data]] = data
                self.put(column + dx, row + dy, self.shared[data])

    def palette_rows(self, first_row, last_row, palette):
        """Give whole rows of tiles a palette. Attributes cover 2 x 2 tiles,
        so the rows must come in even-aligned pairs."""
        if first_row % 2 or not last_row % 2:
            raise ValueError("palette rows must be even-aligned pairs")
        for row in range(first_row, last_row + 1, 2):
            for column in range(0, SCREEN_COLUMNS, 2):
                index = (row // 4) * 8 + column // 4
                shift = ((row // 2) % 2) * 4 + ((column // 2) % 2) * 2
                value = self.attributes[index] & ~(3 << shift)
                self.attributes[index] = value | (palette << shift)

    def palette_at(self, row, column, palette):
        """Give the 2 x 2 tiles a tile is in a palette."""
        index, shift = attribute_cell(column, row)
        self.attributes[index] = self.attributes[index] & ~(3 << shift) | (palette << shift)

    def header(self):
        """Give the header its palettes: the logo's, and the red one for
        its 32."""
        self.palette_rows(0, HEADER_ROWS - 1, PALETTE_LOGO)
        for row in range(0, HEADER_ROWS, 2):
            for column in range(0, SCREEN_COLUMNS, 2):
                if logo.is_red(row, column):
                    self.palette_at(row, column, PALETTE_RED)

    def chr(self):
        data = bytearray(0x2000)
        for index, tile in self.tiles.items():
            data[index * 16:index * 16 + 16] = tile
        return bytes(data)

    def nametable(self):
        return bytes(self.names) + bytes(self.attributes)


def title_pixels():
    """The name in the 5 x 7 font, centered to the pixel in a strip the
    screen's width and one tile high."""
    pixels = [[0] * (8 * SCREEN_COLUMNS) for _ in range(8)]
    left = (8 * SCREEN_COLUMNS - (8 * len(TITLE_TEXT) - 3)) // 2
    for index, char in enumerate(TITLE_TEXT):
        for y, row in enumerate(glyph(char)):
            for x, on in enumerate(row):
                if on:
                    pixels[TITLE_TOP + y][left + 8 * index + x] = TITLE_COLOR
    return pixels


def box_pixels():
    """The box as a picture of the three rows of tiles it crosses."""
    top = 8 * (FIELD_ROW - 1)
    pixels = [[0] * (8 * SCREEN_COLUMNS) for _ in range(24)]
    for x in range(BOX_LEFT, BOX_RIGHT + 1):
        pixels[BOX_TOP - top][x] = pixels[BOX_BOTTOM - top][x] = BOX_COLOR
    for y in range(BOX_TOP - top, BOX_BOTTOM - top + 1):
        pixels[y][BOX_LEFT] = pixels[y][BOX_RIGHT] = BOX_COLOR
    return pixels


def mark_pixels():
    """The background's pixel under sprite 0, in a strip the screen's width
    and one tile high: lit, for the hit, and under the sprite's black."""
    pixels = [[0] * (8 * SCREEN_COLUMNS) for _ in range(8)]
    x, y = sprite0_position()
    pixels[y % 8][x] = 1
    return pixels


def build_screen(query=""):
    """The search screen as it is at power-on, with its field empty: the ROM
    puts DEFAULT_QUERY in it unless a Bluetooth keyboard is paired. The
    preview shows it with a query."""
    screen = Screen()
    screen.picture(0, LOGO_ROW, logo.pixels(8 * SCREEN_COLUMNS))
    screen.picture(0, TITLE_ROW, title_pixels())
    screen.picture(0, HEADER_ROWS - 1, mark_pixels())
    screen.header()
    screen.text(FIELD_COLUMN, PROMPT_ROW, PROMPT_TEXT)
    screen.picture(0, FIELD_ROW - 1, box_pixels())
    screen.text(FIELD_COLUMN, FIELD_ROW, field_text(query))
    KEYBOARD.place(screen.put, screen.text)
    for row, text in HELP:
        screen.centered(row, text)
    return screen


# --- the split -----------------------------------------------------------------

SPLIT_LINE = 8 * HEADER_ROWS        # the first scanline of the article
DOTS_PER_LINE = 341
HBLANK_FIRST, HBLANK_LAST = 257, 340    # where the last scroll write may land
SPLIT_POLL = 11                     # cycles from one look for the hit to the next
SPLIT_POLL_SLOW = 15                # the look after the loop's counter wraps
SPLIT_FIXED = 34                    # split.inc: cycles from the look to the last write, less 5 a loop
SPLIT_LOOPS = 1                     # of its delay: the fewest, so that the hit is as near as can be
DOTS_PER_CYCLE = (3, 3.2)           # an NTSC console's PPU, and a PAL one's


def landing(x):
    """The first and last dots of SPLIT_Y's line the split's last write can
    land on, on either console, for sprite 0 over pixel x of that line:
    from the hit seen at once on the faster PPU to it seen a slow look late
    on the slower."""
    cycles = 5 * SPLIT_LOOPS + SPLIT_FIXED
    hit_dot = x + 2                 # the dot after the pixel, and one to be seen
    return (hit_dot + cycles * min(DOTS_PER_CYCLE),
            hit_dot + (cycles + SPLIT_POLL_SLOW) * max(DOTS_PER_CYCLE))


def sprite0_position():
    """(x, y) of the pixel sprite 0 covers: on the line above the article,
    as far along it as puts every landing in the middle of the hblank."""
    first, last = landing(0)
    room = HBLANK_LAST + 1 - HBLANK_FIRST - (last - first)
    if room < 0:
        raise ValueError("the split cannot land in the hblank on both consoles")
    return round(HBLANK_FIRST + room / 2 - first), SPLIT_LINE - 1


def split_delay():
    """Loops of split.inc's delay that put the last scroll write in the
    hblank before SPLIT_LINE, whenever the hit is seen."""
    first, last = landing(sprite0_position()[0])
    if not HBLANK_FIRST <= first and last <= HBLANK_LAST:
        raise ValueError("the split's write lands outside the hblank")
    return SPLIT_LOOPS


def include():
    x, y = sprite0_position()
    lines = ["; Generated by tools/gen_screen.py. Do not edit.", ""]

    def constant(name, value, note=""):
        lines.append("%-16s = %-6s%s" % (name, value, ("  ; " + note) if note else ""))

    constant("WINDOW_ROWS", WINDOW_ROWS, "lines under the header")
    constant("RING_ROWS", RING_ROWS)
    constant("TEXT_COLUMN", TEXT_COLUMN)
    constant("TILE_SPRITE0", "$%02X" % TILE_SPRITE0)
    constant("TILE_THUMB", "$%02X" % TILE_THUMB)
    constant("SPRITE0_X", x)
    constant("SPRITE0_Y", y - 1, "a sprite shows a line below its Y")
    constant("SPLIT_DELAY", split_delay(), "loops from the hit to the scroll writes")
    constant("SPLIT_Y", SPLIT_LINE - 1, "the scanline above the article")
    constant("THUMB_X", THUMB_X)
    constant("THUMB_TOP", SPLIT_LINE - 1, "its Y at the top of an article")
    constant("THUMB_TRAVEL", THUMB_TRAVEL)
    KEYBOARD.constants(constant)
    help_row, help_text = HELP[-1]
    if not len(help_text) <= len(HELP_CART) <= SCREEN_COLUMNS:
        raise ValueError("the cartridge's help must cover the last line of HELP")
    constant("HELP_CART_ADDR", "$%04X" % (0x2400 + 32 * help_row
                                          + (SCREEN_COLUMNS - len(HELP_CART)) // 2))
    constant("HELP_CART_LENGTH", len(HELP_CART))
    lines += ["", "; The first tile of each row of keys, and of the space bar."]
    lines += KEYBOARD.row_tables()
    lines.append('help_cart:  .byte "%s"' % HELP_CART)
    lines += KEYBOARD.light_tables(PULSE_ADDRESS)
    lines += [
              "", "; Where each row of the ring starts in nametable 0.",
              "ring_lo: .lobytes " + ", ".join(
                  "$%04X" % (0x2000 + 32 * row + TEXT_COLUMN) for row in range(RING_ROWS)),
              "ring_hi: .hibytes " + ", ".join(
                  "$%04X" % (0x2000 + 32 * row + TEXT_COLUMN) for row in range(RING_ROWS)),
              "", "palette_data:"]
    for palette in PALETTES + (SPRITE_PALETTE,) * 4:
        lines.append("    .byte " + ", ".join("$%02X" % color for color in (BACKDROP,) + palette))
    return "\n".join(lines) + "\n"


# --- preview -------------------------------------------------------------------

# The few NES colors the screen uses, as RGB.
NES_RGB = {
    0x0F: (0, 0, 0), 0x00: (84, 84, 84), 0x10: (152, 150, 152), 0x30: (236, 238, 236),
    0x12: (48, 50, 236), 0x21: (76, 154, 236), 0x31: (168, 204, 236),
    0x01: (0, 30, 116), 0x2C: (56, 180, 204), 0x16: (152, 34, 32),
}


def render(chr_data, nametable, palettes=PALETTES, backdrop=BACKDROP):
    """The screen as rows of (r, g, b), from CHR data and a 1 KB nametable."""
    rows = [[None] * (8 * SCREEN_COLUMNS) for _ in range(8 * SCREEN_ROWS)]
    for row in range(SCREEN_ROWS):
        for column in range(SCREEN_COLUMNS):
            tile = nametable[row * SCREEN_COLUMNS + column]
            attribute = nametable[960 + (row // 4) * 8 + column // 4]
            shift = ((row // 2) % 2) * 4 + ((column // 2) % 2) * 2
            colors = (backdrop,) + tuple(palettes[(attribute >> shift) & 3])
            planes = chr_data[tile * 16:tile * 16 + 16]
            for y in range(8):
                for x in range(8):
                    index = ((planes[y] >> (7 - x)) & 1) | (((planes[8 + y] >> (7 - x)) & 1) << 1)
                    rows[8 * row + y][8 * column + x] = NES_RGB.get(colors[index], (255, 0, 255))
    x, y = sprite0_position()           # sprite 0, over its mark
    rows[y][x] = NES_RGB[SPRITE_PALETTE[0]]
    return rows


def reader_nametable(screen, lines):
    """The reader as it looks at the top of an article: the header over
    WINDOW_ROWS lines, each a string or (string, is a heading)."""
    other = Screen()
    other.tiles = screen.tiles
    other.names[:HEADER_ROWS * SCREEN_COLUMNS] = screen.names[:HEADER_ROWS * SCREEN_COLUMNS]
    other.header()
    for row, line in enumerate(lines[:WINDOW_ROWS]):
        text, heading = line if isinstance(line, tuple) else (line, False)
        other.text(TEXT_COLUMN, HEADER_ROWS + row, text, heading)
    return other.nametable()


SAMPLE = [("NINTENDO ENTERTAINMENT", True), ("SYSTEM", True), "",
          "The Nintendo Entertainment", "System (NES) is a home video",
          "game console developed and", "marketed by Nintendo. It was",
          "released as the Family", "Computer (Famicom) in Japan",
          "on July 15, 1983, and as the", "NES in test markets in the",
          "United States on October 18,", "1985, followed by a", "nationwide launch.", "",
          ("HISTORY", True), "", ("Background", True), "The video game industry",
          "experienced rapid growth and", "popularity from the late", "1970s to the early 1980s,"]


def write_png(path, rows, scale=2):
    """A minimal PNG writer, so the preview needs no imaging library."""
    width, height = len(rows[0]) * scale, len(rows) * scale
    raw = bytearray()
    for row in rows:
        line = b"\x00" + b"".join(bytes(pixel) * scale for pixel in row)
        raw += line * scale

    def chunk(kind, data):
        body = kind + data
        return struct.pack(">I", len(data)) + body + struct.pack(">I", zlib.crc32(body))

    with open(path, "wb") as handle:
        handle.write(b"\x89PNG\r\n\x1a\n"
                     + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
                     + chunk(b"IDAT", zlib.compress(bytes(raw), 9))
                     + chunk(b"IEND", b""))


def write_if_changed(path, data):
    try:
        with open(path, "rb") as handle:
            if handle.read() == data:
                return
    except FileNotFoundError:
        pass
    with open(path, "wb") as handle:
        handle.write(data)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("out_dir", help="directory for chr.bin, screen.bin and screen.inc")
    parser.add_argument("--preview", help="also write the search screen as a PNG")
    parser.add_argument("--reader", help="also write the reader, with sample text, as a PNG")
    args = parser.parse_args(argv)
    screen = build_screen()
    os.makedirs(args.out_dir, exist_ok=True)
    write_if_changed(os.path.join(args.out_dir, "chr.bin"), screen.chr())
    write_if_changed(os.path.join(args.out_dir, "screen.bin"), screen.nametable())
    write_if_changed(os.path.join(args.out_dir, "screen.inc"), include().encode("ascii"))
    if args.preview:
        write_png(args.preview, render(screen.chr(), build_screen(DEFAULT_QUERY).nametable()))
    if args.reader:
        write_png(args.reader, render(screen.chr(), reader_nametable(screen, SAMPLE)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
