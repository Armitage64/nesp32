"""The search screen's keyboard, as NESpedia and the jukebox lay it out
(nes/lib/keyboard.inc is the code that runs it), and the 5 x 7 font its
keys and field are in.

The keys are KEY_ROWS rows of KEY_COLUMNS, KEY_STEP tiles apart each way,
and under them a last row of two: the shift key, under the first column,
and the space bar, centered on the screen. Each key is in a 2 x 2 square of
tiles of its own, so that the one under the cursor is lit by giving its
square a palette of its own (`palette`), whose colour 1, the keys', the
ROM steps through PULSE.

A ROM's generator makes a Keyboard where it wants it on its screen and in
which nametable, has it put its keys on the screen (place), and writes
what keyboard.inc takes from it (include_lines) into its own include.
"""

SCREEN_COLUMNS = 32
ALT = 0x80                          # a font tile in the second colour
KEYS = ("1234567890", "QWERTYUIOP", "ASDFGHJKL-", "ZXCVBNM,.'")
KEY_STEP = 2
SPACE_TEXT = "SPACE"
# The shift key: an arrow, at a code of the font's own that no text uses.
SHIFT_CHAR = "\x7f"
CURSOR_CHAR = "_"
# The lit key's colour, white to blues and back.
PULSE = (0x30, 0x31, 0x21, 0x12, 0x21, 0x31)

# A 5 x 7 font, one row per byte, bit 4 leftmost.
FONT = {
    " ": "00 00 00 00 00 00 00", "!": "04 04 04 04 04 00 04",
    '"': "0A 0A 0A 00 00 00 00", "#": "0A 0A 1F 0A 1F 0A 0A",
    "$": "04 0F 14 0E 05 1E 04", "%": "18 19 02 04 08 13 03",
    "&": "0C 12 14 08 15 12 0D", "'": "04 04 08 00 00 00 00",
    "(": "02 04 08 08 08 04 02", ")": "08 04 02 02 02 04 08",
    "*": "00 04 15 0E 15 04 00", "+": "00 04 04 1F 04 04 00",
    ",": "00 00 00 00 0C 04 08", "-": "00 00 00 1F 00 00 00",
    ".": "00 00 00 00 00 0C 0C", "/": "00 01 02 04 08 10 00",
    "0": "0E 11 13 15 19 11 0E", "1": "04 0C 04 04 04 04 0E",
    "2": "0E 11 01 02 04 08 1F", "3": "1F 02 04 02 01 11 0E",
    "4": "02 06 0A 12 1F 02 02", "5": "1F 10 1E 01 01 11 0E",
    "6": "06 08 10 1E 11 11 0E", "7": "1F 01 02 04 08 08 08",
    "8": "0E 11 11 0E 11 11 0E", "9": "0E 11 11 0F 01 02 0C",
    ":": "00 0C 0C 00 0C 0C 00", ";": "00 0C 0C 00 0C 04 08",
    "<": "02 04 08 10 08 04 02", "=": "00 00 1F 00 1F 00 00",
    ">": "08 04 02 01 02 04 08", "?": "0E 11 01 02 04 00 04",
    "@": "0E 11 01 0D 15 15 0E", "A": "0E 11 11 1F 11 11 11",
    "B": "1E 11 11 1E 11 11 1E", "C": "0E 11 10 10 10 11 0E",
    "D": "1E 11 11 11 11 11 1E", "E": "1F 10 10 1E 10 10 1F",
    "F": "1F 10 10 1E 10 10 10", "G": "0E 11 10 17 11 11 0F",
    "H": "11 11 11 1F 11 11 11", "I": "0E 04 04 04 04 04 0E",
    "J": "07 02 02 02 02 12 0C", "K": "11 12 14 18 14 12 11",
    "L": "10 10 10 10 10 10 1F", "M": "11 1B 15 15 11 11 11",
    "N": "11 19 15 13 11 11 11", "O": "0E 11 11 11 11 11 0E",
    "P": "1E 11 11 1E 10 10 10", "Q": "0E 11 11 11 15 12 0D",
    "R": "1E 11 11 1E 14 12 11", "S": "0F 10 10 0E 01 01 1E",
    "T": "1F 04 04 04 04 04 04", "U": "11 11 11 11 11 11 0E",
    "V": "11 11 11 11 11 0A 04", "W": "11 11 11 15 15 1B 11",
    "X": "11 11 0A 04 0A 11 11", "Y": "11 11 0A 04 04 04 04",
    "Z": "1F 01 02 04 08 10 1F", "[": "0E 08 08 08 08 08 0E",
    "\\": "00 10 08 04 02 01 00", "]": "0E 02 02 02 02 02 0E",
    "^": "04 0A 11 00 00 00 00", "_": "00 00 00 00 00 00 1F",
    "`": "08 04 02 00 00 00 00", "a": "00 00 0E 01 0F 11 0F",
    "b": "10 10 16 19 11 11 1E", "c": "00 00 0E 10 10 11 0E",
    "d": "01 01 0D 13 11 11 0F", "e": "00 00 0E 11 1F 10 0E",
    "f": "06 09 08 1C 08 08 08", "g": "00 00 0F 11 0F 01 0E",
    "h": "10 10 16 19 11 11 11", "i": "04 00 0C 04 04 04 0E",
    "j": "02 00 06 02 02 12 0C", "k": "10 10 12 14 18 14 12",
    "l": "0C 04 04 04 04 04 0E", "m": "00 00 1A 15 15 11 11",
    "n": "00 00 16 19 11 11 11", "o": "00 00 0E 11 11 11 0E",
    "p": "00 00 1E 11 1E 10 10", "q": "00 00 0D 13 0F 01 01",
    "r": "00 00 16 19 10 10 10", "s": "00 00 0E 10 0E 01 1E",
    "t": "08 08 1C 08 08 09 06", "u": "00 00 11 11 11 13 0D",
    "v": "00 00 11 11 11 0A 04", "w": "00 00 11 11 15 15 0A",
    "x": "00 00 11 0A 04 0A 11", "y": "00 00 11 11 0F 01 0E",
    "z": "00 00 1F 02 04 08 1F", "{": "02 04 04 08 04 04 02",
    "|": "04 04 04 04 04 04 04", "}": "08 04 04 02 04 04 08",
    "~": "00 00 08 15 02 00 00", SHIFT_CHAR: "04 0A 11 1B 0A 0A 0E",
}


