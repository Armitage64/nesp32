"""TERM at 80 columns: ASCII/80 and ANSI/80, drawn in the wide font (CP437
in 3 by 8, groups of 8 characters) in one colour; ANSI's sequences, its
colours drawn as light and dark, its answers to the server, its keys, and
telnet's size and type."""

import random

import nesp_proto as p
import pytest
from term_bbs import DO, IAC, NAWS, SB, TTYPE, WILL, Bbs
from term_ppu import (REVERSED_WIDE, ROWS, SPRITE_PAGE, WIDE, Terminal, differences, read_screen,
                      wide_glyph)
from test_term import Console

TERM = p.NESP_SVC_TERM
PETSCII, ASCII, ASCII80, ANSI80 = 0, 1, 2, 3
ONLINE = 2
ESC = b"\x1b"


def csi(text):
    return ESC + b"[" + text.encode()


def start(stick, emulation):
    stick.term_demo(0)
    stick.term_settings_first(False)
    stick.term_emulation(emulation)
    assert stick.hello(services=[TERM]).ok
    return stick


@pytest.fixture
def ascii80(stick):
    return start(stick, ASCII80)


@pytest.fixture
def ansi(stick):
    return start(stick, ANSI80)


class Shown:
    """The nesp32's 80-column terminal as the console should show it: each
    cell its code as drawn, | REVERSED_WIDE if reversed (term.c's
    wide_cell), for term_ppu's expected()."""

    font = WIDE

    def __init__(self, stick):
        cells, colours, self.row, self.column, self.wrap_waits = stick.term_wide()
        self.codes = cells
        self.colours = colours
        self.cells = [[drawn(code, colour) for code, colour in zip(row, colour_row)]
                      for row, colour_row in zip(cells, colours)]

    def text(self, row):
        return "".join(chr(code) if 0x20 <= code < 0x7F else "?" for code in self.codes[row])


BRIGHTNESS = [0, 51, 100, 101, 19, 70, 119, 170, 85, 136, 185, 236, 104, 155, 204, 255]


def drawn(code, attr):
    """An ANSI cell as it is drawn in one colour: lit in the brighter of
    its two colours (term.c's wide_cell)."""
    fg, bg = BRIGHTNESS[attr & 15], BRIGHTNESS[(attr >> 4) & 7]
    if fg == bg:
        return 0x20 | (REVERSED_WIDE if bg >= 64 else 0)
    return code | (REVERSED_WIDE if bg > fg else 0)


# --- ASCII/80 --------------------------------------------------------------------------

def test_ascii80_draws_80_columns_in_the_wide_font(ascii80):
    console = Console(ascii80)
    terminal = Terminal(80)
    text = b"The quick brown fox jumps over the lazy dog. " * 3 + b"\r\nAnd a second line.\r\n"
    ascii80.term_feed(text)
    terminal.feed(text)
    console.settle()
    assert console.ppu.font == WIDE
    assert differences(console.ppu, terminal) == []
    assert read_screen(console.ppu, wide=True)[0] == terminal.text()[0]
    # The cursor, 3 pixels wide, under the next character.
    assert console.ppu.cursor == (8 + 3 * terminal.column, 8 * (2 + terminal.row) - 1)
    cursor = console.ppu.chr[SPRITE_PAGE * 0x1000 + 0xFF * 16:SPRITE_PAGE * 0x1000 + 0x100 * 16]
    assert list(cursor) == [0xE0] * 16


def test_ascii80_a_screen_of_text_scrolled(ascii80):
    console = Console(ascii80)
    terminal = Terminal(80)
    rng = random.Random(80)
    text = b""
    for _ in range(40):
        line = bytes(rng.choice(b"abcdefghijklmnopqrstuvwxyz ABCDEFGHIJ.,:;0123456789")
                     for _ in range(rng.randrange(1, 81)))
        text += line + b"\r\n"
    ascii80.term_feed(text)
    terminal.feed(text)
    frames = console.settle(most=4000)
    assert differences(console.ppu, terminal) == []
    assert frames < 4000


