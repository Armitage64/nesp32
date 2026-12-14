"""The cartridge on a simulated console with an MMC1: the file, the menu,
each program started from it with the firmware's own link and services on
the line, and reset.

The programs are not this tree's but the setup ROM, and are tested where
they come from. What is asked here is that each one is on the cartridge as
it was built, starts, and can be left; and of NES Radar, the one that
writes to the mapper, that it asks it for its own tiles and nothing else.
"""

import json
import os

import gen_cart as cart_layout
import gen_screen as layout
import nesp
import nesp_proto
import pytest
import version
from console import (BANK_SIZE, CHR_SIZE, INES_HEADER, PAD_A, PAD_B, PAD_DOWN, PAD_SELECT,
                     PAD_START, PAD_UP, PPUCTRL_NMI, PRG_START)
from nesp import Stick
from test_juke import ONE
from wire import link

PROGRAMS = cart_layout.PROGRAMS
ROMS = {"jukebox": ("cart", "jukebox", "jukebox_link.nes"),
        "wiki": ("cart", "wiki", "nespedia_link.nes"),
        "throughput": ("cart", "throughput", "linktest.nes"),
        "radar": ("cart", "radar", "nes_radar_cart.nes"),
        "npr": ("cart", "npr", "npr.nes"),
        "weather": ("cart", "weather", "weather.nes"),
        "bluesky": ("cart", "bluesky", "bluesky.nes"),
        "setup": ("setup.nes",)}
# What each says it is in its hello.
APPS = {"jukebox": b"JUKE", "wiki": b"WIKI", "throughput": b"THRU", "radar": b"RADR",
        "npr": b"NPR ", "weather": b"WTHR", "bluesky": b"BSKY", "setup": b"SETP"}
MMC1_CHR0 = 1                   # the mapper's registers, as the console numbers them
CHR_WRITES = 5                  # to set one
RAM_END = 0x0800
LAUNCH_WRITES = 15              # three registers, five writes each
STUB = cart_layout.RESET_STUB & (BANK_SIZE - 1)
VECTOR = cart_layout.RESET_VECTOR & (BANK_SIZE - 1)
TOP = cart_layout.TOP                   # an NROM-128's bank, on the cartridge


@pytest.fixture(scope="session")
def images(cart_build):
    return [cart_layout.Image(program, os.path.join(cart_build, *ROMS[program.key]))
            for program in PROGRAMS]


@pytest.fixture(scope="session")
def menu(cart_build):
    with open(os.path.join(cart_build, "cart", "menu.prg"), "rb") as handle:
        return handle.read()


@pytest.fixture(scope="session")
def rom(cart_build):
    with open(os.path.join(cart_build, "nesp32.nes"), "rb") as handle:
        return handle.read()


def choose(c, index):
    """Bring the menu's arrow to a program."""
    while c.byte("choice") != index:
        c.press(PAD_DOWN)


def program_hello(stick):
    """A program has said hello: the menu says its own first."""
    return stick.hellos and stick.app[0] != b"MENU"


def start(c, index, button=PAD_A):
    """Run a program from the menu. The console is then as lenient as the
    program needs."""
    choose(c, index)
    c.press(button, release=0)
    c.strict = False
    c.run(2, pad=0)


def registers(image):
    """The mapper's control, CHR and PRG registers as the menu leaves them
    for a program."""
    return image.control, cart_layout.mapper_page(image.program), image.program.bank


def at_menu(c):
    return (c.home and c.ctrl & PPUCTRL_NMI
            and bytes(c.vram[0x2000:0x23C0]) == bytes(cart_layout.build_screen().names))


# --- the file ----------------------------------------------------------------------

def test_the_file_is_an_mmc1_with_no_memory(rom):
    assert len(rom) == INES_HEADER + 16 * BANK_SIZE + 16 * CHR_SIZE
    assert rom[:INES_HEADER] == b"NES\x1a\x10\x10\x10\x08" + bytes(8)


def test_every_program_is_there_as_it_was_built(rom, images):
    prg = rom[INES_HEADER:INES_HEADER + 16 * BANK_SIZE]
    tiles = rom[INES_HEADER + 16 * BANK_SIZE:]
    stub = prg[-BANK_SIZE:][STUB:STUB + cart_layout.STUB_SIZE]
    for image in images:
        program = image.program
        there = prg[program.bank * BANK_SIZE:][:len(image.prg)]
        changed = {offset for offset in range(len(there)) if there[offset] != image.prg[offset]}
        expected = set()
        for top in image.tops():
            start_of_top = top - BANK_SIZE
            expected |= set(range(start_of_top + STUB, start_of_top + STUB + len(stub)))
            expected |= {start_of_top + VECTOR, start_of_top + VECTOR + 1}
            assert there[start_of_top + STUB:][:len(stub)] == stub
            assert there[start_of_top + VECTOR:][:2] == bytes((0xDA, 0xFF))
        assert changed <= expected, program.name
        assert tiles[program.page * CHR_SIZE:][:len(image.chr)] == image.chr, program.name


