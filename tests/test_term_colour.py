"""TERM's colour (apps/nesterm/PLAN.md, "Colour proper"): each tile a
picture of its own in both planes, up to three colours a square of 16 by
16 and twelve a screen; four palettes of three, chosen greedily and held;
tiles alike shared."""

import random

import nesp_proto as p
import pytest
from term_ppu import COLUMNS, LEFT, ROWS, TEXT_TOP, differences
from test_term import ROOM, Console
from test_term_petscii import Shown, petscii

TERM = p.NESP_SVC_TERM
PETSCII = 0
WHITE, RED, YELLOW, LIGHT_BLUE = 0x05, 0x1C, 0x9E, 0x9A     # PETSCII's codes for them
NES = {"white": 0x30, "red": 0x16, "yellow": 0x38, "light blue": 0x11}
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


def test_text_is_white_until_a_colour_comes(term):
    console = settle(term, petscii("hello") + bytes([RETURN]))
    assert shown_colours(console, 0)[0] == {NES["white"]}


def test_two_colours_each_show_as_they_are(term):
    """Two colours fit every square: each plane has two palettes."""
    console = settle(term, full_line(WHITE) + bytes([RETURN]) + full_line(YELLOW)
                     + bytes([RETURN]) + full_line(WHITE))
    for row, name in ((0, "white"), (2, "yellow"), (4, "white")):
        for column, colours in enumerate(shown_colours(console, row)[:COLUMNS - 1]):
            assert colours <= {NES[name]}, (row, column, colours)


def each_as_it_is(term, console, rows=ROWS):
    """Every character lit shows its own colour, and only that."""
    colours = term.term_colours()
    cells = term.term_screen()[0]
    for row in range(rows):
        for column, shown in enumerate(shown_colours(console, row)):
            if cells[row][column] in (0x20, 0x60):
                continue
            assert shown == {C64_NES[colours[row][column]]}, (row, column, shown)


C64_NES = [0x0F, 0x30, 0x16, 0x2C, 0x14, 0x2A, 0x02, 0x38,
           0x17, 0x07, 0x26, 0x2D, 0x00, 0x3A, 0x11, 0x10]


def test_three_colours_in_one_square_each_show_as_they_are(term):
    """A line half white and half red, and one in yellow under it: the
    squares where they meet have all three."""
    half = COLUMNS // 2
    stream = (bytes([WHITE]) + petscii("w" * half) + bytes([RED]) + petscii("r" * (half - 1))
              + bytes([RETURN]) + full_line(YELLOW))
    console = settle(term, stream)
    each_as_it_is(term, console, rows=2)


def test_six_colours_each_show_as_they_are(term):
    """Six colours in bands of two lines, a square's height: two palettes
    of three would do, and four are there."""
    stream = b""
    for colour in (WHITE, RED, YELLOW, LIGHT_BLUE, 0x1E, 0x9F):     # and green, cyan
        stream += full_line(colour) * 2
    console = settle(term, stream)
    each_as_it_is(term, console, rows=12)


