"""TERM, NESterm's screen, with no console: the batches its WRITES gives,
applied to a model of the PPU (term_ppu.py) as the ROM applies them, and
the picture that makes checked pixel by pixel against the text drawn
straight from the font."""

import random

import nesp_proto as p
import pytest
from term_ppu import (COLUMNS, ROWS, SPLIT_LINE, Ppu, Terminal, differences, expected,
                      work_of)

TERM = p.NESP_SVC_TERM
ROOM = 36                           # what NESterm's ROM asks for
WORK = 8                            # tiles: what NESterm's ROM asks for
HOLD_QUIET = 15                     # frames a page after a clear waits for more of its text


class Console:
    """The console's end: what it has applied, and its PPU."""

    def __init__(self, stick, room=ROOM, work=WORK):
        self.stick = stick
        self.room = room
        self.work = work
        self.ppu = Ppu()
        self.applied = 0
        self.batches = 0
        self.bytes = 0
        self.pad = None             # controller 1's buttons, sent as the ROM sends them

    def ask(self):
        request = bytes((self.applied, self.room, self.work))
        if self.pad is not None:
            request += bytes((self.pad,))
        reply = self.stick.ask(TERM, p.NESP_TERM_WRITES, request)
        assert reply.ok, reply
        assert len(reply.payload) <= 1 + self.room
        assert work_of(reply.payload[1:]) <= self.work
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
        """Frames until there is nothing more: how many. A page after a
        clear is held while its text may still be coming (HOLD_QUIET
        frames), so nothing for a frame is not yet the end."""
        quiet = 0
        for frame in range(most):
            if self.step():
                quiet = 0
                if check:
                    check(self)
                continue
            quiet += 1
            if quiet > HOLD_QUIET:
                return frame - HOLD_QUIET
        raise AssertionError("still sending after %d frames" % most)


ASCII = 1                           # the emulation: the tests' Terminal is a plain one


@pytest.fixture
def term(stick):
    stick.term_demo(0)
    stick.term_settings_first(False)     # the terminal at once, not the settings
    stick.term_emulation(ASCII)
    assert stick.hello(services=[TERM]).ok
    return stick


def same(console, terminal):
    assert differences(console.ppu, terminal) == []


def test_the_fixed_part_first_then_an_empty_screen(term):
    console = Console(term)
    console.settle()
    ppu = console.ppu
    assert ppu.background == 0x0F and ppu.text_colour == 0x30    # black, white
    assert bytes(ppu.vram[0x23C0:0x2400]) == bytes(64)     # every square palette 0
    assert ppu.scroll == 0
    assert ppu.border_clear()
    same(console, Terminal())
    assert ppu.cursor == (8, 8 * 2 - 1)     # at the top left of the text


def test_sprite_zeros_mark_is_lit_and_the_background_colour_at_every_scroll(term):
    """The mark is in the split's row alone, moved by each step, and lit:
    sprite 0, in front of it, shows the background's colour there."""
    console = Console(term)
    console.settle()
    assert p.NESP_TERM_HIT_Y + 1 == SPLIT_LINE - 1
    seen = set()
    for line in range(p.NESP_TERM_RING + ROWS):
        term.term_feed(b"line %d\r\n" % line)
        console.settle()
        picture = console.ppu.picture()
        colour, value = picture[p.NESP_TERM_HIT_Y + 1][p.NESP_TERM_HIT_X]
        assert value != 0 and colour == console.ppu.background, console.ppu.scroll
        marks = [row for row in range(p.NESP_TERM_RING)
                 if console.ppu.vram[0x2000 + 32 * row + 31] == p.NESP_TERM_MARK_TILE]
        assert marks == [console.ppu.mark_row()]
        seen.add(console.ppu.scroll)
    assert len(seen) == p.NESP_TERM_RING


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


def test_text_far_ahead_waits_and_all_of_it_is_shown(term):
    """More text at once than the lines kept for the console: it waits on
    the nesp32, and the console comes to the end of it a line at a time."""
    console = Console(term)
    terminal = Terminal()
    console.settle()
    stream = lines_of(80, seed=2)
    assert term.term_feed(stream) == len(stream)
    terminal.feed(stream)
    console.settle(most=5000, check=steps_one_line_at_a_time())
    same(console, terminal)
    assert console.ppu.border_clear()


def test_text_beyond_the_waiting_room_is_left_for_later(term):
    console = Console(term)
    terminal = Terminal()
    stream = lines_of(400, seed=10)
    assert len(stream) > 8192           # NESP_TERM_WAITING
    left = stream
    for _ in range(20000):
        taken = term.term_feed(left)
        terminal.feed(left[:taken])
        left = left[taken:]
        console.step()
        if not left:
            break
    console.settle(most=10000)
    same(console, terminal)