def glyph(char):
    """A character as 7 rows of 5 pixels (0 or 1)."""
    rows = [int(value, 16) for value in FONT.get(char, FONT["?"]).split()]
    return [[(row >> (4 - x)) & 1 for x in range(5)] for row in rows]


def attribute_cell(column, row):
    """(index of the attribute byte, shift of the palette in it) for the
    2 x 2 square of tiles a tile is in."""
    return (row // 4) * 8 + column // 4, ((row // 2) % 2) * 4 + ((column // 2) % 2) * 2


class Keyboard:
    """A keyboard on a screen: its first key at (key_column, key_row), the
    field of query_max characters at (field_column, field_row) and the
    status line, `columns` wide, at (status_column, status_row), all in the
    nametable at `nametable`, whose square palette `palette` lights a key."""

    def __init__(self, key_column, key_row, field_column, field_row, status_column,
                 status_row, columns, query_max, default_query, palette, nametable):
        self.key_column0, self.key_row = key_column, key_row
        self.field_column, self.field_row = field_column, field_row
        self.status_column, self.status_row = status_column, status_row
        self.columns, self.query_max = columns, query_max
        self.default_query = default_query
        self.palette = palette
        self.nametable = nametable
        self.attributes = nametable + 0x3C0
        self.space_row = key_row + KEY_STEP * len(KEYS)
        self.space_column = (SCREEN_COLUMNS - len(SPACE_TEXT)) // 2

    def key_column(self, index):
        return self.key_column0 + KEY_STEP * index

    def address(self, column, row):
        return self.nametable + 32 * row + column

    def place(self, put, text):
        """The keys onto a screen: put(column, row, tile) for each, and
        text(column, row, text, alt) for the space bar."""
        for row, keys in enumerate(KEYS):
            for index, char in enumerate(keys):
                put(self.key_column(index), self.key_row + KEY_STEP * row, ord(char) | ALT)
        put(self.key_column(0), self.space_row, ord(SHIFT_CHAR) | ALT)
        text(self.space_column, self.space_row, SPACE_TEXT, True)

    def field_text(self, query):
        """The field as the ROM draws it: the text, a cursor if there is
        room, and spaces."""
        text = query + (CURSOR_CHAR if len(query) < self.query_max else "")
        return text.ljust(self.query_max)

    def key_attribute(self, row, index):
        """(attribute byte's index, its value with the key lit) for a key."""
        byte, shift = attribute_cell(self.key_column(index), self.key_row + KEY_STEP * row)
        return byte, self.palette << shift

    def shift_attribute(self):
        """(attribute byte's index, its value with the shift key lit)."""
        byte, shift = attribute_cell(self.key_column(0), self.space_row)
        return byte, self.palette << shift

    def space_attributes(self):
        """(first attribute byte's index, the values with the space bar lit)."""
        values = {}
        for column in range(self.space_column, self.space_column + len(SPACE_TEXT)):
            byte, shift = attribute_cell(column, self.space_row)
            values[byte] = values.get(byte, 0) | self.palette << shift
        first = min(values)
        if sorted(values) != list(range(first, first + len(values))):
            raise ValueError("the space bar's attribute bytes are not in a row")
        return first, [values[byte] for byte in sorted(values)]

    def check_squares(self):
        """No two keys share a square, and nothing else is in one."""
        squares = [attribute_cell(self.key_column(index), self.key_row + KEY_STEP * row)
                   for row in range(len(KEYS)) for index in range(len(KEYS[0]))]
        squares.append(attribute_cell(self.key_column(0), self.space_row))
        squares += [attribute_cell(column, self.space_row)
                    for column in range(self.space_column,
                                        self.space_column + len(SPACE_TEXT), 2)]
        if len(set(squares)) != len(squares):
            raise ValueError("two keys share an attribute square")

    def constants(self, constant):
        """keyboard.inc's numbers, through constant(name, value, note)."""
        self.check_squares()
        constant("COLUMNS", self.columns, "characters in the status line")
        constant("QUERY_MAX", self.query_max)
        constant("ALT", "$%02X" % ALT, "a character in the second colour")
        constant("FIELD_ADDR", "$%04X" % self.address(self.field_column, self.field_row))
        constant("KB_STATUS_ADDR", "$%04X" % self.address(self.status_column, self.status_row))
        constant("KEY_ROWS", len(KEYS), "rows of keys; the space bar is the row after")
        constant("KEY_COLUMNS", len(KEYS[0]))
        constant("KEY_STEP", KEY_STEP)
        constant("SPACE_LENGTH", len(SPACE_TEXT))
        constant("CURSOR_CHAR", "'%s'" % CURSOR_CHAR)

    def row_tables(self):
        """The first tile of each row of keys, and of the space bar; the
        keys' characters, and the space bar's."""
        firsts = ["$%04X" % self.address(self.key_column0, self.key_row + KEY_STEP * row)
                  for row in range(len(KEYS))]
        firsts.append("$%04X" % self.address(self.space_column, self.space_row))
        return ["key_row_lo: .lobytes " + ", ".join(firsts),
                "key_row_hi: .hibytes " + ", ".join(firsts),
                "key_chars:  .byte " + ", ".join('"%s"' % keys for keys in KEYS),
                'space_text: .byte "%s"' % SPACE_TEXT]

    def light_tables(self, pulse_address):
        """Lighting a key: the attribute byte its square is in and what to
        write there, the pulse's colours and where they go, and the field's
        words where there is no keyboard to type with."""
        keys = [(row, index) for row in range(len(KEYS)) for index in range(len(KEYS[0]))]
        return [
            "", "; Lighting a key: the attribute byte its square is in, and what to",
            "; write there. All other squares of the keyboard are palette 0.",
            "KEY_ATTR_HI = $%02X" % (self.attributes >> 8),
            "key_attr_lo: .byte " + ", ".join(
                "$%02X" % ((self.attributes + self.key_attribute(*key)[0]) & 0xFF)
                for key in keys),
            "key_attr_on: .byte " + ", ".join(
                "$%02X" % self.key_attribute(*key)[1] for key in keys),
            "SHIFT_ATTR = $%04X" % (self.attributes + self.shift_attribute()[0]),
            "SHIFT_ATTR_ON = $%02X" % self.shift_attribute()[1],
            "SPACE_ATTR = $%04X" % (self.attributes + self.space_attributes()[0]),
            "SPACE_ATTRS = %d" % len(self.space_attributes()[1]),
            "space_attr_on: .byte " + ", ".join(
                "$%02X" % v for v in self.space_attributes()[1]),
            "PULSE_ADDR = $%04X" % pulse_address,
            "PULSE_STEPS = %d" % len(PULSE),
            "pulse_colors: .byte " + ", ".join("$%02X" % color for color in PULSE),
            'default_query: .byte "%s"' % self.default_query,
            "DEFAULT_LENGTH = %d" % len(self.default_query)]
