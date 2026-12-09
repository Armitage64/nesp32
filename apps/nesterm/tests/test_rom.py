"""NESterm's ROM against nesp32's firmware, on a simulated console: the
screen it shows, drawn from its PPU's memory, against the text drawn
straight from the font."""

import random

import nesp_proto as p
from console import VBLANK_CYCLES
from session import PPUCTRL_BOTTOM, PPUCTRL_TOP
from term_ppu import SPLIT_LINE
from wire import ms

HBLANK = (257, 320)                 # the dots of a line where PPUCTRL may change


def lines_of(count, seed=1):
    rng = random.Random(seed)
    words = ["nesp32", "NESterm", "the", "BBS", "telnet", "PETSCII", "40", "columns",
             "{[(<>)]}", "quick", "brown", "fox", "jumps", "lazy", "dog", "#$%&*@!?"]
    return b"".join((" ".join(rng.choice(words) for _ in range(rng.randrange(1, 14)))
                     + "\r\n").encode() for _ in range(count))


def frames_are_good(session, frames):
    """Every frame: the NMI's writes inside the vblank, and the table
    changed once, in the hblank of the line before the split."""
    for frame in frames:
        assert frame.last_write < VBLANK_CYCLES, frame.last_write
        splits = [(line, dot) for line, dot, value in frame.ctrl_writes
                  if value == PPUCTRL_BOTTOM]
        assert frame.hit and len(splits) == 1, splits
        line, dot = splits[0]
        assert line == SPLIT_LINE - 1 and HBLANK[0] <= dot <= HBLANK[1], (line, dot)


def test_it_says_hello_and_shows_an_empty_screen(nesterm):
    s = nesterm()
    s.settle()
    assert s.stick.hellos == 1
    assert s.differences() == []
    ppu = s.ppu()
    assert ppu.border_clear()
    assert ppu.background == 0x02
    assert s.c.oam[0:4] == bytearray((p.NESP_TERM_HIT_Y, p.NESP_TERM_HIT_TILE, 0x20,
                                      p.NESP_TERM_HIT_X))


def test_the_split_is_in_the_hblank_every_frame(nesterm):
    s = nesterm()
    s.settle()
    s.run(10)
    frames_are_good(s, s.c.frames[-10:])
    assert all(value in (PPUCTRL_TOP, PPUCTRL_BOTTOM) for frame in s.c.frames[-10:]
               for _, _, value in frame.ctrl_writes)


def test_text_is_shown(nesterm):
    s = nesterm()
    s.settle()
    s.feed(b"Welcome to the NESterm BBS!\r\n\r\nLogin: ")
    s.settle()
    assert s.differences() == []
    assert s.c.oam[4 + 3] == 8 + 6 * s.terminal.column


def test_text_that_scrolls_as_a_bbs_sends_it(nesterm):
    s = nesterm()
    s.settle()
    stream = lines_of(50)
    start = len(s.c.frames)
    for at in range(0, len(stream), 4):         # 4 characters a frame: 2400 baud
        s.feed(stream[at:at + 4])
        s.run(1)
    s.settle()
    assert s.differences() == []
    assert s.ppu().border_clear()
    frames_are_good(s, s.c.frames[start + 1:])
    longest = max(frame.nmi_cycles for frame in s.c.frames[start + 1:])
    print("the longest NMI: %d cycles" % longest)
    assert longest < VBLANK_CYCLES


def test_a_full_screen_takes_so_many_frames(nesterm):
    """A figure for the plan: one exchange a frame, after the split."""
    s = nesterm()
    s.settle()
    text = ("".join(chr(0x21 + (row + column) % 94) for column in range(40))
            for row in range(24))
    s.feed("\r\n".join(text).encode())
    frames = s.settle()
    assert s.differences() == []
    print("a full screen in %d frames" % frames)
    assert frames < 200


def test_a_slow_nesp32_costs_frames_and_nothing_else(nesterm):
    s = nesterm(turnaround=ms(3))
    s.settle(frames=3000)
    s.feed(lines_of(30, seed=2))
    s.settle(frames=3000)
    assert s.differences() == []


def test_a_nesp32_that_starts_again_has_the_screen_drawn_again(nesterm):
    s = nesterm()
    s.settle()
    s.feed(b"some text before")
    s.settle()
    assert s.stick.hello(services=[p.NESP_SVC_TERM]).ok     # as if switched off and on
    s.feed(b" and after")
    s.run_until(lambda: s.stick.hellos >= 3)
    s.settle()
    assert s.differences() == []