def steps_one_line_at_a_time():
    """A check for Console.settle: the scroll never moves more than a few
    lines in a frame (a jump moved it a screen)."""
    last = []

    def check(console):
        scroll = console.ppu.scroll
        if last:
            assert (scroll - last[0]) % p.NESP_TERM_RING <= 3, (last[0], scroll)
        last[:] = [scroll]
    return check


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
        console.work = 2 if lose else 8
        if not console.step(lose=lose) and console.ask()[0] == console.applied:
            break
        console.room = 20 if lose else 60
        console.work = 2 if lose else 8
    console.room = 60
    console.work = 8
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
    # A fill a row, and the palettes blanked first (18 bytes), so that it
    # goes in one vblank.
    assert console.bytes - before < 4 * ROWS + 18 + 16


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
    stick.term_settings_first(False)     # the terminal at once, not the settings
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
    reply = term.ask(TERM, p.NESP_TERM_WRITES, bytes((200, ROOM, WORK)))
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


@pytest.mark.parametrize("seed", [1, 2, 3])
@pytest.mark.parametrize("per_frame", [1, 4, 7])
def test_text_that_scrolls_at_any_pace_ends_right(term, seed, per_frame):
    """Rows n and n + 15 share tiles, in crossed planes for an even n: what
    the nesp32 keeps of the console must follow each tile's plane. (At 4 a
    frame, seeds 1 and 3 showed it, with no reply lost.)"""
    console = Console(term)
    terminal = Terminal()
    console.settle()
    rng = random.Random(seed)
    stream = lines_of(50, seed=seed)
    for at in range(0, len(stream), per_frame):
        piece = stream[at:at + per_frame]
        term.term_feed(piece)
        terminal.feed(piece)
        lose = rng.random() < 0.1
        console.room = 20 if lose else ROOM     # as the ROM does after a lost reply
        console.step(lose=lose)
    console.room = ROOM
    console.settle()
    same(console, terminal)


def cells(console, terminal):
    """Each character of the screen: 'ok' if the console shows it as the
    terminal has it, 'missing' if it shows a blank there, 'wrong' if not."""
    shown, wanted = console.ppu.lit(), expected(terminal)
    out = []
    for row in range(ROWS):
        line = []
        for column in range(COLUMNS):
            box = [(shown[y][x], wanted[y][x]) for y in range(8 * row, 8 * row + 8)
                   for x in range(6 * column, 6 * column + 6)]
            if all(a == b for a, b in box):
                line.append("ok")
            elif not any(a for a, _ in box):
                line.append("missing")
            else:
                line.append("wrong")
        out.append(line)
    return out


def test_a_lines_characters_come_in_order(term):
    """On a real NES phase 1 showed some of a line's characters before
    those to their left. A group is drawn whole, and a row's groups go left
    to right: what a line shows is the start of it."""
    console = Console(term)
    terminal = Terminal()
    console.settle()
    text = lines_of(12, seed=8)
    for at in range(0, len(text), 9):           # faster than the link brings it
        piece = text[at:at + 9]
        term.term_feed(piece)
        terminal.feed(piece)
        console.step()
        for row, line in enumerate(cells(console, terminal)):
            assert "wrong" not in line, row
            if "missing" in line:
                gap = line.index("missing")
                later = [column for column in range(gap, COLUMNS) if line[column] == "ok"
                         and terminal.cells[row][column] != 0x20]
                assert not later, (row, gap, later)
    console.settle()
    same(console, terminal)


@pytest.mark.parametrize("per_frame", [8, 16, 32])
def test_text_faster_than_the_console_comes_whole_and_in_order(term, per_frame):
    """In Mesen, the demo at 960 characters a second (16 a frame) left
    lines cut short while it typed: the cursor's line went first and took
    all of each batch. Then, on a real NES, the console a screen behind
    jumped to the newest, from a blank screen. Text faster than the
    console draws is shown in its order, as on a slow terminal, every line
    of it: each row a whole line, but for the one being drawn, which is the
    start of its line; the text waits on the nesp32 for it."""
    from term_ppu import read_screen

    console = Console(term)
    terminal = Terminal()
    console.settle()
    stream = lines_of(120, seed=9)
    lines = []
    top = 0                 # the line at the top of the console's screen
    seen = set()            # lines shown whole

    def look(console):
        nonlocal top, lines
        moved = (console.ppu.scroll - top) % p.NESP_TERM_RING
        assert moved <= 3, (top, console.ppu.scroll)    # never a jump
        top += moved
        text = terminal.gone + terminal.cells
        lines = ["".join(chr(code) for code in line) for line in text]
        cut_short = 0
        for row, line in enumerate(read_screen(console.ppu)):
            want = lines[top + row]
            if line == want:
                if top + row < len(terminal.gone) + terminal.row:
                    seen.add(top + row)     # a finished line: it changes no more
                continue
            assert not line.strip() or top + row not in seen, (row, line, want)
            cut = len(line.rstrip())
            assert line[:cut] == want[:cut], (row, line, want)
            cut_short += 1 if line.strip() else 0
        assert cut_short <= 1, read_screen(console.ppu)

    for at in range(0, len(stream), per_frame):
        piece = stream[at:at + per_frame]
        assert term.term_feed(piece) == len(piece)
        terminal.feed(piece)
        console.step()
        look(console)
    console.settle(most=5000, check=look)
    same(console, terminal)
    finished = len(terminal.gone) + terminal.row
    missed = [line for line in range(finished) if line not in seen and lines[line].strip()]
    assert not missed, missed


