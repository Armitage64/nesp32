"""TERM, NESterm's screen, with no console: the batches its WRITES gives,
applied to a model of the PPU (term_ppu.py) as the ROM applies them, and
the picture that makes checked pixel by pixel against the text drawn
straight from the font."""

import random

import nesp_proto as p
import pytest
from term_ppu import (COLUMNS, ROWS, SPLIT_LINE, Ppu, Terminal, differences, expected)

TERM = p.NESP_SVC_TERM
ROOM = 45                           # what NESterm's ROM asks for


class Console:
    """The console's end: what it has applied, and its PPU."""

    def __init__(self, stick, room=ROOM):
        self.stick = stick
        self.room = room
        self.ppu = Ppu()
        self.applied = 0
        self.batches = 0
        self.bytes = 0

    def ask(self):
        reply = self.stick.ask(TERM, p.NESP_TERM_WRITES, bytes((self.applied, self.room)))
        assert reply.ok, reply
        assert len(reply.payload) <= 1 + self.room
        return reply.payload

    def step(self, lose=False):
        """One frame's exchange. True if it brought a batch."""
        payload = self.ask()
        if payload[0] != (self.applied + 1) & 0xFF:
            assert payload[0] == self.applied and len(payload) == 1
            return False
        if lose:
            return True             # the reply did not come: it is asked for again
        self.ppu.apply(payload[1:])
        self.applied = payload[0]
        self.batches += 1
        self.bytes += len(payload) - 1
        return True

    def settle(self, most=2000, check=None):
        """Frames until there is nothing more: how many."""
        for frame in range(most):
            if not self.step():
                return frame
            if check:
                check(self)
        raise AssertionError("still sending after %d frames" % most)


@pytest.fixture
def term(stick):
    stick.term_demo(0)
    assert stick.hello(services=[TERM]).ok
    return stick


def same(console, terminal):
    assert differences(console.ppu, terminal) == []


def test_the_fixed_part_first_then_an_empty_screen(term):
    console = Console(term)
    console.settle()
    ppu = console.ppu
    assert ppu.background == 0x02 and ppu.text_colour == 0x21
    assert bytes(ppu.vram[0x23C0:0x2400]) == bytes([0x14]) * 64
    assert ppu.scroll == 0
    assert ppu.border_clear()
    same(console, Terminal())
    assert ppu.cursor == (8, 8 * 2 - 1)     # at the top left of the text


def test_sprite_zeros_mark_is_lit_and_the_background_colour_at_every_scroll(term):
    console = Console(term)
    console.settle()
    for scroll in range(p.NESP_TERM_RING):
        console.ppu.scroll = scroll
        picture = console.ppu.picture()
        colour, value = picture[p.NESP_TERM_HIT_Y + 1][p.NESP_TERM_HIT_X]
        assert value != 0 and colour == console.ppu.background, scroll
        assert p.NESP_TERM_HIT_Y + 1 == SPLIT_LINE - 1


def test_text_is_drawn_as_the_font_has_it(term):
    console = Console(term)
    terminal = Terminal()
    text = b"Hello, BBS! The quick brown fox jumps over the lazy dog.\r\n0123456789 @#$%"
    term.term_feed(text)
    terminal.feed(text)
    console.settle()
    same(console, terminal)
    assert console.ppu.border_clear()
    assert console.ppu.cursor == (8 + 6 * terminal.column, 8 * (2 + terminal.row) - 1)


def lines_of(count, seed=1):
    rng = random.Random(seed)
    words = ["nesp32", "NESterm", "the", "BBS", "telnet", "PETSCII", "40", "columns",
             "{[(<>)]}", "quick", "brown", "fox", "jumps", "lazy", "dog", "#$%&*@!?"]
    return b"".join((" ".join(rng.choice(words) for _ in range(rng.randrange(1, 14)))
                     + "\r\n").encode() for _ in range(count))


def test_text_that_scrolls_is_right_and_the_border_stays_clear_every_frame(term):
    console = Console(term)
    terminal = Terminal()
    console.settle()

    def borders(console):
        assert console.ppu.border_clear()

    stream = lines_of(60)
    for at in range(0, len(stream), 37):        # a little each frame, as a BBS sends
        piece = stream[at:at + 37]
        term.term_feed(piece)
        terminal.feed(piece)
        console.step()
        borders(console)
    console.settle(check=borders)
    same(console, terminal)
    assert console.ppu.scroll == terminal.scrolled % p.NESP_TERM_RING


def test_text_far_ahead_is_jumped_to(term):
    console = Console(term)
    terminal = Terminal()
    console.settle()
    stream = lines_of(80, seed=2)
    term.term_feed(stream)
    terminal.feed(stream)
    console.settle()
    same(console, terminal)
    assert console.ppu.border_clear()


