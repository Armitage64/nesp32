"""TERM's screen as a console's PPU shows it, and as it should look, for the
tests of the service (test_term.py) and of NESterm's ROM (apps/nesterm).

- Ppu applies a WRITES batch's runs to a PPU's memory, as the ROM's NMI
  does, and draws the picture from it: the ring scrolled, the top rows of
  text from the first pattern table and the rest from the second, each
  tile's colour from its square's palette.
- Terminal is the terminal as the firmware's is meant to be, to say what
  the screen should be: printable ASCII, CR, LF, backspace and form feed,
  40 by 25, wrapping and scrolling.
- expected() draws a Terminal's screen from the font's own text
  (apps/nesterm/fonts), which is not the firmware's C.
"""

import os
import sys

import nesp_proto as p

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..")
sys.path.insert(0, os.path.join(ROOT, "apps", "nesterm", "tools"))

import font  # noqa: E402

COLUMNS, ROWS = p.NESP_TERM_COLUMNS, p.NESP_TERM_ROWS
RING, TOP, SPLIT = p.NESP_TERM_RING, p.NESP_TERM_TOP, p.NESP_TERM_SPLIT
LEFT = 8                            # the text's first pixel across
TEXT_TOP = 8 * TOP                  # and its first line
SPLIT_LINE = 8 * (TOP + SPLIT)      # the first line from the second table
KIND = 0xC0
GLYPHS = font.load()


class Ppu:
    def __init__(self):
        self.vram = bytearray(0x4000)
        self.scroll = 0             # the ring's row at the top of the screen
        self.cursor = (0, 0xFF)     # the cursor sprite's X and Y, as OAM has them

    def write(self, address, value):
        address &= 0x3FFF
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

    def tile_values(self, table, tile, line):
        low = self.vram[table * 0x1000 + tile * 16 + line]
        high = self.vram[table * 0x1000 + tile * 16 + line + 8]
        return [(low >> (7 - bit) & 1) | (high >> (7 - bit) & 1) << 1 for bit in range(8)]

    def picture(self):
        """The 240 lines of 256 pixels, each (colour, value): value 0 to 3,
        what sprite 0's hit sees, and the colour from the palette."""
        lines = []
        for y in range(240):
            ring_line = (self.scroll * 8 + y) % 240
            row, fine = divmod(ring_line, 8)
            table = 0 if y < SPLIT_LINE else 1
            line = []
            for column in range(32):
                tile = self.vram[0x2000 + 32 * row + column]
                attribute = self.vram[0x23C0 + 8 * (row // 4) + column // 4]
                palette = attribute >> (4 * ((row % 4) // 2) + 2 * ((column % 4) // 2)) & 3
                for value in self.tile_values(table, tile, fine):
                    colour = self.vram[0x3F00 + (4 * palette + value if value else 0)]
                    line.append((colour, value))
            lines.append(line)
        return lines

    @property
    def background(self):
        return self.vram[0x3F00]

    @property
    def text_colour(self):
        return self.vram[0x3F01]

    def lit(self):
        """The text's 240 by 200 pixels, True for the text's colour."""
        picture = self.picture()
        return [[colour == self.text_colour for colour, _ in picture[TEXT_TOP + y][LEFT:LEFT + 240]]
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
    def __init__(self):
        self.cells = [[0x20] * COLUMNS for _ in range(ROWS)]
        self.row = self.column = 0
        self.scrolled = 0           # lines that have left the top

    def new_line(self):
        if self.row + 1 < ROWS:
            self.row += 1
            return
        self.cells.pop(0)
        self.cells.append([0x20] * COLUMNS)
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
                self.cells = [[0x20] * COLUMNS for _ in range(ROWS)]
                self.row = self.column = 0
            elif 0x20 <= code <= 0x7E:
                self.cells[self.row][self.column] = code
                self.column += 1
                if self.column == COLUMNS:
                    self.column = 0
                    self.new_line()

    def text(self):
        return ["".join(chr(code & 0x7F) for code in row) for row in self.cells]


def expected(terminal):
    """The 240 by 200 pixels a Terminal's screen should light."""
    lit = []
    for row in terminal.cells:
        for y in range(8):
            line = []
            for code in row:
                bits = GLYPHS[code & 0x7F][y] if code & 0x7F >= 0x20 else 0
                if code & 0x80:
                    bits ^= 0xFC
                line.extend(bool(bits & (0x80 >> x)) for x in range(6))
            lit.append(line)
    return lit


def differences(ppu, terminal, most=5):
    """Where the screen is not the terminal's, as text for a failure."""
    shown, wanted = ppu.lit(), expected(terminal)
    out = []
    for y in range(len(wanted)):
        for x in range(len(wanted[y])):
            if shown[y][x] != wanted[y][x]:
                out.append("row %d column %d (line %d of it): %s" % (
                    y // 8, x // 6, y % 8, "lit, and should not be" if shown[y][x]
                    else "not lit"))
                break
        if len(out) >= most:
            break
    return out
