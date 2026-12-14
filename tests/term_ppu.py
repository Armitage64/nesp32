"""TERM's screen as a console's PPU shows it, and as it should look, for the
tests of the service (test_term.py) and of NESterm's ROM (apps/nesterm).

- Ppu applies a WRITES batch's runs to a PPU's memory and an MMC5's, as
  NESterm's ROM does: it draws each group of four characters (eight of 3
  pixels, at TERM_FONT_WIDE) into the tiles it names, in its ring row's page of CHR RAM, from the font, each
  character's pixels in the planes the run says, and makes the other
  runs' writes, ExRAM's among them. And it draws the picture from that
  memory: the ring scrolled, each place's tile from the page and in the
  palette its ExRAM byte says (the MMC5's extended attributes), and the
  colour sprites in front, from the sprites' page (at most 8 sprites a
  line, as a PPU shows).
- Terminal is the terminal as the firmware's is meant to be, to say what
  the screen should be: printable ASCII, CR, LF, backspace and form feed,
  40 by 25 (or 80, Terminal(80), in the wide font), wrapping and
  scrolling.
- expected() draws a Terminal's screen from the fonts' own text
  (apps/nesterm/fonts), which is not the firmware's C: a Terminal's own
  is ASCII's; another screen says its font (TERM_FONT_*) as .font.
"""

import os
import sys

import nesp_proto as p

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..")
sys.path.insert(0, os.path.join(ROOT, "apps", "nesterm", "tools"))

import font  # noqa: E402

COLUMNS, ROWS = p.NESP_TERM_COLUMNS, p.NESP_TERM_ROWS
RING, TOP = p.NESP_TERM_RING, p.NESP_TERM_TOP
PAGE_ROWS, SPRITE_PAGE = p.NESP_TERM_PAGE_ROWS, p.NESP_TERM_SPRITE_PAGE
PAGE = 0x1000                       # a page of CHR RAM: 256 tiles
LEFT = 8                            # the text's first pixel across
TEXT_TOP = 8 * TOP                  # and its first line
KIND = 0xC0
FONTS = font.load_all()             # by TERM_FONT_*
WIDE_FONT = font.load_wide()        # TERM_FONT_WIDE's
ASCII = p.NESP_TERM_FONT_ASCII
WIDE = p.NESP_TERM_FONT_WIDE
CODES = 4                           # characters in a group, and 3 tiles
WIDE_CODES = p.NESP_TERM_CODES_WIDE
WIDE_GROUP_BYTES = p.NESP_TERM_GROUP_WIDE_BYTES
REVERSED_WIDE = 0x100               # a wide cell's bit, in a Terminal's cells: reversed


def glyph(code, which=ASCII):
    """A code's 8 rows, 6 pixels each in bits 7 to 2: the font's character,
    or blank where it has none (ASCII's below $20); bit 7 reverses it."""
    rows = FONTS[which].get(code & 0x7F, [0] * 8)
    return [row ^ 0xFC for row in rows] if code & p.NESP_TERM_REVERSED else list(rows)


def wide_glyph(code, reversed_=False):
    """A wide font's code's 8 rows, 3 pixels each in bits 7 to 5."""
    rows = WIDE_FONT[code & 0xFF]
    return [row ^ 0xE0 for row in rows] if reversed_ else list(rows)


def group_bytes(which):
    """A group's bytes in a run, drawn from font `which`."""
    return WIDE_GROUP_BYTES if which == WIDE else GROUP_BYTES


GROUP_BYTES = p.NESP_TERM_GROUP_BYTES
FIRST_SPRITE = p.NESP_TERM_SPRITE_FIRST
HIDDEN = 0xFF
SPRITE_TOP = 8 * TOP - 1            # the first row of text's sprites' Y


def start_exram():
    """ExRAM as the ROM starts it: each ring row's places in its page, in
    palette 0 (and the two rows past the ring, ExRAM's last 64 bytes,
    page 7's)."""
    exram = bytearray(1024)
    for row in range(32):
        for column in range(32):
            exram[32 * row + column] = row // PAGE_ROWS
    return exram


