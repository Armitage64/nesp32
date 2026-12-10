"""NESterm's ROM against nesp32's firmware, on a simulated console: the
screen it shows, drawn from its PPU's memory, against the text drawn
straight from the font."""

import random

import nesp_proto as p
from console import FRAME_CYCLES, VBLANK_CYCLES, Console
from session import PPUCTRL_BOTTOM, PPUCTRL_TOP
from term_ppu import SPLIT_LINE, Ppu
from wire import ms

LINE_CYCLES = FRAME_CYCLES / 262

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
    for at in range(0, len(stream), 6):         # 6 characters a frame: 3600 baud
        s.feed(stream[at:at + 6])
        s.run(1)
    behind = s.settle()
    assert s.differences() == []
    print("6 a frame: %d frames behind when it stopped" % behind)
    assert behind < 10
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


def groups(row, table, first, codes):
    """A group run: codes, four a group."""
    assert len(codes) % 4 == 0
    return bytes((p.NESP_TERM_RUN_GROUP, row | table << 7, first, len(codes) // 4)) + bytes(codes)


def test_the_console_draws_every_code_as_the_model_does(rom):
    """The ROM's drawing, called by itself on batches of groups: the PPU's
    memory it leaves byte for byte the model's (tests/term_ppu.py at the
    top of nesp32), for each of the 256 codes of each of the three fonts,
    in both tables and in rows of both layouts of planes. And how long the drawing and the NMI's
    writes take, for WORK groups."""
    c = Console(*rom)
    c.call("start_screen")
    model = Ppu()
    model.vram[:] = c.vram
    reply = c.labels["nesp_rx"] + p.NESP_HEADER
    work = c.labels["WORK"] if "WORK" in c.labels else 4
    codes = list(range(256))
    random.Random(5).shuffle(codes)
    batches = []
    at = 0
    for number, (row, table) in enumerate([(2, 0), (5, 1), (11, 0), (16, 1), (17, 0), (29, 1),
                                           (0, 0), (14, 1), (15, 1)] * 6):
        first = (3 * number) % (p.NESP_TERM_GROUPS - work + 1)
        chunk = [codes[(at + index) % 256] for index in range(4 * work)]
        at += 4 * work
        font = (number // 16) % 3               # 16 batches: every code, in each font
        batches.append(bytes((p.NESP_TERM_RUN_FONT, font)) + groups(row, table, first, chunk))
    batches.append(bytes((p.NESP_TERM_RUN_FILL | 0x20, 0x41, 30, 0, p.NESP_TERM_RUN_SCROLL, 3))
                   + groups(4, 1, 6, [0x41, 0xC2, 0x20, 0x7E] * 2))
    longest_draw = longest_apply = 0
    for number, runs in enumerate(batches, 1):
        c.memory[reply - 1] = 1 + len(runs)
        c.memory[reply:reply + 1 + len(runs)] = bytes((number & 0xFF,)) + runs
        c.memory[c.labels["staged"]] = 1
        start = c.mpu.processorCycles
        c.call("draw")
        longest_draw = max(longest_draw, c.mpu.processorCycles - start)
        start = c.mpu.processorCycles
        c.call("apply")
        longest_apply = max(longest_apply, c.mpu.processorCycles - start)
        model.apply(runs)
        assert c.vram[:0x2800] == model.vram[:0x2800], number
    print("WORK %d: drawing %d cycles, the NMI's writes %d" % (work, longest_draw, longest_apply))
    # The drawing is done between the NMI and the split, on the line before
    # SPLIT_LINE: from the vblank's start, less the NMI.
    assert longest_draw < (VBLANK_CYCLES + (SPLIT_LINE - 1) * LINE_CYCLES) / 2
