"""TERM's terminal in PETSCII: what a C64's screen editor does with each
byte, the keyboard's keys as a C64's, and the screen codes drawn from the
console's font."""

import nesp_proto as p
import pytest
from term_ppu import COLUMNS, ROWS, differences
from test_term import Console

TERM = p.NESP_SVC_TERM
PETSCII = 0
REVERSED = p.NESP_TERM_REVERSED
GRAPHIC = 0x7F                      # the placeholder font's sign for a graphic

RVS_ON, RVS_OFF = 0x12, 0x92
LOWER, UPPER = 0x0E, 0x8E
DOWN, UP, RIGHT, LEFT = 0x11, 0x91, 0x1D, 0x9D
HOME, CLR, DEL, INST = 0x13, 0x93, 0x14, 0x94
RETURN = 0x0D


@pytest.fixture
def term(stick):
    stick.term_demo(0)
    stick.term_settings_first(False)     # the terminal at once, not the settings
    stick.term_emulation(PETSCII)
    assert stick.hello(services=[TERM]).ok
    return stick


def screen_code(code):
    """A C64's: the screen code CHROUT puts for a printable PETSCII byte."""
    if 0x20 <= code < 0x40:
        return code
    if 0x40 <= code < 0x60:
        return code - 0x40
    if 0x60 <= code < 0x80:
        return code - 0x20
    if 0xA0 <= code < 0xC0:
        return code - 0x40
    if 0xC0 <= code < 0xFF:
        return code - 0x80
    if code == 0xFF:
        return 0x5E
    return None


def font_code(cell, lower):
    """ASCII's code for a screen code, to read a screen as text: a graphic
    is GRAPHIC."""
    code, reversed_ = cell & 0x7F, cell & REVERSED
    if code == 0:
        ascii_ = ord("@")
    elif code <= 26:
        ascii_ = ord("a" if lower else "A") + code - 1
    elif code < 0x20:
        ascii_ = ord("[\\]^_"[code - 27])
    elif code < 0x40:
        ascii_ = code
    elif lower and 0x41 <= code <= 0x5A:
        ascii_ = ord("A") + code - 0x41
    else:
        ascii_ = GRAPHIC
    return ascii_ | reversed_


def petscii(text):
    """Text as a C64 types it: small letters $41-$5A, capitals $C1-$DA."""
    out = bytearray()
    for ch in text:
        if "a" <= ch <= "z":
            out.append(ord(ch) - 0x20)
        elif "A" <= ch <= "Z":
            out.append(ord(ch) + 0x80)
        else:
            out.append(ord(ch))
    return bytes(out)


class Shown:
    """The nesp32's terminal as the console should show it: its cells in
    the font's codes, for term_ppu's expected()."""

    def __init__(self, stick):
        cells, self.row, self.column, self.lower, self.reversed = stick.term_screen()
        self.screen_codes = self.cells = cells
        self.font = p.NESP_TERM_FONT_LOWER if self.lower else p.NESP_TERM_FONT_UPPER

    def text(self, row):
        """A row as text: the letters, digits and signs as ASCII has them,
        a graphic as GRAPHIC."""
        return "".join(chr(font_code(cell, self.lower) & 0x7F) for cell in self.cells[row])


def test_the_upper_case_set_and_the_lower(term):
    term.term_feed(petscii("Hello, BBS!"))
    shown = Shown(term)
    assert shown.screen_codes[0][:5] == [0x48, 0x05, 0x0C, 0x0C, 0x0F]
    assert shown.text(0).startswith("\x7fELLO, \x7f\x7f\x7f!")   # capitals are graphics
    term.term_feed(bytes([LOWER]))
    shown = Shown(term)
    assert shown.lower and shown.text(0).startswith("Hello, BBS!")
    term.term_feed(bytes([UPPER]))
    assert not Shown(term).lower


def test_every_printable_byte_puts_its_screen_code(term):
    printable = [code for code in range(256) if screen_code(code) is not None]
    for start in range(0, len(printable), 30):
        chunk = printable[start:start + 30]
        term.term_feed(bytes([CLR]) + bytes(chunk))
        shown = Shown(term)
        assert shown.screen_codes[0][:len(chunk)] == [screen_code(code) for code in chunk]


