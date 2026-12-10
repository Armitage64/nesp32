"""TERM's colour, version 1 (apps/nesterm/PLAN.md, "Colour"): one text
colour a square of 16 by 16, from the two its plane's palettes have; the
two the colours most used in that plane's squares."""

import nesp_proto as p
import pytest
from term_ppu import COLUMNS, LEFT, ROWS, SPLIT_LINE, TEXT_TOP, differences
from test_term import Console
from test_term_petscii import Shown, petscii

TERM = p.NESP_SVC_TERM
PETSCII = 0
WHITE, RED, YELLOW, LIGHT_BLUE = 0x05, 0x1C, 0x9E, 0x9A     # PETSCII's codes for them
NES = {"white": 0x30, "red": 0x16, "yellow": 0x28, "light blue": 0x21}
RETURN, CLR = 0x0D, 0x93


@pytest.fixture
def term(stick):
    stick.term_demo(0)
    stick.term_settings_first(False)
    stick.term_emulation(PETSCII)
    assert stick.hello(services=[TERM]).ok
    return stick


def shown_colours(console, row):
    """The colours a text row's lit pixels have, by character column: a set
    for each column."""
    picture = console.ppu.picture()
    background = console.ppu.background
    out = []
    for column in range(COLUMNS):
        colours = set()
        for y in range(TEXT_TOP + 8 * row, TEXT_TOP + 8 * row + 8):
            for x in range(LEFT + 6 * column, LEFT + 6 * column + 6):
                colour, _ = picture[y][x]
                if colour != background:
                    colours.add(colour)
        out.append(colours)
    return out


def full_line(colour, text="the quick brown fox jumps over the dog"):
    return bytes([colour]) + petscii(text.ljust(COLUMNS - 1)) + bytes([RETURN])


def settle(term, stream):
    console = Console(term)
    console.settle()
    term.term_feed(stream)
    console.settle()
    assert differences(console.ppu, Shown(term)) == []
    return console


def test_text_is_light_blue_until_a_colour_comes(term):
    console = settle(term, petscii("hello") + bytes([RETURN]))
    assert shown_colours(console, 0)[0] == {NES["light blue"]}


def test_two_colours_each_show_as_they_are(term):
    """Two colours fit every square: each plane has two palettes."""
    console = settle(term, full_line(WHITE) + bytes([RETURN]) + full_line(YELLOW)
                     + bytes([RETURN]) + full_line(WHITE))
    for row, name in ((0, "white"), (2, "yellow"), (4, "white")):
        for column, colours in enumerate(shown_colours(console, row)[:COLUMNS - 1]):
            assert colours <= {NES[name]}, (row, column, colours)


def test_a_third_colour_shows_as_the_nearer_of_its_squares_two(term):
    """White and yellow are the most used; red, the least, takes yellow,
    the nearer to it of the two (a C64's colours by their RGB)."""
    stream = b"".join([full_line(WHITE), bytes([RETURN]), full_line(YELLOW), bytes([RETURN]),
                       full_line(WHITE), bytes([RETURN]), full_line(YELLOW), bytes([RETURN]),
                       bytes([RED]) + petscii("red") + bytes([RETURN])])
    console = settle(term, stream)
    assert shown_colours(console, 8)[0] == {NES["yellow"]}
    for row, name in ((0, "white"), (2, "yellow")):
        assert shown_colours(console, row)[5] == {NES[name]}