def test_sprites_show_the_colours_the_palettes_lack(term):
    """Two lines, every character a colour of fifteen by turns: four
    palettes of three hold twelve. A sprite over a tile shows a colour its
    place's palette lacks, as many as a row may have (TERM_SPRITES_A_ROW):
    the screen shows more characters right than the palettes alone."""
    cycle = [0x05, 0x1C, 0x9F, 0x9C, 0x1E, 0x1F, 0x9E, 0x81, 0x95, 0x96, 0x97, 0x98, 0x99,
             0x9A, 0x9B]
    stream = b""
    for line in range(2):
        for column in range(COLUMNS - 1):
            stream += bytes([cycle[(column + 7 * line) % len(cycle)]]) + petscii("w")
        stream += bytes([RETURN])
    console = settle(term, stream)
    colours = term.term_colours()
    wanted = [(row, column) for row in range(2) for column in range(COLUMNS - 1)]
    shown = [shown_colours(console, row) for row in range(2)]
    right = sum(1 for row, column in wanted if shown[row][column] == {C64_NES[colours[row][column]]})
    background = {console.ppu.vram[0x3F00 + 4 * at + place] for at in range(4) for place in (1, 2, 3)}
    held = sum(1 for row, column in wanted if C64_NES[colours[row][column]] in background)
    sprites = [s for s in console.ppu.oam[p.NESP_TERM_SPRITE_FIRST:] if s[0] != 0xFF]
    assert sprites, "no sprites"
    for row in range(2):
        on_row = sum(1 for s in sprites if (s[0] + 1) // 8 - p.NESP_TERM_TOP == row)
        assert on_row <= p.NESP_TERM_SPRITES_A_ROW
    print("right %d of %d; in the palettes %d" % (right, len(wanted), held))
    assert right > held


def test_places_alike_share_a_tile(term):
    """The same text in the same colour, twice, in one table: the same
    tiles, named twice, drawn once."""
    line = full_line(WHITE)
    console = settle(term, line + bytes([RETURN]) + line)
    names = [bytes(console.ppu.vram[0x2000 + 32 * row + 1:0x2000 + 32 * row + 31])
             for row in (p.NESP_TERM_TOP, p.NESP_TERM_TOP + 2)]
    assert names[0] == names[1] and any(names[0])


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


def test_a_screen_of_more_tiles_than_two_tables_have_is_drawn_whole(term):
    """Complex art needs more tiles than NROM's two pattern tables (504 for
    the text): its last rows showed scrambled on the MiSTer. Every place
    has a tile on the MMC5: a page for each four ring rows."""
    rng = random.Random(7)
    colours = [WHITE, RED, YELLOW, LIGHT_BLUE, 0x1E, 0x9F, 0x81, 0x95, 0x96, 0x97, 0x9C]
    stream = bytearray([CLR])
    for _ in range(ROWS - 1):
        for _ in range(COLUMNS - 1):
            stream += bytes((rng.choice(colours), rng.randrange(0xA1, 0xC0)))
        stream.append(RETURN)
    console = settle(term, stream)
    names = set()
    for row in range(p.NESP_TERM_RING):
        page = row // p.NESP_TERM_PAGE_ROWS
        names |= {(page, name) for name in console.ppu.vram[0x2000 + 32 * row:0x2000 + 32 * row + 32]
                  if name}
    assert len(names) > 504


def test_the_settings_screen_is_in_the_text_colour(term):
    console = settle(term, full_line(RED) * 3 + full_line(YELLOW) * 3)
    term.kbd_type(bytes((p.NESP_KEY_SELECT,)))
    term.tick(5000)
    console.settle()
    for row in range(2, 9):
        for colours in shown_colours(console, row):
            assert colours <= {NES["white"]}, row


def test_a_new_connection_starts_white(term):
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
    assert NES["white"] in set().union(*shown_colours(console, row))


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


def recoloured(before, after, background):
    """Pixels lit in both pictures, in different colours."""
    return sum(1 for row_a, row_b in zip(before, after) for (a, _), (b, _) in zip(row_a, row_b)
               if a != b and a != background and b != background)


def colourful_lines(seed):
    """24 lines of a page, each character in a colour of its own, the
    colours changing down the page: more than four palettes hold."""
    rng = random.Random(seed)
    colours = [0x05, 0x1C, 0x1E, 0x1F, 0x81, 0x95, 0x96, 0x9C, 0x9E, 0x9F]
    lines = []
    for line in range(24):
        cells = bytearray()
        for _ in range(COLUMNS - 1):
            cells += bytes((rng.choice(colours[line // 6 * 2:line // 6 * 2 + 4]),
                            rng.choice((0xA6, 0xA0))))
        lines.append(bytes(cells) + bytes([RETURN]))
    return lines


def test_a_page_after_a_clear_is_drawn_once_all_of_it_has_come(term):
    """On the MiSTer, a PETSCII screen's colours changed as it was drawn:
    a BBS sends a page in pieces (RapidFire's first, 137 ms apart), and its
    first lines' colours were chosen, drawn, then chosen again as more
    came. Now the page is held, the clear shown, until its text stops
    coming: nothing drawn changes colour, and all of it comes in the end."""
    lines = colourful_lines(5)
    console = Console(term)
    console.settle()
    pieces = [bytes([CLR]) + b"".join(lines[:6])] + [b"".join(lines[at:at + 6])
                                                     for at in (6, 12, 18)]
    picture = console.ppu.picture()
    for frame in range(400):
        if frame % 6 == 0 and pieces:
            term.term_feed(pieces.pop(0))
        console.step()
        after = console.ppu.picture()
        assert recoloured(picture, after, console.ppu.background) == 0, frame
        picture = after
    assert differences(console.ppu, Shown(term)) == []


def blank_soon(console, frames=3):
    """The console's screen has nothing lit within so many frames."""
    for _ in range(frames):
        console.step()
        if not any(any(line) for line in console.ppu.lit()):
            return True
    return False


def colourful_page(seed):
    rng = random.Random(seed)
    out = bytearray()
    for _ in range(20):
        for _ in range(COLUMNS - 1):
            out += bytes((rng.choice([WHITE, RED, YELLOW, LIGHT_BLUE, 0x1E, 0x9F, 0x81, 0x95]),
                          rng.choice((0xA6, 0xA0, 0xB0))))
        out.append(RETURN)
    return bytes(out)


def test_a_clear_and_the_settings_blank_the_screen_at_once(term):
    """On the MiSTer the old screen showed while the new was drawn, after a
    clear (its rows wiped a few a frame) and the settings opened or closed
    (drawn over it row by row). Now the screen goes blank at once (its
    palettes the background's, its sprites hidden) before anything new."""
    console = Console(term)
    term.term_feed(colourful_page(1))
    console.settle()
    term.term_feed(bytes([CLR]) + colourful_page(2))
    assert blank_soon(console), "the clear"
    console.settle()
    term.kbd_type(bytes((p.NESP_KEY_SELECT,)))
    term.tick(5000)
    assert blank_soon(console), "the settings opened"
    console.settle()
    term.kbd_type(bytes((p.NESP_KEY_ESCAPE,)))
    term.tick(6000)
    assert blank_soon(console), "the settings closed"
    console.settle()
    assert differences(console.ppu, Shown(term)) == []


def test_colour_art_ends_right_on_a_board_that_ticks_and_loses_replies(term):
    """Batches made ahead in the board's ticks, replies lost and asked for
    again smaller: the console's copies (only the pages of tiles that
    changed, term.c's copy_console) taken back and forth. Art in many
    colours, scrolled through every page: the screen ends as the terminal
    has it, in colour."""
    rng = random.Random(11)
    colours = [WHITE, RED, YELLOW, LIGHT_BLUE, 0x1E, 0x9F, 0x81, 0x95, 0x96, 0x97, 0x9C]
    stream = bytearray([CLR])
    for _ in range(40):
        for _ in range(COLUMNS - 1):
            stream += bytes((rng.choice(colours), rng.randrange(0xA1, 0xC0)))
        stream.append(RETURN)
    console = Console(term)
    console.settle()
    now = 1000
    at = 0
    for frame in range(3000):
        if at < len(stream):
            at += term.term_feed(bytes(stream[at:at + 40]))
        now += 16
        term.tick(now)
        lose = rng.random() < 0.25
        console.room = 20 if lose else ROOM
        console.work = 2 if lose else 8
        console.step(lose=lose)
    console.room, console.work = ROOM, 8
    for _ in range(400):
        now += 16
        term.tick(now)
        console.step()
    assert at == len(stream)
    assert differences(console.ppu, Shown(term)) == []
    colours_now = term.term_colours()
    shown = [shown_colours(console, row) for row in range(ROWS)]
    right = sum(1 for row in range(ROWS) for column in range(COLUMNS)
                if shown[row][column] == {C64_NES[colours_now[row][column]]})
    lit = sum(1 for row in range(ROWS) for column in range(COLUMNS) if shown[row][column])
    assert right > lit * 2 // 3, (right, lit)    # 647 of 936: eleven colours at random