def test_the_menu_is_the_last_bank_as_it_was_built(rom, menu):
    assert rom[INES_HEADER + 15 * BANK_SIZE:][:BANK_SIZE] == menu


def test_a_program_with_no_room_for_the_stub_is_refused(images, menu, cart_build):
    with open(os.path.join(cart_build, "cart", "chr.bin"), "rb") as handle:
        tiles = handle.read()
    cart_layout.build_rom(menu, tiles, images)
    setup = images[-1]
    built = setup.prg
    try:
        used = bytearray(built)
        used[len(used) - BANK_SIZE + STUB] = 0x60
        setup.prg = bytes(used)
        with pytest.raises(ValueError, match="FFDA"):
            cart_layout.build_rom(menu, tiles, images)
    finally:
        setup.prg = built


def test_a_program_of_32_kb_at_an_odd_bank_is_refused(images, menu, cart_build):
    with open(os.path.join(cart_build, "cart", "chr.bin"), "rb") as handle:
        tiles = handle.read()
    image = next(image for image in images if image.program.banks == 2)
    bank = image.program.bank
    try:
        image.program.bank = bank + 1
        with pytest.raises(ValueError, match="odd bank"):
            cart_layout.build_rom(menu, tiles, images)
    finally:
        image.program.bank = bank


# --- the menu ----------------------------------------------------------------------