def test_the_demo_at_960_a_second_never_jumps_ahead(stick):
    """On a real NES the demo at 960 a second, a screen behind, cleared the
    screen and went on from the top: it now waits for the console."""
    stick.term_demo(960)
    stick.term_settings_first(False)     # the terminal at once, not the settings
    assert stick.hello(services=[TERM]).ok
    console = Console(stick)
    check = steps_one_line_at_a_time()
    moved = 0
    for frame in range(1200):   # twenty seconds
        stick.tick(1000 + frame * 1000 // 60)
        before = console.ppu.scroll
        console.step()
        check(console)
        moved += (console.ppu.scroll - before) % p.NESP_TERM_RING
    assert moved > 100          # it scrolled all along


def test_a_clear_clears_the_screen_before_what_comes_after_is_drawn(term):
    """On the MiSTer, a cleared screen had the new text drawn over the old,
    line by line from the top, and the old changed colour first. The old
    goes at once: when any of the new shows, none of the old does."""
    console = Console(term)
    old = b"".join(b"%-39s\r\n" % (b"old text %d" % line * 3)[:39] for line in range(24))
    term.term_feed(old)
    console.settle()
    term.term_feed(b"\x0cnew")
    terminal = Terminal()
    terminal.feed(b"new")
    for _ in range(200):
        console.step()
        lit = console.ppu.lit()
        if any(any(line) for line in lit[:8]):          # the new text shows
            assert not any(any(line) for line in lit[8:]), "the old text is still there"
    same(console, terminal)


def test_batches_made_ahead_in_the_tick_draw_the_same_screen(term):
    """A board gives the services a tick after each reply: TERM makes the
    next batch then, and WRITES only sends it. With replies lost now and
    then, and asked for again smaller, as the ROM does, the screen is
    still the terminal's."""
    console = Console(term)
    terminal = Terminal()
    text = lines_of(60, seed=7)
    now = 1000
    for frame, at in enumerate(range(0, len(text), 12)):
        term.term_feed(text[at:at + 12])
        terminal.feed(text[at:at + 12])
        lose = frame % 5 == 3
        console.step(lose=lose)
        console.room = 20 if lose else ROOM     # the ROM's short batch after a lost one
        now += 16
        term.tick(now)
    console.room = ROOM
    for _ in range(3000):
        now += 16
        term.tick(now)
        if not console.step():
            break
    same(console, terminal)


def test_a_page_on_a_slow_line_is_not_held(term):
    """At 2400 baud (4 bytes a frame) the console draws faster than the
    text comes: a page after a clear is drawn as it comes, not held."""
    console = Console(term)
    for line in range(30):
        term.term_feed(b"before %d\r\n" % line)
        console.step()
    console.settle()
    text = b"\x0c" + b"the new page, slowly\r\n" * 4
    shown_at = None
    for frame in range(60):
        term.term_feed(text[4 * frame:4 * frame + 4])
        console.step()
        if shown_at is None and any(any(line) for line in console.ppu.lit()[:8]):
            shown_at = frame
    assert shown_at is not None and shown_at < 8, shown_at


def test_the_line_being_typed_is_drawn_every_few_frames_not_every_character(term):
    """Text a character a frame (a slow line, or a speed set) drew the
    cursor's line again with each: at 2400 baud three times the bytes of
    the same screen sent at once. Now at most every 6 frames; and all of
    it in the end."""
    console = Console(term)
    terminal = Terminal()
    console.settle()
    text = b"one character a frame, as a slow line brings"
    drawn = 0
    for at in range(len(text)):
        term.term_feed(text[at:at + 1])
        terminal.feed(text[at:at + 1])
        before = console.bytes
        console.step()
        drawn += console.bytes - before > 3     # more than the cursor moved (3 bytes)
    console.settle()
    same(console, terminal)
    assert drawn <= len(text) // 6 + 2, drawn