def test_a_full_screen_of_80_columns_how_fast(ascii80):
    console = Console(ascii80)
    terminal = Terminal(80)
    rng = random.Random(1)
    text = b"".join(bytes(rng.randrange(0x21, 0x7F) for _ in range(80)) for _ in range(ROWS))
    ascii80.term_feed(text[:-1])
    terminal.feed(text[:-1])
    frames = console.settle(most=4000)
    assert differences(console.ppu, terminal) == []
    # 250 groups of 15 bytes, two a batch of 36 (some 125 frames).
    assert frames < 200, frames


# --- ANSI/80 ----------------------------------------------------------------------------

def test_ansi_cursor_addressing_and_erasing(ansi):
    ansi.term_feed(csi("2J") + csi("5;10H") + b"Hello" + csi("1;1H") + b"Top")
    shown = Shown(ansi)
    assert shown.text(4)[9:14] == "Hello"
    assert shown.text(0).startswith("Top")
    assert (shown.row, shown.column) == (0, 3)
    ansi.term_feed(csi("5;12H") + csi("K"))
    assert Shown(ansi).text(4)[9:14] == "He   "
    ansi.term_feed(csi("1;2H") + csi("1K"))      # to the cursor, the cursor's too
    assert Shown(ansi).text(0).startswith("  p")
    ansi.term_feed(b"\r\nX" + csi("A") + csi("C") + csi("2D") + b"Y")
    shown = Shown(ansi)
    assert (shown.row, shown.column) == (0, 1)
    assert shown.text(0)[0] == "Y" and shown.text(1)[0] == "X"
    ansi.term_feed(csi("s") + csi("20;70H") + b"Z" + csi("u") + b"W")
    shown = Shown(ansi)
    assert shown.text(19)[69] == "Z" and shown.text(0)[1] == "W"


def test_ansi_a_line_of_80_then_cr_lf_leaves_no_blank_line(ansi):
    ansi.term_feed(b"x" * 80)
    shown = Shown(ansi)
    assert (shown.row, shown.column, shown.wrap_waits) == (0, 79, True)
    ansi.term_feed(b"\r\nnext")
    shown = Shown(ansi)
    assert shown.text(1).startswith("next")
    ansi.term_feed(b"\r\n" + b"y" * 80 + b"z")     # the 81st wraps
    shown = Shown(ansi)
    assert shown.text(2) == "y" * 80 and shown.text(3).startswith("z")


def test_ansi_colours_as_light_and_dark(ansi):
    console = Console(ansi)
    ansi.term_feed(csi("0;37;44m") + b"white on blue " + csi("30;46m") + b"black on cyan "
                   + csi("0;7m") + b"reversed " + csi("0;37;47m") + b"same " + csi("0;34;44m")
                   + b"dark " + csi("0m") + b"plain")
    console.settle()
    shown = Shown(ansi)
    row = shown.cells[0]
    assert not row[0] & REVERSED_WIDE                   # white text lit
    assert row[14] & REVERSED_WIDE                      # cyan brighter: the background lit
    assert row[28] & REVERSED_WIDE                      # reversed
    assert row[37] == 0x20 | REVERSED_WIDE              # white on white: lit all over
    assert row[42] == 0x20                              # blue on blue: blank
    assert not row[47] & REVERSED_WIDE
    assert differences(console.ppu, shown) == []


def test_ansi_erasing_takes_the_background(ansi):
    console = Console(ansi)
    ansi.term_feed(csi("47m") + csi("2J") + csi("30m") + b"status bar")
    console.settle()
    shown = Shown(ansi)
    assert all(cell & REVERSED_WIDE for cell in shown.cells[5])     # blank, lit grey
    assert differences(console.ppu, shown) == []


