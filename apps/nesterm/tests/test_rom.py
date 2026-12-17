"""NESterm's ROM against nesp32's firmware, on a simulated console: the
screen it shows, drawn from its PPU's memory, against the text drawn
straight from the font."""

import random

import nesp_proto as p
from console import VBLANK_CYCLES, Console
from term_ppu import TEXT_TOP, Ppu, Terminal, differences, start_exram
from test_term_petscii import Shown
from wire import ms

DRAW_MOST = 13000                   # cycles a batch's drawing may take: the exchange is after it


def lines_of(count, seed=1):
    rng = random.Random(seed)
    words = ["nesp32", "NESterm", "the", "BBS", "telnet", "PETSCII", "40", "columns",
             "{[(<>)]}", "quick", "brown", "fox", "jumps", "lazy", "dog", "#$%&*@!?"]
    return b"".join((" ".join(rng.choice(words) for _ in range(rng.randrange(1, 14)))
                     + "\r\n").encode() for _ in range(count))


def frames_are_good(session, frames):
    """Every frame: the NMI's writes inside the vblank, and ExRAM's in the
    top border's lines, before the text, so that they show with them."""
    for frame in frames:
        assert frame.last_write < VBLANK_CYCLES, frame.last_write
        assert all(0 <= line < TEXT_TOP for line in frame.exram_writes), frame.exram_writes


def test_it_says_hello_and_shows_an_empty_screen(nesterm):
    s = nesterm()
    s.settle()
    assert s.stick.hellos == 1
    assert s.differences() == []
    ppu = s.ppu()
    assert ppu.border_clear()
    assert ppu.background == 0x0F            # black
    assert s.c.exram == start_exram()        # each ring row's page, palette 0
    assert s.c.exram_mode == 1               # the extended attributes
    assert s.c.chr_banks[4:] == [4 * p.NESP_TERM_SPRITE_PAGE + bank for bank in range(4)]
    assert s.c.oam[1] == p.NESP_TERM_CURSOR_TILE


def test_colour_art_is_right_and_its_palettes_written_in_the_top_border(nesterm):
    """PETSCII art in many colours: the places' palettes go to ExRAM in the
    top border's lines, the screen as the terminal has it."""
    s = nesterm()
    s.stick.term_emulation(0)       # PETSCII, from the hello
    s.settle()
    rng = random.Random(3)
    colours = [0x05, 0x1C, 0x9E, 0x9A, 0x1E, 0x9F, 0x81, 0x95, 0x96, 0x97, 0x9C]
    stream = bytearray([0x93])
    for _ in range(p.NESP_TERM_ROWS - 1):
        for _ in range(p.NESP_TERM_COLUMNS - 1):
            stream += bytes((rng.choice(colours), rng.randrange(0xA1, 0xC0)))
        stream.append(0x0D)
    start = len(s.c.frames)
    s.stick.term_feed(bytes(stream))
    s.run_until(lambda: differences(s.ppu(), Shown(s.stick)) == [], frames=3000)
    frames = s.c.frames[start + 1:]
    frames_are_good(s, frames)
    assert sum(len(frame.exram_writes) for frame in frames) > 100
    assert s.c.exram != start_exram()


def test_text_is_shown(nesterm):
    s = nesterm()
    s.settle()
    s.feed(b"Welcome to the NESterm BBS!\r\n\r\nLogin: ")
    s.settle()
    assert s.differences() == []
    assert s.c.oam[3] == 8 + 6 * s.terminal.column     # the cursor, sprite 0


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
    """A figure for the plan: one exchange a frame."""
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


START = 0x10                        # controller 1's Start, as the ROM reads it


def frames(session, count):
    """count frames, a frame a run, as settle runs them: the power-on's
    and a new screen's frames with the NMI off are each a run's own."""
    for _ in range(count):
        session.run(1)


def test_a_silent_nesp32_is_said(nesterm):
    """No answer to two hellos: the message; and the terminal once one
    comes."""
    s = nesterm()
    s.port.deaf = True
    frames(s, 90)
    assert not s.greeted
    assert s.message() == ["NO ANSWER FROM THE NESP32", ""]
    assert s.ppu().border_clear()
    s.port.deaf = False
    s.settle()
    assert s.differences() == []
    assert s.message() == ["", ""]


def test_a_nesp32_with_no_term_needs_an_update(nesterm):
    s = nesterm()
    s.stick.drop_service(p.NESP_SVC_TERM)
    frames(s, 60)
    assert not s.greeted
    assert s.message() == ["THE NESP32 NEEDS AN UPDATE", ""]