class Ppu:
    def __init__(self):
        self.vram = bytearray(0x4000)       # the nametables and palettes ($2000 on)
        self.chr = bytearray(p.NESP_TERM_PAGES * PAGE)
        self.exram = start_exram()
        self.scroll = 0             # the ring's row at the top of the screen
        self.cursor = (0, 0xFF)     # the cursor sprite's X and Y, as OAM has them
        self.font = p.NESP_TERM_FONT_UPPER  # what groups are drawn from, as the ROM starts
        self.oam = [[HIDDEN, 0, 0, 0] for _ in range(64)]   # the colour sprites' slots

    def write(self, address, value):
        address &= 0x3FFF
        if address < 0x2000:
            # The sprites' page is at $1000; nothing is written at $0000.
            assert address >= 0x1000, "a write to $%04X: no page is there" % address
            self.chr[SPRITE_PAGE * PAGE + (address & 0xFFF)] = value
            return
        if address >= 0x3F00:
            address = 0x3F00 + (address & 0x1F)
            if address & 0x13 == 0x10:
                address &= ~0x10    # $3F10 is $3F00, and so on
        elif address >= 0x2000:
            address = 0x2000 + (address & 0x7FF)    # vertical mirroring
        self.vram[address] = value

    def apply(self, runs):
        """A batch's runs: what follows its number in a WRITES reply."""
        at = 0
        while at < len(runs):
            kind = runs[at]
            if kind == p.NESP_TERM_RUN_SCROLL:
                assert runs[at + 1] < RING
                self.scroll = runs[at + 1]
                at += 2
                continue
            if kind == p.NESP_TERM_RUN_CURSOR:
                self.cursor = (runs[at + 1], runs[at + 2])
                at += 3
                continue
            if kind == p.NESP_TERM_RUN_FONT:
                assert runs[at + 1] <= WIDE
                self.font = runs[at + 1]
                at += 2
                continue
            if kind == p.NESP_TERM_RUN_STEP:
                self.step(runs[at + 1])
                at += 2
                continue
            if kind == p.NESP_TERM_RUN_SPRITE:
                slot = runs[at + 1]
                assert FIRST_SPRITE <= slot < 64, "slot %d is not a colour sprite's" % slot
                self.oam[slot] = list(runs[at + 2:at + 6])
                at += 6
                continue
            if kind == p.NESP_TERM_RUN_SPRITES_OFF:
                for slot in range(FIRST_SPRITE, 64):
                    self.oam[slot] = [HIDDEN, 0, 0, 0]
                at += 1
                continue
            if kind == p.NESP_TERM_RUN_EXRAM:
                row, first, count = runs[at + 1:at + 4]
                assert row < RING and count > 0 and first + count <= 30
                values = runs[at + 4:at + 4 + count]
                assert len(values) == count, "a run cut short"
                for column, value in enumerate(values, first):
                    assert value & 0x3F == row // PAGE_ROWS, "a place's page is its row's"
                    self.exram[32 * row + 1 + column] = value
                at += 4 + count
                continue
            if kind == p.NESP_TERM_RUN_GROUP:
                where, first, count = runs[at + 1:at + 4]
                at += 4
                assert count > 0 and first + count <= p.NESP_TERM_GROUPS
                size = group_bytes(self.font)
                for group in range(first, first + count):
                    data = runs[at:at + size]
                    assert len(data) == size, "a run cut short"
                    at += size
                    draw = self.draw_wide if self.font == WIDE else self.draw
                    draw(where & 0x3F, bool(where & p.NESP_TERM_SECOND),
                         bool(where & p.NESP_TERM_TILES_ONLY), group, data)
                continue
            assert kind & KIND != KIND, "no such run: $%02X" % kind
            address = (kind & 0x3F) << 8 | runs[at + 1]
            count = runs[at + 2]
            assert count > 0
            at += 3
            if kind & KIND == p.NESP_TERM_RUN_FILL:
                values = [runs[at]] * count
                at += 1
            else:
                values = runs[at:at + count]
                assert len(values) == count, "a run cut short"
                at += count
            step = 32 if kind & KIND == p.NESP_TERM_RUN_DOWN else 1
            for index, value in enumerate(values):
                self.write(address + index * step, value)

    def draw(self, row, sprites, tiles_only, group, data):
        """A group of a ring row, in its page (the sprites', if sprites): the
        tiles it says to draw, each character's pixels in the planes it
        says, and its three names, unless it is tiles only."""
        assert row < RING
        assert sprites == tiles_only, "a sprite's tile has no name; a place's is in its page"
        page = SPRITE_PAGE if sprites else row // PAGE_ROWS
        codes = data[:CODES]
        glyphs = [glyph(code, self.font) for code in codes]
        for index in range(3):
            name, how = data[CODES + 2 * index:CODES + 2 * index + 2]
            if not how & p.NESP_TERM_HOW_DRAW:
                continue
            assert 1 <= name <= 0xFE, "tile $%02X is not the text's" % name
            for y in range(8):
                left = glyphs[index][y] << (2 * index) & 0xFF
                right = glyphs[index + 1][y] >> (6 - 2 * index)
                low = ((left if how & p.NESP_TERM_HOW_LEFT_0 else 0)
                       | (right if how & p.NESP_TERM_HOW_RIGHT_0 else 0))
                high = ((left if how & p.NESP_TERM_HOW_LEFT_1 else 0)
                        | (right if how & p.NESP_TERM_HOW_RIGHT_1 else 0))
                self.chr[page * PAGE + name * 16 + y] = low
                self.chr[page * PAGE + name * 16 + 8 + y] = high
        if tiles_only:
            return
        for index in range(3):
            name = data[CODES + 2 * index]
            self.write(0x2000 + 32 * row + 1 + 3 * group + index, name)

    def draw_wide(self, row, sprites, tiles_only, group, data):
        """A group of 8 characters of the wide font, as draw's: its codes,
        a byte of which are reversed, then its tiles' names and hows. A
        tile is in one colour, its planes LEFT_0 and LEFT_1."""
        assert row < RING
        assert not sprites and not tiles_only, "no sprites at 80 columns"
        page = row // PAGE_ROWS
        codes, which = data[:WIDE_CODES], data[WIDE_CODES]
        glyphs = [wide_glyph(code, bool(which >> index & 1)) for index, code in enumerate(codes)]
        for index in range(3):
            name, how = data[9 + 2 * index:11 + 2 * index]
            if not how & p.NESP_TERM_HOW_DRAW:
                continue
            assert 1 <= name <= 0xFE, "tile $%02X is not the text's" % name
            assert not how & (p.NESP_TERM_HOW_RIGHT_0 | p.NESP_TERM_HOW_RIGHT_1)
            for y in range(8):
                bits = 0
                for character in range(8):
                    at = 3 * character - 8 * index      # its first pixel in the tile
                    if -3 < at < 8:
                        row_bits = glyphs[character][y]
                        bits |= (row_bits >> at if at >= 0 else row_bits << -at) & 0xFF
                self.chr[page * PAGE + name * 16 + y] = bits if how & p.NESP_TERM_HOW_LEFT_0 else 0
                self.chr[page * PAGE + name * 16 + 8 + y] = (
                    bits if how & p.NESP_TERM_HOW_LEFT_1 else 0)
        for index in range(3):
            self.write(0x2000 + 32 * row + 1 + 3 * group + index, data[9 + 2 * index])

    def step(self, scroll):
        """One line on: the row leaving the top's names cleared."""
        assert scroll == (self.scroll + 1) % RING, "a step is one row"
        leaving = (self.scroll + TOP) % RING
        for column in range(1, 31):
            self.write(0x2000 + 32 * leaving + column, 0)
        self.scroll = scroll
        for sprite in self.oam[FIRST_SPRITE:]:
            if sprite[0] == HIDDEN:
                continue
            if sprite[0] < SPRITE_TOP + 8:
                sprite[:] = [HIDDEN, 0, 0, 0]
            else:
                sprite[0] -= 8

    def tile_values(self, page, tile, line):
        low = self.chr[page * PAGE + tile * 16 + line]
        high = self.chr[page * PAGE + tile * 16 + line + 8]
        return [(low >> (7 - bit) & 1) | (high >> (7 - bit) & 1) << 1 for bit in range(8)]

    def picture(self):
        """The 240 lines of 256 pixels, each (colour, value): value 0 to 3,
        and the colour from the palette."""
        lines = []
        for y in range(240):
            ring_line = (self.scroll * 8 + y) % 240
            row, fine = divmod(ring_line, 8)
            line = []
            for column in range(32):
                tile = self.vram[0x2000 + 32 * row + column]
                extended = self.exram[32 * row + column]
                page, palette = extended & 0x3F & (p.NESP_TERM_PAGES - 1), extended >> 6
                for value in self.tile_values(page, tile, fine):
                    colour = self.vram[0x3F00 + (4 * palette + value if value else 0)]
                    line.append((colour, value))
            self.sprites_on(line, y)
            lines.append(line)
        return lines

    def sprites_on(self, line, y):
        """The colour sprites on a line, in front: the first slot's pixel
        over a later one's. A line shows 8 sprites at most, the cursor's
        among them."""
        on = [sprite for sprite in self.oam[FIRST_SPRITE:]
              if sprite[0] != HIDDEN and sprite[0] + 1 <= y < sprite[0] + 9]
        others = self.cursor[1] != 0xFF and self.cursor[1] + 1 <= y < self.cursor[1] + 9
        assert len(on) + others <= 8, "%d sprites on line %d" % (len(on) + others, y)
        drawn = set()
        for top, tile, attributes, x in on:
            for bit, value in enumerate(self.tile_values(SPRITE_PAGE, tile, y - top - 1)):
                at = x + bit
                if value and at < 256 and at not in drawn:
                    drawn.add(at)
                    colour = self.vram[0x3F10 + 4 * (attributes & 3) + value]
                    line[at] = (colour, line[at][1])

    @property
    def background(self):
        return self.vram[0x3F00]

    @property
    def text_colour(self):
        return self.vram[0x3F01]

    def lit(self):
        """The text's 240 by 200 pixels, True for a text's colour: any but
        the background's."""
        picture = self.picture()
        background = self.background
        return [[colour != background for colour, _ in picture[TEXT_TOP + y][LEFT:LEFT + 240]]
                for y in range(8 * ROWS)]

    def border_clear(self):
        """Everything outside the text is the background's colour."""
        background = self.background
        for y, line in enumerate(self.picture()):
            for x, (colour, _) in enumerate(line):
                inside = LEFT <= x < LEFT + 240 and TEXT_TOP <= y < TEXT_TOP + 8 * ROWS
                if not inside and colour != background:
                    return False
        return True