def test_control_codes_print_nothing(term):
    colours = [0x90, 0x05, 0x1C, 0x9F, 0x9C, 0x1E, 0x1F, 0x9E,
               0x81, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9A, 0x9B]
    term.term_feed(bytes(colours) + bytes([0x00, 0x07, 0x0A, 0x03, 0x80, 0x8F]) + b"A")
    shown = Shown(term)
    assert shown.screen_codes[0][:2] == [0x01, 0x20] and shown.column == 1


def test_reversed_until_rvs_off_or_return(term):
    term.term_feed(bytes([RVS_ON]) + b"AB" + bytes([RVS_OFF]) + b"C"
                   + bytes([RVS_ON]) + b"D" + bytes([RETURN]) + b"E")
    shown = Shown(term)
    assert shown.screen_codes[0][:4] == [0x81, 0x82, 0x03, 0x84]
    assert shown.screen_codes[1][0] == 0x05


def test_the_cursor_moves(term):
    term.term_feed(bytes([DOWN, DOWN, RIGHT, RIGHT, RIGHT]) + b"A" + bytes([UP]) + b"B"
                   + bytes([LEFT, LEFT, LEFT]) + b"C")
    shown = Shown(term)
    assert shown.screen_codes[2][3] == 0x01
    assert shown.screen_codes[1][4] == 0x02
    assert shown.screen_codes[1][2] == 0x03
    term.term_feed(bytes([HOME]) + b"D")
    shown = Shown(term)
    assert shown.screen_codes[0][0] == 0x04 and (shown.row, shown.column) == (0, 1)
    term.term_feed(bytes([CLR]))
    shown = Shown(term)
    assert all(cell == 0x20 for line in shown.screen_codes for cell in line)
    assert (shown.row, shown.column) == (0, 0)


def test_left_and_right_go_round_the_line_ends(term):
    term.term_feed(bytes([DOWN, LEFT]))
    shown = Shown(term)
    assert (shown.row, shown.column) == (0, COLUMNS - 1)
    term.term_feed(bytes([RIGHT]))
    shown = Shown(term)
    assert (shown.row, shown.column) == (1, 0)
    term.term_feed(bytes([HOME, UP, LEFT]))
    shown = Shown(term)
    assert (shown.row, shown.column) == (0, 0)


def test_del_closes_the_line_up_and_inst_opens_it(term):
    term.term_feed(b"ABCDE" + bytes([LEFT, LEFT, DEL]))
    shown = Shown(term)
    assert shown.screen_codes[0][:5] == [1, 2, 4, 5, 0x20] and shown.column == 2
    term.term_feed(bytes([INST]))
    shown = Shown(term)
    assert shown.screen_codes[0][:5] == [1, 2, 0x20, 4, 5] and shown.column == 2
    term.term_feed(bytes([HOME, DOWN, DEL]))      # at a line's start: the last of the one above
    shown = Shown(term)
    assert (shown.row, shown.column) == (0, COLUMNS - 1)


def test_the_lock_is_the_keyboards_alone(term):
    """On a C64, $08 stops Shift and Commodore changing the set, and $0E and
    $8E change it all the same: a BBS sends the lock, then its art in the
    set the art wants. (Taken as a lock of both, a BBS's art showed in the
    wrong set on the MiSTer, 2026-12-10.)"""
    term.term_feed(bytes([0x08, LOWER]))
    assert Shown(term).lower
    term.term_feed(bytes([UPPER]))
    assert not Shown(term).lower
    term.term_feed(bytes([0x09, LOWER]))
    assert Shown(term).lower


def test_a_connection_starts_in_upper_case_and_graphics(term):
    term.term_feed(bytes([LOWER]))
    assert term.term_connect("bbs.example", 23)
    assert not Shown(term).lower


def test_lines_wrap_at_the_40th_column_and_the_screen_scrolls(term):
    term.term_feed(b"A" * (COLUMNS + 1))
    shown = Shown(term)
    assert (shown.row, shown.column) == (1, 1)
    term.term_feed(bytes([CLR]) + b"B" + bytes([RETURN]) * ROWS + b"C")
    shown = Shown(term)
    assert shown.row == ROWS - 1 and shown.screen_codes[ROWS - 1][0] == 0x03
    assert all(cell == 0x20 for cell in shown.screen_codes[0])     # B scrolled off


