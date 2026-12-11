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
    assert ppu.background == 0x0F            # black
    assert s.c.oam[0:4] == bytearray((p.NESP_TERM_HIT_Y, p.NESP_TERM_HIT_TILE, 0x01,
                                      p.NESP_TERM_HIT_X))   # in front, palette 1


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
    # 4 characters a frame, 2400 baud: in colour, each tile a picture of
    # its own in both planes, 6 a frame (3600 baud) no longer keeps up
    # (95 frames behind after 2205 characters; 4 and fewer, 4 or 5).
    for at in range(0, len(stream), 4):
        s.feed(stream[at:at + 4])
        s.run(1)
    behind = s.settle()
    assert s.differences() == []
    print("4 a frame: %d frames behind when it stopped" % behind)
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


def groups(row, table, first, codes, rng, tiles_only=False, draw=3):
    """A group run: codes, four a group, and for each of its tiles a number
    and how to draw it, at random; `draw` of the three drawn."""
    assert len(codes) % 4 == 0
    where = row | (p.NESP_TERM_SECOND if table else 0) | (p.NESP_TERM_TILES_ONLY if tiles_only
                                                          else 0)
    out = bytearray((p.NESP_TERM_RUN_GROUP, where, first, len(codes) // 4))
    for at in range(0, len(codes), 4):
        out += bytes(codes[at:at + 4])
        for tile in range(3):
            how = rng.randrange(16) | (p.NESP_TERM_HOW_DRAW if tile < draw else 0)
            out += bytes((rng.randrange(2, 0xFE), how))
    return bytes(out)


def test_the_console_draws_every_code_as_the_model_does(rom):
    """The ROM's drawing, called by itself on batches of groups: the PPU's
    memory it leaves byte for byte the model's (tests/term_ppu.py at the
    top of nesp32), for each of the 256 codes of each of the three fonts,
    in both tables, each character's pixels in every choice of planes,
    tiles drawn or only named, names written or not; and steps. And how
    long the drawing and the NMI's writes take, for WORK tiles."""
    c = Console(*rom)
    c.call("start_screen")
    model = Ppu()
    model.vram[:] = c.vram
    reply = c.labels["nesp_rx"] + p.NESP_HEADER
    work = c.labels.get("WORK", 8)          # nesterm.s's WORK, unless built with another
    per_batch = work // 4                       # groups of 3 tiles drawn, and their names
    rng = random.Random(5)
    codes = list(range(256))
    rng.shuffle(codes)
    batches = []
    at = 0
    for number, (row, table) in enumerate([(2, 0), (5, 1), (11, 0), (16, 1), (17, 0), (29, 1),
                                           (0, 0), (14, 1), (15, 1)] * 24):
        first = (3 * number) % (p.NESP_TERM_GROUPS - per_batch + 1)
        chunk = [codes[(at + index) % 256] for index in range(4 * per_batch)]
        at += 4 * per_batch
        font = (number // 64) % 3               # 64 batches: every code, in each font
        batches.append(bytes((p.NESP_TERM_RUN_FONT, font))
                       + groups(row, table, first, chunk, rng, tiles_only=number % 5 == 4))
    # Groups that draw fewer tiles, and more of them a batch.
    batches.append(groups(4, 1, 2, [0x41, 0xC2, 0x20, 0x7E] * 3, rng, draw=1))
    batches.append(groups(7, 0, 0, [0x30, 0x31, 0x32, 0x33] * 3, rng, draw=0))
    # The mark, where the setup puts it at scroll 0, then steps around the ring.
    mark = 0x2000 + 32 * (p.NESP_TERM_TOP + p.NESP_TERM_SPLIT - 1) + 31
    batches.append(bytes((0x20 | mark >> 8, mark & 0xFF, 1, p.NESP_TERM_MARK_TILE)))
    # Colour sprites: put in slots at random rows, moved up by each step
    # (those it takes above the text hidden), and all hidden at once.
    first, slots = p.NESP_TERM_SPRITE_FIRST, p.NESP_TERM_SPRITES

    def sprites(count):
        runs = b""
        for _ in range(count):
            slot = rng.randrange(first, first + slots)
            y = 8 * (p.NESP_TERM_TOP + rng.randrange(p.NESP_TERM_ROWS)) - 1
            runs += bytes((p.NESP_TERM_RUN_SPRITE, slot, y, rng.randrange(2, 0xFE),
                           rng.randrange(4), 8 + 8 * rng.randrange(30)))
        return runs
    batches.append(sprites(5))
    for scroll in range(1, p.NESP_TERM_RING + 3):
        batches.append(groups(scroll % p.NESP_TERM_RING, 1, 0, [0x48, 0x49, 0x21, 0x20], rng)
                       + sprites(scroll % 3)
                       + bytes((p.NESP_TERM_RUN_STEP, scroll % p.NESP_TERM_RING)))
        if scroll == 20:
            batches.append(bytes((p.NESP_TERM_RUN_SPRITES_OFF,)) + sprites(2))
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
        assert c.byte("scroll_y") == 8 * model.scroll, number
        oam = 0x200                     # nesterm.s's oam (an equate, not a label)
        for slot in range(first, 64):
            sprite = list(c.memory[oam + 4 * slot:oam + 4 * slot + 4])
            if model.oam[slot][0] == 0xFF:
                assert sprite[0] == 0xFF, (number, slot)
            else:
                assert sprite == model.oam[slot], (number, slot)
    print("WORK %d: drawing %d cycles, the NMI's writes %d" % (work, longest_draw, longest_apply))
    # The drawing is done between the NMI and the split, on the line before
    # SPLIT_LINE: from the vblank's start, less the NMI.
    assert longest_draw < (VBLANK_CYCLES + (SPLIT_LINE - 1) * LINE_CYCLES) / 2