class Terminal:
    def __init__(self, columns=COLUMNS):
        self.columns = columns
        self.font = WIDE if columns > COLUMNS else ASCII
        self.cells = [[0x20] * columns for _ in range(ROWS)]
        self.row = self.column = 0
        self.scrolled = 0           # lines that have left the top
        self.gone = []              # and what they had

    def new_line(self):
        if self.row + 1 < ROWS:
            self.row += 1
            return
        self.gone.append(self.cells.pop(0))
        self.cells.append([0x20] * self.columns)
        self.scrolled += 1

    def feed(self, data):
        for code in bytes(data):
            if code == 0x0D:
                self.column = 0
            elif code == 0x0A:
                self.new_line()
            elif code == 0x08:
                if self.column:
                    self.column -= 1
                    self.cells[self.row][self.column] = 0x20
            elif code == 0x0C:
                self.cells = [[0x20] * self.columns for _ in range(ROWS)]
                self.row = self.column = 0
            elif 0x20 <= code <= 0x7E:
                self.cells[self.row][self.column] = code
                self.column += 1
                if self.column == self.columns:
                    self.column = 0
                    self.new_line()

    def text(self):
        return ["".join(chr(code & 0x7F) for code in row) for row in self.cells]


def expected(terminal):
    """The 240 by 200 pixels a Terminal's screen should light. At the wide
    font a cell is its code, | REVERSED_WIDE if reversed."""
    lit = []
    which = getattr(terminal, "font", ASCII)
    for row in terminal.cells:
        for y in range(8):
            line = []
            for code in row:
                if which == WIDE:
                    bits = wide_glyph(code, bool(code & REVERSED_WIDE))[y]
                    line.extend(bool(bits & (0x80 >> x)) for x in range(3))
                else:
                    bits = glyph(code, which)[y]
                    line.extend(bool(bits & (0x80 >> x)) for x in range(6))
            lit.append(line[:240])
    return lit