def test_the_console_shows_the_screen_codes_and_redraws_a_change_of_set(term):
    console = Console(term)
    console.settle()
    text = (petscii("Welcome to the BBS!") + bytes([RETURN, RVS_ON]) + petscii("Menu")
            + bytes([RVS_OFF, RETURN]) + bytes(range(0xA0, 0xC0)) + bytes([RETURN]))
    term.term_feed(text)
    console.settle()
    assert differences(console.ppu, Shown(term)) == []
    term.term_feed(bytes([LOWER]))
    console.settle()
    assert differences(console.ppu, Shown(term)) == []
    from term_ppu import read_screen
    assert read_screen(console.ppu)[0].startswith("Welcome to the BBS!")


def test_a_c64s_keys(term):
    key = term.term_petscii_key
    assert key(ord("a")) == 0x41 and key(ord("A")) == 0xC1
    assert key(ord("1")) == 0x31 and key(ord("@")) == 0x40
    assert key(p.NESP_KEY_ENTER) == RETURN
    assert key(p.NESP_KEY_BACKSPACE) == DEL and key(p.NESP_KEY_INSERT) == INST
    assert [key(k) for k in (p.NESP_KEY_UP, p.NESP_KEY_DOWN, p.NESP_KEY_LEFT,
                             p.NESP_KEY_RIGHT)] == [UP, DOWN, LEFT, RIGHT]
    assert key(p.NESP_KEY_HOME) == HOME and key(p.NESP_KEY_SHIFT_HOME) == CLR
    assert key(p.NESP_KEY_ESCAPE) == 0x03
    assert [key(k) for k in (p.NESP_KEY_F1, p.NESP_KEY_F3, p.NESP_KEY_F5, p.NESP_KEY_F7,
                             p.NESP_KEY_F2, p.NESP_KEY_F4, p.NESP_KEY_F6, p.NESP_KEY_F8)] \
        == [0x85, 0x86, 0x87, 0x88, 0x89, 0x8A, 0x8B, 0x8C]
    assert [key(ord(d), ctrl=True) for d in "12345678"] \
        == [0x90, 0x05, 0x1C, 0x9F, 0x9C, 0x1E, 0x1F, 0x9E]
    assert [key(ord(d), alt=True) for d in "12345678"] \
        == [0x81, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9A, 0x9B]
    assert key(ord("9"), ctrl=True) == RVS_ON and key(ord("0"), ctrl=True) == RVS_OFF
    assert key(ord("c"), ctrl=True) == 0x03
    assert key(ord("a"), alt=True) == 0xB0 and key(ord("Z"), alt=True) == 0xAD
    assert sorted(key(ord(ch), alt=True) for ch in "abcdefghijklmnopqrstuvwxyz") \
        == sorted(set(key(ord(ch), alt=True) for ch in "abcdefghijklmnopqrstuvwxyz"))
    assert [key(ord(ch)) for ch in "`{|}~"] == [0] * 5


def test_what_is_typed_comes_to_the_screen_as_a_c64s(term):
    term.kbd_type(b"hi" + bytes((p.NESP_KEY_ENTER,)) + b"OK"
                  + bytes((p.NESP_KEY_WITH_CTRL,)) + b"9" + b"x")
    term.tick(1000)
    shown = Shown(term)
    assert shown.screen_codes[0][:2] == [0x08, 0x09]
    assert shown.screen_codes[1][:3] == [0x4F, 0x4B, 0x18 | REVERSED]


def test_the_demo_types_in_lower_case(stick):
    stick.term_demo(240)
    stick.term_settings_first(False)     # the terminal at once, not the settings
    stick.term_emulation(PETSCII)
    assert stick.hello(services=[TERM]).ok
    for frame in range(30):
        stick.tick(1000 + frame * 1000 // 60)
    shown = Shown(stick)
    assert shown.lower and shown.text(0).startswith("NESterm on a nesp32")