def test_ansi_lines_and_characters_inserted_and_deleted(ansi):
    ansi.term_feed(b"one\r\ntwo\r\nthree" + csi("2;1H") + csi("L"))
    shown = Shown(ansi)
    assert [shown.text(row)[:5] for row in range(4)] == ["one  ", "     ", "two  ", "three"]
    ansi.term_feed(csi("M"))
    shown = Shown(ansi)
    assert [shown.text(row)[:5] for row in range(3)] == ["one  ", "two  ", "three"]
    ansi.term_feed(csi("1;1H") + csi("2P"))
    assert Shown(ansi).text(0).startswith("e ")
    ansi.term_feed(csi("2@"))
    assert Shown(ansi).text(0).startswith("  e")
    ansi.term_feed(csi("2;1H") + csi("2X"))
    assert Shown(ansi).text(1).startswith("  o")


def test_ansi_terminfos_column_row_and_repeat(ansi):
    """What terminfo's "ansi" has and ncurses uses for a dialog's box: a
    column (hpa, CSI G), a row (vpa, CSI d), the last character again (rep,
    CSI b), as dpkg-reconfigure's dialogs draw them."""
    ansi.term_feed(csi("3;1H") + bytes([0xDA, 0xC4]) + csi("17b") + bytes([0xBF]))
    ansi.term_feed(csi("4d") + csi("1G") + bytes([0xB3]) + csi("20G") + bytes([0xB3]))
    ansi.term_feed(csi("5;1H") + bytes([0xC0, 0xC4]) + csi("17b") + bytes([0xD9]))
    shown = Shown(ansi)
    assert shown.codes[2][:20] == [0xDA] + [0xC4] * 18 + [0xBF]
    assert shown.codes[3][0] == 0xB3 and shown.codes[3][19] == 0xB3
    assert shown.codes[3][1:19] == [0x20] * 18
    assert shown.codes[4][:20] == [0xC0] + [0xC4] * 18 + [0xD9]
    ansi.term_feed(csi("1;1H") + b"x" + csi("200b"))    # to the end, and on to the next
    shown = Shown(ansi)
    assert shown.codes[0] == [ord("x")] * 80 and shown.codes[1][:121 - 80] == [ord("x")] * 41
    # Back a tab stop: 19 to 16, then from 17 back two, to 8.
    ansi.term_feed(csi("6;20H") + csi("Z") + b"a" + csi("2Z") + b"b")
    assert Shown(ansi).text(5)[:17] == " " * 8 + "b" + " " * 7 + "a"


def test_ansi_terminfos_scrolling_up_and_down(ansi):
    ansi.term_feed(csi("2J") + b"one\r\ntwo\r\nthree" + csi("2;2H") + csi("S"))
    shown = Shown(ansi)
    assert [shown.text(row)[:5] for row in range(3)] == ["two  ", "three", "     "]
    assert (shown.row, shown.column) == (1, 1)              # the cursor stays
    ansi.term_feed(csi("2T"))
    shown = Shown(ansi)
    assert [shown.text(row)[:5] for row in range(4)] == ["     ", "     ", "two  ", "three"]


def test_ansi_cp437_and_its_graphics(ansi):
    console = Console(ansi)
    art = bytes([0xC9, 0xCD, 0xCD, 0xBB, 0x0D, 0x0A, 0xBA, 0xB0, 0xDB, 0xBA, 0x03, 0x0D, 0x0A,
                 0xC8, 0xCD, 0xCD, 0xBC])
    ansi.term_feed(art)
    console.settle()
    shown = Shown(ansi)
    assert shown.codes[0][:4] == [0xC9, 0xCD, 0xCD, 0xBB]
    assert shown.codes[1][:5] == [0xBA, 0xB0, 0xDB, 0xBA, 0x03]    # a heart, $03, drawn
    assert differences(console.ppu, shown) == []


def test_ansi_sequences_across_feeds_and_the_unknown(ansi):
    for byte in csi("3;4H") + b"a" + ESC + b"[?25l" + csi("1;3r") + b"b":
        ansi.term_feed(bytes([byte]))
    shown = Shown(ansi)
    assert shown.text(2)[3:5] == "ab"