def read_screen(ppu, wide=False):
    """The console's screen as text: each character the font's that has
    its pixels, '?' if none has; at 80 columns, the wide font's ASCII."""
    width, columns = (3, 80) if wide else (6, COLUMNS)
    shapes = {}
    for code in range(0x20, 0x7F):
        rows = wide_glyph(code) if wide else glyph(code)
        shape = tuple(bool(rows[y] & 0x80 >> x) for y in range(8) for x in range(width))
        shapes.setdefault(shape, chr(code))
    lit = ppu.lit()
    lines = []
    for row in range(ROWS):
        line = ""
        for column in range(columns):
            shape = tuple(lit[8 * row + y][width * column + x]
                          for y in range(8) for x in range(width))
            line += shapes.get(shape, "?")
        lines.append(line)
    return lines


def work_of(runs, which=p.NESP_TERM_FONT_UPPER):
    """What a batch's runs take of the console's vblank, in tiles, as
    WRITES counts it (docs/PROTOCOL.md, TERM); `which` the font the
    console draws from as the batch starts."""
    work = at = 0
    while at < len(runs):
        kind = runs[at]
        if kind == p.NESP_TERM_RUN_SCROLL:
            at += 2
        elif kind == p.NESP_TERM_RUN_CURSOR:
            at += 3
        elif kind == p.NESP_TERM_RUN_FONT:
            which = runs[at + 1]
            at += 2
        elif kind == p.NESP_TERM_RUN_STEP:
            work += p.NESP_TERM_WORK_STEP
            at += 2
        elif kind == p.NESP_TERM_RUN_EXRAM:
            at += 4 + runs[at + 3]
        elif kind == p.NESP_TERM_RUN_SPRITE:
            at += 6
        elif kind == p.NESP_TERM_RUN_SPRITES_OFF:
            at += 1
        elif kind == p.NESP_TERM_RUN_GROUP:
            at += 4
            size = group_bytes(which)
            for _ in range(runs[at - 1]):
                hows = runs[at + size - 5:at + size:2]
                work += 1 + sum(1 for how in hows if how & p.NESP_TERM_HOW_DRAW)
                at += size
        elif kind & KIND == p.NESP_TERM_RUN_FILL:
            work += -(-runs[at + 2] // p.NESP_TERM_WORK_FILL)
            at += 4
        else:
            work += -(-runs[at + 2] // p.NESP_TERM_WORK_COPY)
            at += 3 + runs[at + 2]
    return work


def differences(ppu, terminal, most=5):
    """Where the screen is not the terminal's, as text for a failure."""
    shown, wanted = ppu.lit(), expected(terminal)
    width = 3 if getattr(terminal, "font", ASCII) == WIDE else 6
    out = []
    for y in range(len(wanted)):
        for x in range(len(wanted[y])):
            if shown[y][x] != wanted[y][x]:
                out.append("row %d column %d (line %d of it): %s" % (
                    y // 8, x // width, y % 8, "lit, and should not be" if shown[y][x]
                    else "not lit"))
                break
        if len(out) >= most:
            break
    return out