def test_colours_follow_the_text_as_it_scrolls(term):
    console = Console(term)
    console.settle()
    # A square is two lines (lines 2k and 2k + 1): a colour a pair of them.
    lines = [full_line(WHITE if n // 2 % 3 else YELLOW, "line %d" % n) for n in range(40)]
    term.term_feed(b"".join(lines))
    console.settle(most=3000)
    shown = Shown(term)
    assert differences(console.ppu, shown) == []
    # Each of the screen's lines: its first characters in its own colour.
    for row in range(ROWS - 1):
        number = int(shown.text(row).split()[1])
        want = NES["yellow"] if number // 2 % 3 == 0 else NES["white"]
        assert shown_colours(console, row)[0] == {want}, row


def test_sprite_zeros_mark_stays_the_backgrounds_colour(term):
    console = settle(term, full_line(WHITE) + full_line(YELLOW) + full_line(RED) * 3)
    picture = console.ppu.picture()
    colour, value = picture[p.NESP_TERM_HIT_Y + 1][p.NESP_TERM_HIT_X]
    assert value != 0 and colour == console.ppu.background
    assert p.NESP_TERM_HIT_Y + 1 == SPLIT_LINE - 1


def test_the_settings_screen_is_in_the_text_colour(term):
    console = settle(term, full_line(RED) * 3 + full_line(YELLOW) * 3)
    term.kbd_type(bytes((p.NESP_KEY_SELECT,)))
    term.tick(5000)
    console.settle()
    for row in range(2, 9):
        for colours in shown_colours(console, row):
            assert colours <= {NES["light blue"]}, row


def test_a_new_connection_starts_light_blue(term):
    term.term_feed(bytes([RED]))
    assert term.term_connect("bbs.example", 23)
    term.term_feed(petscii("x"))
    from term_bbs import Bbs
    bbs = Bbs(term)
    bbs.answer()
    bbs.send(petscii("y"))
    bbs.tick(2)
    console = Console(term)
    console.settle()
    shown = Shown(term)
    row = shown.row if shown.column else shown.row - 1
    assert NES["light blue"] in set().union(*shown_colours(console, row))


LIGHT_RED, GREY, BLUE = 0x96, 0x98, 0x1F


def block(colour, rows):
    """Rows of reversed spaces, a solid block, in a colour: as art has."""
    return b"".join(bytes([colour, 0x12]) + b" " * (COLUMNS - 1) + bytes([RETURN])
                    for _ in range(rows))


def plane_squares_only(colour, line, plane):
    """A row of reversed spaces in a colour, only where the characters are
    wholly in squares of one plane: line n is in ring row n + 2."""
    down = (line + p.NESP_TERM_TOP) // 2
    out = bytearray([colour])
    for column in range(COLUMNS - 1):
        left = 6 * column + 8                   # its pixels in the nametable's
        squares = {left // 16, (left + 5) // 16}
        if all((down + across) & 1 == plane for across in squares):
            out += bytes([0x12, 0x20, 0x92])     # RVS ON, a space, RVS OFF
        else:
            out += b" "
    return bytes(out) + bytes([RETURN])


def test_a_colour_is_the_same_in_every_square_not_a_chessboard(term):
    """On the MiSTer, art in three colours showed one of them as two, square
    by square, a chessboard: each plane's palettes had their own pair. Here
    blue is all in squares of plane 1, where it is used more than light
    red; light red must still be one colour everywhere."""
    stream = block(GREY, 8) + block(LIGHT_RED, 2)
    for line in range(10, 22):
        stream += plane_squares_only(BLUE, line, 1)
    console = settle(term, stream)
    seen = set()
    for row in (8, 9):
        for colours in shown_colours(console, row)[:COLUMNS - 1]:
            seen |= colours
    assert len(seen) == 1, seen


def test_what_is_drawn_keeps_its_colour_as_more_comes(term):
    """On the MiSTer, lines changed colour as more were drawn, and flashed.
    A third colour, growing a line at a time past the second's pixels but
    not past twice them, takes the nearer of the two: the two stay."""
    console = Console(term)
    console.settle()
    term.term_feed(block(LIGHT_RED, 6) + block(GREY, 4))
    console.settle()
    before = [shown_colours(console, row) for row in range(10)]
    for _ in range(6):
        term.term_feed(block(BLUE, 1))
        console.settle()
        assert [shown_colours(console, row) for row in range(10)] == before