@pytest.mark.parametrize("sequence", [
    ESC + b"]0;user@host: ~\x07",                   # a title, as bash's prompt sets it
    ESC + b"]2;a title\x1b\\",                      # ended by ST
    ESC + b"]8;;https://example.com\x1b\\",         # a link's start
    ESC + b"P+q544e\x1b\\",                         # DCS: a question vim asks
    ESC + b"_an application's\x1b\\",
    ESC + b"(B",                                    # a character set chosen
    ESC + b")0",
    ESC + b"#8",
    ESC + b"%G",
])
def test_ansi_strings_and_escapes_with_intermediates_draw_nothing(ansi, sequence):
    ansi.term_feed(b"a" + sequence + b"b")
    shown = Shown(ansi)
    assert shown.text(0).startswith("ab ")
    assert (shown.row, shown.column) == (0, 2)


def test_ansi_a_title_in_pieces_and_one_ended_by_another_sequence(ansi):
    for byte in b"$ " + ESC + b"]0;user@host: ~" + ESC + b"[1mx":
        ansi.term_feed(bytes([byte]))
    shown = Shown(ansi)
    assert shown.text(0).startswith("$ x")
    assert shown.colours[0][2] != shown.colours[0][0]  # the bold after the title was taken


def test_ansi_a_string_given_up_by_can(ansi):
    ansi.term_feed(ESC + b"]0;never ended\x18after")
    assert Shown(ansi).text(0).startswith("after")


def online(stick):
    bbs = Bbs(stick)
    assert stick.term_connect("bbs.example", 23)
    bbs.tick()
    bbs.answer()
    bbs.tick()
    assert stick.term_link == ONLINE
    return bbs


def test_ansi_tells_telnet_80_by_25_and_ansi(ansi):
    bbs = online(ansi)
    bbs.take_heard()
    bbs.command(DO, NAWS)
    bbs.command(DO, TTYPE)
    bbs.command(SB, TTYPE, 1, IAC, 0xF0)
    bbs.tick()
    heard = bbs.take_heard()
    assert (SB, bytes([NAWS, 0, 80, 0, 25])) in heard
    assert (WILL, TTYPE) in heard and (SB, bytes([TTYPE, 0]) + b"ANSI") in heard


def test_ansi_answers_where_its_cursor_is(ansi):
    bbs = online(ansi)
    bbs.typed.clear()
    bbs.send(csi("2J") + csi("10;20H") + csi("6n"))
    bbs.tick(3)
    assert bytes(bbs.typed) == b"\x1b[10;20R"


def test_ansi_keys_send_vt100s_sequences(ansi):
    bbs = online(ansi)
    bbs.typed.clear()
    ansi.kbd_type(bytes((p.NESP_KEY_UP, p.NESP_KEY_LEFT, p.NESP_KEY_HOME, p.NESP_KEY_F1,
                         p.NESP_KEY_DELETE)) + b"a")
    bbs.tick()
    assert bytes(bbs.typed) == b"\x1b[A\x1b[D\x1b[H\x1bOP\x1b[3~a"


@pytest.mark.parametrize("emulation, delete", [(ASCII, b"\x7f"), (ASCII80, b"\x7f"),
                                               (ANSI80, b"\x1b[3~")])
def test_backspace_sends_del_as_linux_wants(stick, emulation, delete):
    bbs = online(start(stick, emulation))
    bbs.typed.clear()
    stick.kbd_type(bytes((p.NESP_KEY_BACKSPACE, p.NESP_KEY_DELETE)) + b"a")
    bbs.tick()
    assert bytes(bbs.typed) == b"\x7f" + delete + b"a"


def test_the_glyphs_drawn_are_the_fonts():
    """The wide font's rows: 3 pixels in bits 7 to 5, nothing below."""
    for code in range(256):
        assert all(row & 0x1F == 0 for row in wide_glyph(code))