def test_no_keyboard_paired_is_said_and_start_goes_on(nesterm):
    """None paired: the message, until Start; then the terminal, with a
    keyboard or not."""
    s = nesterm()
    s.stick.kbd_state = p.NESP_KEYBOARD_UNPAIRED
    frames(s, 60)
    assert not s.greeted
    assert s.message() == ["NESTERM NEEDS A BLUETOOTH KEYBOARD",
                           "PRESS START TO GO ON WITHOUT ONE"]
    frames(s, 30)
    assert not s.greeted                    # it waits
    s.c.run(2, pad=START)
    s.c.run(1, pad=0)
    s.settle()
    assert s.differences() == []


def test_a_board_with_no_bluetooth_is_said(nesterm):
    s = nesterm()
    s.stick.drop_service(p.NESP_SVC_KBD)
    frames(s, 60)
    assert not s.greeted
    assert s.message()[0] == "NESTERM NEEDS A BLUETOOTH KEYBOARD"
    s.c.run(2, pad=START)
    s.c.run(1, pad=0)
    s.settle()
    assert s.differences() == []


def test_a_keyboard_paired_and_asleep_is_no_message(nesterm):
    s = nesterm()
    s.stick.kbd_state = p.NESP_KEYBOARD_WAITING
    s.settle()
    assert s.differences() == []