def test_lost_replies_are_asked_for_again_and_nothing_is_missed(term):
    console = Console(term)
    terminal = Terminal()
    rng = random.Random(3)
    stream = lines_of(40, seed=3)
    for at in range(0, len(stream), 50):
        piece = stream[at:at + 50]
        term.term_feed(piece)
        terminal.feed(piece)
        for _ in range(3):
            console.step(lose=rng.random() < 0.3)
    for _ in range(3000):
        if not console.step(lose=rng.random() < 0.3) and console.ask()[0] == console.applied:
            break
    same(console, terminal)


def test_a_lost_batch_asked_for_smaller_is_made_again_smaller(term):
    console = Console(term, room=60)
    terminal = Terminal()
    stream = lines_of(40, seed=6)
    term.term_feed(stream)
    terminal.feed(stream)
    rng = random.Random(6)
    for _ in range(3000):
        lose = rng.random() < 0.4
        console.room = 20 if lose else 60      # as the ROM does after a lost reply
        if not console.step(lose=lose) and console.ask()[0] == console.applied:
            break
        console.room = 20 if lose else 60
    console.room = 60
    console.settle()
    same(console, terminal)


@pytest.mark.parametrize("per_frame", [2, 4])
def test_text_as_it_comes_keeps_up_and_its_lines_are_never_left_without_names(term, per_frame):
    """A BBS's text, so many characters a frame (4 is 2400 baud), with the
    ROM's room. Every line has its names as its tiles come: the screen is
    the terminal's within a few frames of the text stopping."""
    console = Console(term, room=36)
    terminal = Terminal()
    console.settle()
    stream = lines_of(80, seed=7)[:per_frame * 600]
    for at in range(0, len(stream), per_frame):
        piece = stream[at:at + per_frame]
        term.term_feed(piece)
        terminal.feed(piece)
        console.step()
    behind = console.settle()
    same(console, terminal)
    print("%d a frame: %d frames behind at the end" % (per_frame, behind))
    assert behind < 120


def test_a_cleared_screen_costs_a_few_fills(term):
    console = Console(term)
    terminal = Terminal()
    text = lines_of(20, seed=4)
    term.term_feed(text)
    terminal.feed(text)
    console.settle()
    before = console.bytes
    term.term_feed(b"\x0c")
    terminal.feed(b"\x0c")
    console.settle()
    same(console, terminal)
    assert console.bytes - before < 4 * ROWS + 16


def test_backspace_and_wrap(term):
    console = Console(term)
    terminal = Terminal()
    text = b"x" * (COLUMNS + 5) + b"\x08\x08ab"
    term.term_feed(text)
    terminal.feed(text)
    console.settle()
    same(console, terminal)


def test_what_is_typed_on_the_keyboard_comes_to_the_screen(term):
    console = Console(term)
    terminal = Terminal()
    term.kbd_type(b"hi there" + bytes((p.NESP_KEY_ENTER,)) + b"ok"
                  + bytes((p.NESP_KEY_BACKSPACE,)))
    term.tick(1000)
    terminal.feed(b"hi there\r\nok\x08")
    console.settle()
    same(console, terminal)


def test_the_demo_types_by_itself(stick):
    stick.term_demo(240)
    assert stick.hello(services=[TERM]).ok
    console = Console(stick)
    for frame in range(120):    # two seconds
        stick.tick(1000 + frame * 1000 // 60)
        console.step()
    console.settle()
    lit = console.ppu.lit()
    assert any(any(line) for line in lit)


def test_a_new_hello_starts_the_console_afresh(term):
    console = Console(term)
    term.term_feed(b"before")
    console.settle()
    assert term.hello(services=[TERM]).ok
    fresh = Console(term)
    fresh.settle()
    terminal = Terminal()
    terminal.feed(b"before")
    same(fresh, terminal)


def test_a_console_that_is_not_where_the_nesp32_left_it_is_refused(term):
    console = Console(term)
    console.step()
    console.step()
    reply = term.ask(TERM, p.NESP_TERM_WRITES, bytes((200, ROOM)))
    assert reply.status == p.NESP_ST_FAILED


def test_a_full_screen_of_text_takes_so_many_frames(term):
    """How long the link takes to bring a screen full of text: a figure
    for the plan, not a rule. A frame is one exchange of ROOM bytes."""
    console = Console(term)
    terminal = Terminal()
    console.settle()
    text = ("".join(chr(0x21 + (row + column) % 94) for column in range(COLUMNS))
            for row in range(ROWS - 1))
    stream = "\r\n".join(text).encode()
    term.term_feed(stream)
    terminal.feed(stream)
    frames = console.settle()
    same(console, terminal)
    print("a full screen: %d frames, %d bytes" % (frames, console.bytes))
    assert frames < 400


def test_screen_is_drawn_in_both_tables_across_the_split(term):
    console = Console(term)
    terminal = Terminal()
    stream = lines_of(ROWS + 7, seed=5)
    term.term_feed(stream)
    terminal.feed(stream)
    console.settle()
    same(console, terminal)
    # Text on both sides of the split, and the rows crossing it moved over.
    lit = expected(terminal)
    assert any(any(line) for line in lit[:8 * p.NESP_TERM_SPLIT])
    assert any(any(line) for line in lit[8 * p.NESP_TERM_SPLIT:])