def test_power_on_is_the_menu(cart):
    c = cart()
    c.run(4)
    assert at_menu(c)
    assert c.mapper[:2] == [0x0E, 2 * cart_layout.MENU_PAGE]
    for index, name in enumerate(("Jukebox", "Weather", "NESradio",
                                  "NESpedia", "NES Radar", "Bluesky",
                                  "Throughput Test", "Setup")):
        assert c.line(cart_layout.LIST_ROW + cart_layout.LIST_STEP * index) == name
    assert c.line(layout.HELP_ROW) == ""         # A is the button: no help says so
    assert c.sprite() == cart_layout.arrow(0) + (c.chr.index(
        layout.tile_bytes(layout.picture_tile(layout.PICTURES["ARROW"]))) // 16,)


def test_the_header_says_main_menu(cart):
    c = cart()
    c.run(4)
    title = layout.cut_tiles(layout.font_text("MAIN MENU", 256, layout.TITLE_COLOR))
    for dy, tiles in enumerate(title):
        for column, tile in enumerate(tiles):
            number = c.tiles(layout.TITLE_ROW + dy, column, 1)[0]
            assert c.chr[16 * number:16 * number + 16] == layout.tile_bytes(tile)


def test_up_and_down_move_the_arrow_and_go_round(cart):
    c = cart()
    c.run(4)
    last = len(PROGRAMS) - 1
    for index in list(range(1, last + 1)) + [0]:
        c.press(PAD_DOWN)
        assert c.byte("choice") == index
        assert c.sprite() and c.sprite()[:2] == cart_layout.arrow(index)
    for index in range(last, 1, -1):
        c.press(PAD_UP)
        assert c.byte("choice") == index
        assert c.sprite()[:2] == cart_layout.arrow(index)
    c.run(22, pad=PAD_UP)               # the press, and held, one repeat
    assert c.byte("choice") == 0
    assert at_menu(c)


def test_a_button_held_at_reset_starts_nothing(cart):
    c = cart()
    c.run(4)
    c.pad = PAD_A
    c.reset()
    c.run(20)
    assert at_menu(c)
    c.run(2, pad=0)
    c.press(PAD_A, release=0)
    c.run(2, pad=0)
    assert not c.home


# --- the programs ------------------------------------------------------------------

@pytest.mark.parametrize("index", range(len(PROGRAMS)), ids=[p.key for p in PROGRAMS])
def test_a_program_starts_and_reset_is_the_menu_again(cart, images, index):
    image = images[index]
    key = image.program.key
    c = cart()
    stick, _ = link(c, Stick)
    c.run(4)
    before = len(c.mapper_writes)
    start(c, index, PAD_START if index % 2 else PAD_A)
    writes = c.mapper_writes[before:]
    assert len(writes) >= LAUNCH_WRITES
    assert all(pc < RAM_END for pc, _, _ in writes[:LAUNCH_WRITES])     # the menu's, from RAM
    assert not c.home

    assert (c.mapper[0], c.mapper[1], c.mapper[3]) == registers(image)
    # An NROM-128 has its bank at $8000 too on a cartridge of its own, but
    # here the setup ROM is there: nothing may be read from it.
    low_reads = []
    watching = image.program.banks == 1

    def read_low(address):
        if watching:
            low_reads.append((c.mpu.pc, address))
        # None: the read is of what is there
    c.memory.subscribe_to_read(range(PRG_START, TOP), read_low)
    if key == "wiki":
        c.run(60)
        c.press(PAD_START)              # its hello is with its first search
    c.run_until(lambda: program_hello(stick), 300)
    assert stick.app[0] == APPS[key]
    c.run(30)
    if image.program.mapper:
        # Built for the cartridge: it has asked the mapper for its tiles,
        # whole registers at a time, and for nothing else.
        own = c.mapper_writes[before + LAUNCH_WRITES:]
        assert own and len(own) % CHR_WRITES == 0
        assert {address >> 13 & 3 for _, address, _ in own} == {MMC1_CHR0}
        assert all(value < 0x80 for _, _, value in own)
        assert (c.mapper[0], c.mapper[3]) == (image.control, image.program.bank)
    else:
        # An NROM's program, which the mapper has heard nothing from: one
        # write would have changed the banks under it.
        assert len(c.mapper_writes) == before + LAUNCH_WRITES
        assert (c.mapper[0], c.mapper[1], c.mapper[3]) == registers(image)
    assert not low_reads, ["$%04X at $%04X" % (address, pc) for pc, address in low_reads[:8]]
    watching = False                    # the menu's reads, from here on, are its own

    c.reset()
    c.strict = True
    c.run(6)
    assert at_menu(c)
    assert c.byte("choice") == 0
    other = (index + 1) % len(images)
    start(c, other)
    assert not c.home
    assert (c.mapper[0], c.mapper[1], c.mapper[3]) == registers(images[other])


@pytest.mark.parametrize("with_stick", (True, False), ids=("stick", "no-stick"))
def test_setups_quit_is_the_menu_again(cart, images, with_stick):
    index = next(index for index, image in enumerate(images) if image.program.key == "setup")
    c = cart()
    if with_stick:
        stick, _ = link(c, Stick)
    c.run(4)
    start(c, index)
    if with_stick:
        c.run_until(lambda: program_hello(stick), 300)
    c.run(30)
    row = layout.MENU_ROW + len(layout.MENU_ITEMS)  # the status screen's menu, its last
    assert c.text(row, layout.LEFT + 2, 4) == "QUIT"    # on the cartridge, there is one
    for _ in range(len(layout.MENU_ITEMS)):
        c.press(PAD_DOWN)
    c.press(PAD_A)
    c.strict = True
    c.run(6)
    assert at_menu(c)
    assert c.byte("choice") == 0
    start(c, index)                             # and it can be run again
    assert not c.home
    assert (c.mapper[0], c.mapper[1], c.mapper[3]) == registers(images[index])


def test_nes_radar_has_its_splash_and_then_its_scopes_tiles(cart, images):
    index = next(index for index, image in enumerate(images) if image.program.key == "radar")
    image = images[index]
    splash, scope = image.chr[:CHR_SIZE], image.chr[CHR_SIZE:]
    assert splash != scope
    c = cart()
    stick, _ = link(c, Stick)
    c.run(4)
    start(c, index)
    c.run(20)
    first = cart_layout.mapper_page(image.program)
    assert c.mapper[1] == first and c.chr == splash
    c.run_until(lambda: program_hello(stick), 300)      # the splash is over: its editor is next
    c.run(10)
    assert c.mapper[1] == first + 2 and c.chr == scope
    # Nothing of another program's is under it, whatever it asks for.
    assert not any(c.rom_chr[page * CHR_SIZE:][:CHR_SIZE] in (splash, scope)
                   for page in range(16) if page not in (image.program.page,
                                                         image.program.page + 1))
    c.reset()
    c.strict = True
    c.run(6)
    assert at_menu(c) and c.mapper[1] == 2 * cart_layout.MENU_PAGE


def test_nes_radars_splash_is_not_skipped_by_the_start_that_chose_it(cart, images):
    index = next(index for index, image in enumerate(images) if image.program.key == "radar")
    image = images[index]
    splash = image.chr[:CHR_SIZE]
    c = cart()
    stick, _ = link(c, Stick)
    c.run(4)
    choose(c, index)
    c.run(2, pad=PAD_START)             # Start chooses it, and is held
    c.strict = False
    c.run(88)
    assert not c.home and c.chr == splash and not program_hello(stick)
    c.run(10, pad=0)
    assert c.chr == splash and not program_hello(stick)
    c.run_until(lambda: program_hello(stick), 120)      # and the splash's two seconds end it


def test_select_in_nes_radars_editor_is_the_menu_again(cart, images):
    index = next(index for index, image in enumerate(images) if image.program.key == "radar")
    c = cart()
    stick, _ = link(c, Stick)          # with no Wi-Fi: Start comes back to the editor
    c.run(4)
    start(c, index)
    c.run_until(lambda: program_hello(stick), 300)      # the splash is over: its editor is next
    c.run(30)
    assert not c.home
    # Select held from before the editor came back is not a press of it.
    c.run(4, pad=PAD_START | PAD_SELECT)
    c.run(120, pad=PAD_SELECT)
    c.run(10, pad=0)
    assert not c.home
    c.press(PAD_SELECT)
    c.strict = True
    c.run(6)
    assert at_menu(c) and c.mapper[1] == 2 * cart_layout.MENU_PAGE
    assert c.byte("choice") == 0
    start(c, index)
    assert not c.home


def test_two_programs_cannot_have_the_same_tiles(images, menu, cart_build):
    with open(os.path.join(cart_build, "cart", "chr.bin"), "rb") as handle:
        tiles = handle.read()
    radar = next(image for image in images if image.program.key == "radar")
    was = radar.program.page
    try:
        radar.program.page = 3          # its second page is the menu's
        with pytest.raises(ValueError, match="tiles"):
            cart_layout.build_rom(menu, tiles, images)
        radar.program.page = 2          # and here its first is the jukebox's
        with pytest.raises(ValueError, match="tiles"):
            cart_layout.build_rom(menu, tiles, images)
    finally:
        radar.program.page = was


def test_select_in_bluesky_s_favorites_is_the_menu_again(cart, images):
    index = next(index for index, image in enumerate(images) if image.program.key == "bluesky")
    c = cart()
    stick, _ = link(c, Stick)
    c.run(4)
    start(c, index)
    c.run_until(lambda: program_hello(stick), 300)
    c.run(10)
    c.press(PAD_START)                  # past the splash, to the favorites
    c.run(30)
    assert not c.home
    c.press(PAD_B)                      # B never leaves a program
    c.run(30)
    assert not c.home
    c.press(PAD_SELECT)
    c.strict = True
    c.run(6)
    assert at_menu(c)
    assert c.byte("choice") == 0


def test_select_in_weathers_form_is_the_menu_again_and_b_is_not(cart, images):
    index = next(index for index, image in enumerate(images) if image.program.key == "weather")
    c = cart()
    stick, _ = link(c, Stick)
    c.run(4)
    start(c, index)
    c.run_until(lambda: program_hello(stick), 300)
    c.run(60)                           # the form, all of it
    assert not c.home
    assert c.line(27).strip() == "START:SUBMIT   SELECT:MENU"  # on the cartridge, there is a menu
    c.press(PAD_B)                      # B never leaves a program
    c.run(30)
    assert not c.home
    c.press(PAD_SELECT)
    c.strict = True
    c.run(6)
    assert at_menu(c)
    assert c.byte("choice") == 0


def test_ctrl_and_escape_in_weathers_form_is_select_the_menu_again(cart, images):
    index = next(index for index, image in enumerate(images) if image.program.key == "weather")
    c = cart()
    stick, _ = link(c, Stick)
    c.run(4)
    start(c, index)
    c.run_until(lambda: stick.kbd_on, 300)
    c.run(60)                           # the form, all of it
    assert not c.home
    stick.kbd_type(bytes((nesp_proto.NESP_KEY_SELECT,)))
    c.strict = True
    c.run_until(lambda: at_menu(c), 30)
    assert c.byte("choice") == 0


def test_the_jukebox_waits_for_a_start_of_its_own(cart, images):
    index = next(index for index, image in enumerate(images) if image.program.key == "jukebox")
    c = cart()
    stick, _ = link(c, Stick)
    stick.add_track(ONE)
    c.run(4)
    choose(c, index)
    c.run(2, pad=PAD_A)                 # A chooses it, and is held
    c.strict = False
    c.run_until(lambda: program_hello(stick), 300)
    c.run(60, pad=PAD_A)
    assert c.line(17) == "> First"      # nothing plays: that A was the menu's
    c.run(10, pad=0)                    # nor once it is let go
    assert c.line(17) == "> First" and c.text(13)[9:22].strip() == ""
    c.press(PAD_START)                  # and a Start of its own plays
    c.run_until(lambda: c.text(13)[9:22].strip().startswith("0:01"), 300)


# How each looks while it waits for a Start: NPR's status line has nothing
# on it, under its menu.
WAITING = {"npr": lambda c: c.line(8) == "" and "A : PLAY" in c.screen(),
           "throughput": lambda c: "PRESS START" in c.screen()}


@pytest.mark.parametrize("button", (PAD_A, PAD_START), ids=("a", "start"))
@pytest.mark.parametrize("key", ("npr", "throughput"))
def test_the_press_that_chose_a_program_does_not_start_it(cart, images, key, button):
    index = next(index for index, image in enumerate(images) if image.program.key == key)
    c = cart()
    stick, _ = link(c, Stick)
    c.run(4)
    choose(c, index)
    c.run(2, pad=button)                # it chooses the program, and is held
    c.strict = False
    c.run_until(lambda: program_hello(stick), 300)
    c.run(60, pad=button)
    waiting = WAITING[key]
    assert waiting(c)
    c.run(30, pad=0)                    # nor once it is let go
    assert waiting(c)
    c.press(PAD_START)                  # and a Start of its own starts it
    c.run_until(lambda: not waiting(c), 120)


def test_select_in_nprs_menu_is_the_menu_again_and_b_is_not(cart, images):
    index = next(index for index, image in enumerate(images) if image.program.key == "npr")
    c = cart()
    stick, _ = link(c, Stick)
    c.run(4)
    start(c, index)
    c.run_until(lambda: program_hello(stick), 300)
    c.run(30)
    assert not c.home
    assert c.text(26).strip().endswith("SELECT : MENU")    # on the cartridge, there is a menu
    c.press(PAD_B)                      # B never leaves a program
    c.run(30)
    assert not c.home
    c.press(PAD_SELECT)
    c.strict = True
    c.run(6)
    assert at_menu(c)
    assert c.byte("choice") == 0


def test_select_in_the_jukeboxs_menu_is_the_menu_again_and_b_is_not(cart, images):
    index = next(index for index, image in enumerate(images) if image.program.key == "jukebox")
    c = cart()
    stick, _ = link(c, Stick)
    stick.add_track(ONE)
    c.run(4)
    start(c, index)
    c.run_until(lambda: program_hello(stick), 300)
    c.run(40)
    assert not c.home
    assert c.line(17) == "> First" and c.line(26) == "A : PLAY   SELECT : MENU"
    c.press(PAD_B)                      # B never leaves a program
    c.run(30)
    assert not c.home
    c.press(PAD_SELECT)
    c.strict = True
    c.run(6)
    assert at_menu(c)
    assert c.byte("choice") == 0


def test_select_in_the_throughput_test_is_the_menu_again_and_b_is_not(cart, images):
    index = next(index for index, image in enumerate(images)
                 if image.program.key == "throughput")
    c = cart()
    stick, _ = link(c, Stick)
    c.run(4)
    start(c, index)
    c.run_until(lambda: program_hello(stick), 300)
    c.run_until(lambda: "PRESS START" in c.line(26), 120)   # at the foot
    assert not c.home
    c.press(PAD_B)                      # B never leaves a program
    c.run(30)
    assert not c.home and "PRESS START" in c.line(26)
    c.press(PAD_SELECT)
    c.strict = True
    c.run(6)
    assert at_menu(c)
    assert c.byte("choice") == 0


def test_select_in_nespedias_search_is_the_menu_again(cart, images):
    index = next(index for index, image in enumerate(images) if image.program.key == "wiki")
    c = cart()
    link(c, Stick)
    c.run(4)
    start(c, index)
    c.run(60)                           # it says hello only with its first search
    assert not c.home
    help_row = bytes(c.vram[0x2400 + 32 * 28:0x2400 + 32 * 29])     # its search is in nametable 1
    assert help_row.strip(b"\0 ") == b"START : SEARCH   SELECT : MENU"   # on the cartridge, a menu
    c.press(PAD_SELECT)
    c.strict = True
    c.run(6)
    assert at_menu(c)
    assert c.byte("choice") == 0


def test_select_in_nespedias_reader_is_the_search_again(cart, images, cart_build):
    index = next(index for index, image in enumerate(images) if image.program.key == "wiki")
    state = program_labels(cart_build, "wiki")["state"]
    c = cart()
    stick, _ = link(c, Stick)
    stick.set_wifi(nesp_proto.NESP_WIFI_JOINED, address=(10, 0, 0, 2))
    c.run(4)
    start(c, index)
    c.run_until(lambda: stick.kbd_on, 300)
    c.run(10)
    c.press(PAD_START)                  # NES: the search
    c.run_until(lambda: stick.fetching, 120)
    stick.fetch_body(b'{"batchcomplete":true,"query":{"pages":[{"pageid":1,"ns":0,'
                     b'"title":"NES","index":1,"extract":"One line."}]}}')
    stick.fetch_done()
    c.run_until(lambda: c.memory[state] == 3, 300)  # STATE_READER
    c.press(PAD_SELECT)
    c.run(10)
    assert not c.home and c.memory[state] == 0      # STATE_SEARCH, not the menu


def test_ctrl_and_escape_in_nespedias_search_is_select_the_menu_again(cart, images):
    index = next(index for index, image in enumerate(images) if image.program.key == "wiki")
    c = cart()
    stick, _ = link(c, Stick)
    c.run(4)
    start(c, index)
    c.run_until(lambda: stick.kbd_on, 300)
    c.run(10)
    assert not c.home
    stick.kbd_type(bytes((nesp_proto.NESP_KEY_SELECT,)))
    c.strict = True
    c.run_until(lambda: at_menu(c), 30)
    assert c.byte("choice") == 0


def test_the_a_that_chose_nespedia_types_nothing(cart, images, cart_build):
    index = next(index for index, image in enumerate(images) if image.program.key == "wiki")
    labels = program_labels(cart_build, "wiki")
    query, query_len = labels["query"], labels["query_len"]

    def typed(held):
        c = cart()
        link(c, Stick)
        c.run(4)
        choose(c, index)
        c.run(2, pad=PAD_A)             # A chooses it, and is held, or let go at once
        c.strict = False
        c.run(90, pad=PAD_A if held else 0)
        c.run(30, pad=0)
        assert not c.home
        return bytes(c.memory[query:query + c.memory[query_len]])

    assert typed(True) == typed(False)  # no key under the cursor typed


@pytest.mark.parametrize("with_stick", (True, False), ids=("stick", "no-stick"))
def test_select_in_setup_is_the_menu_again_and_b_is_not(cart, images, with_stick):
    index = next(index for index, image in enumerate(images) if image.program.key == "setup")
    c = cart()
    if with_stick:
        stick, _ = link(c, Stick)
    c.run(4)
    start(c, index)
    if with_stick:
        c.run_until(lambda: program_hello(stick), 300)
    c.run(30)
    c.press(PAD_B)                      # B never leaves a program
    c.run(30)
    assert not c.home
    c.press(PAD_SELECT)
    c.strict = True
    c.run(6)
    assert at_menu(c)
    assert c.byte("choice") == 0


def program_labels(cart_build, key):
    """A program's own labels, which the cartridge's console has not: the
    menu's are the ones it has."""
    labels = {}
    path = os.path.join(cart_build, "cart", key, ROMS[key][-1].replace(".nes", ".labels"))
    with open(path) as handle:
        for line in handle:
            _, address, name = line.split()
            labels[name.lstrip(".")] = int(address, 16)
    return labels


def test_select_in_bluesky_s_form_is_the_menu_again(cart, images, cart_build):
    index = next(index for index, image in enumerate(images) if image.program.key == "bluesky")
    labels = program_labels(cart_build, "bluesky")
    view, fav_load = labels["view"], labels["fav_load"]
    c = cart()
    stick, _ = link(c, Stick)
    c.run(4)
    start(c, index)
    c.run_until(lambda: program_hello(stick), 300)
    c.run(10)
    c.press(PAD_START)                  # past the splash, to the favorites
    c.run_until(lambda: c.memory[view] == 1 and not c.memory[fav_load], 600)
    c.press(PAD_UP)                     # round to the last line, the way to the form
    c.press(PAD_A)
    c.run(30)
    assert not c.home and c.memory[view] == 2   # VIEW_FORM
    c.press(PAD_SELECT)
    c.strict = True
    c.run(6)
    assert at_menu(c)
    assert c.byte("choice") == 0


# --- the Bluetooth keyboard on the menu --------------------------------------------

BADGE = 0x3F15                          # the badge's colour 1, in sprite palette 1


def badge(c):
    """The badge's colour, or None while its sprites are hidden."""
    shown = [c.oam[4 * sprite] < 0xEF for sprite in range(1, 5)]
    assert len(set(shown)) == 1         # all four, or none
    return c.vram[BADGE] if shown[0] else None


def test_the_menus_hello_asks_for_kbd_and_the_keyboard_moves_the_arrow(cart, images):
    c = cart()
    stick, _ = link(c, Stick)
    c.run_until(lambda: stick.hellos, 60)
    assert stick.app[0] == b"MENU" and stick.kbd_on
    stick.kbd_type(bytes((nesp_proto.NESP_KEY_DOWN, nesp_proto.NESP_KEY_DOWN, nesp_proto.NESP_KEY_UP)))
    c.run_until(lambda: stick.kbd_unread == 0, 60)
    c.run(8)
    assert c.byte("choice") == 1 and c.home
    stick.kbd_type(bytes((nesp_proto.NESP_KEY_ENTER,)))        # Enter is A: the second program
    c.strict = False
    c.run_until(lambda: not c.home, 60)
    assert (c.mapper[0], c.mapper[1], c.mapper[3]) == registers(images[1])


def test_the_badge_says_how_the_keyboard_stands(cart):
    c = cart()
    stick, _ = link(c, Stick)
    c.run_until(lambda: stick.hellos, 60)
    c.run(40)
    assert badge(c) is None                                     # none paired
    stick.kbd_paired(b"MX KEYS S")
    stick.kbd_state = nesp_proto.NESP_KEYBOARD_CONNECTED
    c.run(40)
    assert badge(c) == layout.badge.COLORS["BLUE"]
    stick.kbd_state = nesp_proto.NESP_KEYBOARD_FAILED
    c.run(40)
    assert badge(c) == layout.badge.COLORS["YELLOW"]
    stick.kbd_state = nesp_proto.NESP_KEYBOARD_WAITING          # connecting: it flashes,
    c.run(20)                                                   # once the menu has asked
    seen = set()
    for _ in range(80):
        c.run(1)
        seen.add(badge(c))
    assert seen == {layout.badge.COLORS["BLUE"], layout.badge.COLORS["BLUE_DIM"]}
    c.run(600)                                                  # and after 10 s, grey
    assert badge(c) == layout.badge.COLORS["GREY"]


def test_the_badge_is_yellow_when_the_nesp32_stops_answering(cart):
    c = cart()
    stick, port = link(c, Stick)
    stick.kbd_paired(b"MX KEYS S")
    stick.kbd_state = nesp_proto.NESP_KEYBOARD_CONNECTED
    c.run_until(lambda: stick.hellos, 60)
    c.run(40)
    assert badge(c) == layout.badge.COLORS["BLUE"]
    c.host = None                                               # unplugged
    c.run(60)
    assert badge(c) == layout.badge.COLORS["YELLOW"] and c.home


# --- whether an update is out ------------------------------------------------------

SITE = "https://nesp32.retrobits.tv/flash/manifest.json"
FIRMWARE = "FIRMWARE UPDATE AVAILABLE"
CARTRIDGE = "CARTRIDGE UPDATE AVAILABLE"
BOTH = "UPDATES AVAILABLE"


def manifest(number):
    """The flash page's manifest, as tools/gen_web.py writes it."""
    return json.dumps({
        "name": "nesp32", "version": number, "date": "2026-11-08",
        "notes": "https://github.com/Armitage64/nesp32/releases/tag/v" + number,
        "new_install_prompt_erase": True,
        "builds": [{"chipFamily": "ESP32-S3", "parts": [{"path": "s3.bin", "offset": 0}]}],
    }, indent=2).encode()


def this_version(by=0):
    """This tree's version, the cartridge's, or one after it by its patch number."""
    major, minor, patch = version.numbers()
    return "%d.%d.%d" % (major, minor, patch + by)


def numbers(text):
    return tuple(int(part) for part in text.split("."))


def with_version(firmware):
    """A link on which the nesp32's hello says its firmware is this version."""
    def rewrite(data):
        reply = nesp.parse(data)
        if reply.svc == nesp_proto.NESP_SVC_SYS and len(reply.payload) >= 7 \
                and reply.payload[0] == nesp_proto.NESP_PROTOCOL \
                and reply.payload[5] == nesp_proto.NESP_PAYLOAD_MAX:
            payload = reply.payload[:1] + bytes(firmware) + reply.payload[4:]
            return nesp.reply_frame(reply.svc, reply.status, reply.seq, payload)
        return data
    return rewrite


def join(stick):
    stick.set_wifi(nesp_proto.NESP_WIFI_JOINED, rssi=-52, address=(192, 168, 1, 77))


def on_menu(cart, firmware=None, wifi=True, dropped=()):
    """The menu, with a nesp32 whose firmware is this version (this tree's
    if None), on Wi-Fi or not, and without these services."""
    c = cart()
    options = {"to_console": with_version(firmware)} if firmware else {}
    stick, _ = link(c, Stick, **options)
    for svc in dropped:
        stick.drop_service(svc)
    if wifi:
        join(stick)
    c.run_until(lambda: stick.hellos, 60)
    return c, stick


def site_says(c, stick, body, status=200):
    """The web site, when the nesp32 fetches the manifest."""
    c.run_until(lambda: stick.fetching, 200)
    assert stick.fetch_url == SITE
    stick.fetch_head(status, b"application/json", len(body))
    stick.fetch_body(body)
    stick.fetch_done()


def update_line(c):
    """What is under the title: which update is out, or nothing."""
    return c.line(layout.UPDATE_ROW)


def test_the_same_versions_say_nothing(cart):
    c, stick = on_menu(cart)
    site_says(c, stick, manifest(this_version()))
    c.run(120)
    assert update_line(c) == "" and stick.fetches == 1
    assert stick.app[0] == b"MENU" and stick.active(nesp_proto.NESP_SVC_HTTP)
    assert at_menu(c)


def test_a_newer_release_on_the_site_is_both(cart):
    c, stick = on_menu(cart)
    assert update_line(c) == ""
    site_says(c, stick, manifest(this_version(1)))
    c.run_until(lambda: update_line(c) == BOTH, 200)
    # Under the title, centred, in red (the second colour's tiles, in the
    # title's palette).
    assert layout.UPDATE_ROW == layout.TITLE_ROW + 1
    column = (32 - len(BOTH)) // 2
    assert c.text(layout.UPDATE_ROW, column, len(BOTH)) == BOTH
    tiles = c.tiles(layout.UPDATE_ROW, column, len(BOTH))
    assert all(tile & layout.ALT for tile in tiles)
    assert layout.palette_of(layout.UPDATE_ROW, column) == layout.PALETTE_TITLE
    assert layout.PALETTES[layout.PALETTE_TITLE][0] == 0x26                    # a light red
    assert c.home


@pytest.mark.parametrize("firmware, site, said", [
    # (The firmware and the cartridge disagreeing with no web site is
    # test_each_part_of_the_version_is_compared's.)
    # The site has the release one of them already has.
    (this_version(1), this_version(1), CARTRIDGE),
    ("0.0.1", this_version(), FIRMWARE),
    # Or one neither has.
    ("0.0.1", this_version(2), BOTH),
    (this_version(1), this_version(2), BOTH),
    # Or an older one, as when the newest firmware is being made.
    (this_version(1), "0.0.1", CARTRIDGE),
    (this_version(), "0.0.1", ""),
])
def test_the_newest_of_the_three_says_what_is_out_of_date(cart, firmware, site, said):
    c, stick = on_menu(cart, numbers(firmware), wifi=site is not None)
    if site:
        site_says(c, stick, manifest(site))
    c.run(200)
    assert update_line(c) == said
    assert stick.fetches == (1 if site else 0)


def test_each_part_of_the_version_is_compared(cart):
    major, minor, patch = version.numbers()
    for firmware, said in (((major + 1, 0, 0), CARTRIDGE),
                           ((major, minor + 1, 0), CARTRIDGE),
                           ((major, minor, patch + 1), CARTRIDGE),
                           ((major, minor, patch), ""),
                           ((0, 0, 0), FIRMWARE if (major, minor, patch) > (0, 0, 0) else "")):
        c, stick = on_menu(cart, firmware, wifi=False)
        c.run(60)
        assert update_line(c) == said, firmware
    for site, said in (("%d.0.0" % (major + 1), BOTH), ("%d.%d.0" % (major, minor + 1), BOTH),
                       ("%d.%d.200" % (major, minor - 1), "") if minor else ("0.0.0", ""),
                       ("0.0.9", "" if (major, minor) > (0, 0) else BOTH),
                       ("10.20.255", BOTH)):
        c, stick = on_menu(cart)
        site_says(c, stick, manifest(site))
        c.run(120)
        assert update_line(c) == said, site


def test_it_waits_for_wi_fi_and_asks_once(cart):
    c, stick = on_menu(cart, wifi=False)
    c.run(300)
    assert stick.fetches == 0               # not on a network yet
    join(stick)
    site_says(c, stick, manifest(this_version(1)))
    c.run_until(lambda: update_line(c) == BOTH, 300)
    c.run(400)
    assert stick.fetches == 1


def test_a_site_that_fails_says_nothing_and_is_not_asked_again(cart):
    for answer in ("404", "dropped", "no version", "not a version", "too far"):
        c, stick = on_menu(cart)
        c.run_until(lambda: stick.fetching, 200)
        if answer == "404":
            site_says(c, stick, b"<html>Not found: \"version\": \"9.9.9\"</html>", status=404)
        elif answer == "dropped":
            stick.fetch_done(ok=False, why=b"THE CONNECTION DROPPED")
        elif answer == "no version":
            site_says(c, stick, b'{"name": "nesp32"}')
        elif answer == "not a version":
            site_says(c, stick, b'{"version": "9.9"}')
        else:
            site_says(c, stick, b'{"padding": "' + b"x" * 300 + b'", "version": "9.9.9"}')
        c.run(300)
        assert update_line(c) == "" and stick.fetches == 1, answer
        assert at_menu(c)


def test_a_failed_site_still_says_what_the_firmware_says(cart):
    c, stick = on_menu(cart, numbers(this_version(1)))
    site_says(c, stick, b"<html>Not found</html>", status=404)
    c.run(200)
    assert update_line(c) == CARTRIDGE and stick.fetches == 1


@pytest.mark.parametrize("dropped", [[nesp_proto.NESP_SVC_HTTP],
                                     [nesp_proto.NESP_SVC_HTTP, nesp_proto.NESP_SVC_KBD]])
def test_a_nesp32_without_http_is_not_asked(cart, dropped):
    c, stick = on_menu(cart, numbers(this_version(1)), dropped=dropped)
    c.run(300)
    assert stick.fetches == 0
    assert update_line(c) == CARTRIDGE          # what the hello said is enough
    assert stick.active(nesp_proto.NESP_SVC_KBD) == (nesp_proto.NESP_SVC_KBD not in dropped)


def test_the_keyboard_still_moves_the_arrow_while_the_site_is_asked(cart):
    c, stick = on_menu(cart)
    c.run_until(lambda: stick.fetching, 200)
    stick.kbd_type(bytes((nesp_proto.NESP_KEY_DOWN, nesp_proto.NESP_KEY_DOWN)))
    site_says(c, stick, manifest(this_version(1)))
    c.run_until(lambda: update_line(c) == BOTH, 200)
    c.run(20)
    assert stick.kbd_unread == 0 and c.byte("choice") == 2


def test_reset_asks_again(cart):
    c, stick = on_menu(cart)
    site_says(c, stick, manifest(this_version(1)))
    c.run_until(lambda: update_line(c) == BOTH, 200)
    c.reset()
    c.run(10)
    assert update_line(c) == ""                 # the menu's screen, as it was built
    site_says(c, stick, manifest(this_version(1)))
    c.run_until(lambda: update_line(c) == BOTH, 200)
    assert stick.fetches == 2