def groups(row, sprites, first, codes, rng, draw=3):
    """A group run: codes, four a group, and for each of its tiles a number
    and how to draw it, at random; `draw` of the three drawn. In the ring
    row's page, named; or the sprites' tiles, not named."""
    assert len(codes) % 4 == 0
    where = row | (p.NESP_TERM_SECOND | p.NESP_TERM_TILES_ONLY if sprites else 0)
    out = bytearray((p.NESP_TERM_RUN_GROUP, where, first, len(codes) // 4))
    for at in range(0, len(codes), 4):
        out += bytes(codes[at:at + 4])
        for tile in range(3):
            how = rng.randrange(16) | (p.NESP_TERM_HOW_DRAW if tile < draw else 0)
            out += bytes((rng.randrange(1, 0xFF), how))
    return bytes(out)


def palettes(row, first, count, rng):
    """An ExRAM run: the places' palettes, at random, in their row's page."""
    page = row // p.NESP_TERM_PAGE_ROWS
    return bytes((p.NESP_TERM_RUN_EXRAM, row, first, count)) + bytes(
        page | rng.randrange(4) << 6 for _ in range(count))


def test_the_console_draws_every_code_as_the_model_does(rom):
    """The ROM's drawing, called by itself on batches of groups: the PPU's
    and the MMC5's memory it leaves byte for byte the model's
    (tests/term_ppu.py at the top of nesp32), for each of the 256 codes of
    each of the three fonts, in every page, each character's pixels in
    every choice of planes, tiles drawn or only named, the sprites' tiles
    not named; ExRAM's palettes; and steps. And how long the drawing and
    the NMI's writes take, for WORK tiles."""
    c = Console(*rom)
    c.call("mmc5_start")
    c.call("start_screen")
    c.exram_mode = 2                # ExRAM as RAM: the writes' timing is another test's
    model = Ppu()
    model.vram[:] = c.vram
    model.chr[:] = c.chr_ram
    model.exram[:] = c.exram
    reply = c.labels["nesp_rx"] + p.NESP_HEADER
    work = c.labels.get("WORK", 8)          # nesterm.s's WORK, unless built with another
    per_batch = work // 4                       # groups of 3 tiles drawn, and their names
    rng = random.Random(5)
    codes = list(range(256))
    rng.shuffle(codes)
    batches = []
    at = 0
    for number, (row, sprites) in enumerate([(2, 0), (5, 1), (11, 0), (16, 0), (17, 0), (29, 0),
                                             (0, 0), (14, 1), (25, 0), (8, 0)] * 24):
        first = (3 * number) % (p.NESP_TERM_GROUPS - per_batch + 1)
        chunk = [codes[(at + index) % 256] for index in range(4 * per_batch)]
        at += 4 * per_batch
        font = (number // 64) % 3               # 64 batches: every code, in each font
        batches.append(bytes((p.NESP_TERM_RUN_FONT, font))
                       + groups(row, sprites, first, chunk, rng)
                       + palettes(row, number % 20, 1 + number % 10, rng))
    # Groups that draw fewer tiles, and more of them a batch.
    batches.append(groups(4, 1, 2, [0x41, 0xC2, 0x20, 0x7E] * 3, rng, draw=1))
    batches.append(groups(7, 0, 0, [0x30, 0x31, 0x32, 0x33] * 3, rng, draw=0))
    # ExRAM runs, two in a batch, and a long one.
    batches.append(palettes(3, 0, 5, rng) + palettes(28, 25, 5, rng))
    batches.append(palettes(21, 0, 30, rng))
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
        batches.append(groups(scroll % p.NESP_TERM_RING, 0, 0, [0x48, 0x49, 0x21, 0x20], rng)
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
        c.memory[c.labels["ex_due"]] = c.byte("ex_ready")   # as the NMI does
        c.memory[c.labels["ex_ready"]] = 0
        c.call("palettes")
        model.apply(runs)
        assert c.vram[0x2000:0x2800] == model.vram[0x2000:0x2800], number
        assert c.chr_ram == model.chr, number
        assert c.exram == model.exram, number
        assert c.byte("scroll_y") == 8 * model.scroll, number
        oam = 0x200                     # nesterm.s's oam (an equate, not a label)
        for slot in range(first, 64):
            sprite = list(c.memory[oam + 4 * slot:oam + 4 * slot + 4])
            if model.oam[slot][0] == 0xFF:
                assert sprite[0] == 0xFF, (number, slot)
            else:
                assert sprite == model.oam[slot], (number, slot)
    print("WORK %d: drawing %d cycles, the NMI's writes %d" % (work, longest_draw, longest_apply))
    assert longest_draw < DRAW_MOST


def wide_groups(row, first, codes, rng):
    """A group run at the wide font: codes, eight a group, which are
    reversed at random, and for each of its tiles a number and how (its
    planes, LEFT_0 and LEFT_1), drawn or only named, at random."""
    assert len(codes) % 8 == 0
    out = bytearray((p.NESP_TERM_RUN_GROUP, row, first, len(codes) // 8))
    for at in range(0, len(codes), 8):
        out += bytes(codes[at:at + 8]) + bytes((rng.randrange(256),))
        for _ in range(3):
            how = rng.randrange(4) | (p.NESP_TERM_HOW_DRAW if rng.randrange(4) else 0)
            out += bytes((rng.randrange(1, 0xFF), how))
    return bytes(out)


def test_the_console_draws_wide_groups_as_the_model_does(rom):
    """The ROM's drawing of TERM_FONT_WIDE's groups of 8, by itself: the
    PPU's memory it leaves byte for byte the model's, for each of the 256
    codes, reversed and not, in every page and in each choice of planes;
    and how long it takes."""
    c = Console(*rom)
    c.call("mmc5_start")
    c.call("start_screen")
    c.exram_mode = 2
    model = Ppu()
    model.vram[:] = c.vram
    model.chr[:] = c.chr_ram
    model.exram[:] = c.exram
    reply = c.labels["nesp_rx"] + p.NESP_HEADER
    rng = random.Random(80)
    codes = list(range(256)) * 2
    rng.shuffle(codes)
    longest_draw = longest_apply = 0
    for number in range(1, 160):
        row = rng.randrange(p.NESP_TERM_RING)
        first = rng.randrange(p.NESP_TERM_GROUPS - 1)
        chunk = [codes[(16 * number + index) % len(codes)] for index in range(16)]
        runs = bytes((p.NESP_TERM_RUN_FONT, p.NESP_TERM_FONT_WIDE)) + wide_groups(row, first, chunk,
                                                                                  rng)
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
        assert c.vram[0x2000:0x2800] == model.vram[0x2000:0x2800], number
        assert c.chr_ram == model.chr, number
    print("wide, 2 groups: drawing %d cycles, the NMI's writes %d" % (longest_draw, longest_apply))
    assert longest_draw < DRAW_MOST


def test_ascii80_text_is_shown_and_how_fast(nesterm):
    """ASCII/80 through the firmware: 80 columns in the wide font, the
    cursor 3 pixels a column; a full screen's frames."""
    s = nesterm()
    s.stick.term_emulation(2)
    s.terminal = Terminal(80)
    s.settle()
    s.feed(b"Welcome to the NESterm BBS, now at eighty columns: " * 2 + b"\r\n\r\nLogin: ")
    s.settle()
    assert s.differences() == []
    assert s.c.oam[3] == 8 + 3 * s.terminal.column
    text = ("".join(chr(0x21 + (row + column) % 94) for column in range(80))
            for row in range(24))
    start = len(s.c.frames)
    s.feed(b"\x0c" + "\r\n".join(text).encode())
    frames = s.settle()
    assert s.differences() == []
    frames_are_good(s, s.c.frames[start + 1:])
    longest = max(frame.nmi_cycles for frame in s.c.frames[start + 1:])
    print("a full screen of 80 columns in %d frames; the longest NMI %d cycles"
          % (frames, longest))
    assert longest < VBLANK_CYCLES
    assert frames < 300
