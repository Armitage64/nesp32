"""The link ROM's search of Zophar's Domain, on py65, against nesp32's own
JUKE: the search screen, the results and a game's tracks as the menu,
OPEN and BACK.

The nesp32 is its firmware's code (link_harness). The Internet is the test:
it answers each fetch with pages made up in the shape of Zophar's, which
nesp32's tests/test_zophar.py makes, and a game's NSF is a tune written in
6502 here.
"""

import os
import struct
import sys

import nesp_proto as p
import pytest

import gen_ui
from conftest import NESP32
from link_harness import LinkConsole
from linked import files, press, short_track, wait_for
from nes_harness import PAD_A, PAD_B, PAD_DOWN, PAD_SELECT, PAD_START, PAD_UP

sys.path.insert(0, os.path.join(NESP32, "tests"))
from test_zophar import GAMES, SITE, ZIP_HOST, answer, game_page, nsf_file, search_page, zip_of  # noqa: E402

SEARCH_ROW = gen_ui.SEARCH_FIELD_ROW


def tune(songs=3):
    """An NSF whose song n holds a note of pulse 1, at a pitch of its own,
    for as long as it plays. INIT at $8000, PLAY (an RTS) at $8100."""
    init = bytes((0x85, 0x10,               # sta $10: the song
                  0xA9, 0x01, 0x8D, 0x15, 0x40,     # pulse 1 on
                  0xA9, 0xBF, 0x8D, 0x00, 0x40,     # constant volume 15
                  0xA5, 0x10, 0x0A, 0x0A, 0x0A, 0x0A, 0x09, 0x0F,
                  0x8D, 0x02, 0x40,         # its period's low byte, by the song
                  0xA9, 0x01, 0x8D, 0x03, 0x40,     # and its high, which starts it
                  0x60))
    rom = bytearray(0x101)
    rom[:len(init)] = init
    rom[0x100] = 0x60
    header = bytearray(0x80)
    header[0:5] = b"NESM\x1a"
    header[5], header[6], header[7] = 1, songs, 1
    struct.pack_into("<HHH", header, 8, 0x8000, 0x8000, 0x8100)
    header[0x0E:0x12] = b"Tune"
    struct.pack_into("<H", header, 0x6E, 16639)
    return bytes(header) + bytes(rom)


TUNE = tune()
M3U = b"\n".join((b"Tune.nsf::NSF,1,First,0:00:02,,0:00:01",
                   b"Tune.nsf::NSF,3,Third,0:00:01,,",
                   b"Tune.nsf::NSF,2,,0:00:03,,0:00:00"))
KB = gen_ui.KEYBOARD


def tap(machine, buttons):
    press(machine, buttons)
    machine.run(2)


def text(machine, address, length):
    return bytes(machine.vram[address:address + length]).decode("latin-1")


def field(machine):
    return text(machine, KB.address(KB.field_column, KB.field_row), KB.query_max)


def search_status(machine):
    return text(machine, KB.address(KB.status_column, KB.status_row), KB.columns).strip()


def list_rows(machine):
    return [machine.screen_text(gen_ui.LIST_COLUMN, gen_ui.LIST_ROW + row,
                                gen_ui.LIST_WIDTH).rstrip("\x00 ")
            for row in range(gen_ui.LIST_ROWS)]


def top_lines(machine):
    """The cursor's names, where a track's game and name go."""
    return (machine.screen_text(gen_ui.GAME_COLUMN, gen_ui.GAME_ROW, gen_ui.TITLE_MAX).strip(),
            machine.screen_text(gen_ui.TITLE_COLUMN, gen_ui.TITLE_ROW, gen_ui.TITLE_MAX).strip())


def palettes(machine):
    """The first two background palettes as the PPU has them, from $3F01."""
    return list(machine.vram[0x3F01:0x3F08])


def searching(machine):
    return machine.byte("screen") == 1


def settled(machine):
    """The menu is up, all of it."""
    return (not searching(machine) and machine.byte("view") == 0
            and not machine.byte("menu_new") and not machine.byte("paint_rows")
            and not machine.byte("row_dirty") and not machine.byte("text_pending")
            and not machine.byte("opening"))


def requests(machine, op):
    return [payload for service, request, payload in machine.requests()
            if (service, request) == (p.NESP_SVC_JUKE, op)]


@pytest.fixture
def machine(link_rom):
    """A console with its menu up, and a nesp32 on Wi-Fi with two files."""
    tracks = [("Game - First", short_track()), ("Game - Second", short_track())]
    machine = LinkConsole(*link_rom, tracks=files(tracks))
    machine.stick.set_wifi(p.NESP_WIFI_JOINED, address=(10, 0, 0, 2))
    wait_for(machine, lambda: machine.byte("greeted") and settled(machine), limit=120)
    return machine


def open_search(machine):
    """Up from the first track to SEARCH, and A."""
    tap(machine, PAD_UP)
    wait_for(machine, lambda: settled(machine), limit=60)
    assert list_rows(machine)[0] == "> [SEARCH INTERNET]"
    tap(machine, PAD_A)
    wait_for(machine, lambda: searching(machine) and not machine.byte("draw_len")
             and field(machine).startswith(gen_ui.SEARCH_DEFAULT), limit=120)


def found(machine, games=GAMES):
    """The search screen up, Start, and the nesp32 answered with games."""
    open_search(machine)
    tap(machine, PAD_START)
    wait_for(machine, lambda: machine.stick.fetch_wants_head, limit=30)
    assert machine.stick.fetch_url == (
        SITE + "/music/search?search=%s&search_consoleid=1" % gen_ui.SEARCH_DEFAULT)
    answer(machine.stick, search_page(games))


def opened(machine, row=0, data=None):
    """The cursor down to `row` of the results, A, and the game's page and
    zip as the Internet's answer."""
    if data is None:
        data = zip_of([("Tune.nsf", TUNE), ("Tune.m3u", M3U)])
    for _ in range(row):
        tap(machine, PAD_DOWN)
    tap(machine, PAD_A)
    wait_for(machine, lambda: machine.stick.fetch_wants_head, limit=30)
    assert machine.stick.fetch_url == SITE + "/music/nintendo-nes-nsf/" + GAMES[row][0]
    answer(machine.stick, game_page(GAMES[row][0], "Game", ["A", "B", "C"]))
    wait_for(machine, lambda: machine.stick.fetch_url.startswith(ZIP_HOST)
             and machine.stick.fetch_wants_head, limit=30)
    answer(machine.stick, data, length=len(data))


# --- the search screen --------------------------------------------------------------

def test_the_files_menu_begins_with_search_and_a_there_is_the_search_screen(machine):
    open_search(machine)
    assert machine.byte("ppu_base") == 0x92     # nametable 2, the second tiles, NMI on
    assert palettes(machine)[:3] == list(gen_ui.SEARCH_PALETTES[0])    # NESpedia's colours
    # No Bluetooth keyboard: the field is filled for Start.
    assert field(machine) == gen_ui.KEYBOARD.field_text(gen_ui.SEARCH_DEFAULT)
    assert requests(machine, p.NESP_JUKE_CHOOSE) == []


def test_start_searches_and_the_results_are_the_menu(machine):
    found(machine)
    wait_for(machine, lambda: settled(machine), limit=120)
    assert requests(machine, p.NESP_JUKE_SEARCH)[0][1:] == gen_ui.SEARCH_DEFAULT.encode()
    assert machine.byte("ppu_base") == 0x80 and machine.byte("menu_list") == p.NESP_LIST_RESULTS
    assert list_rows(machine)[:5] == ["> Dr. Mario", "  Mega Man 2",
                                      "  AD&D Heroes of the Lance",
                                      "  Ninja Jajamaru-kun ? Caf?", ""]
    assert top_lines(machine) == ("Dr. Mario", "1990 Nintendo")
    tap(machine, PAD_DOWN)
    wait_for(machine, lambda: settled(machine), limit=60)
    assert top_lines(machine) == ("Mega Man 2", "1988 Capcom")


def test_the_search_is_asked_again_until_it_has_ended_not_every_frame(machine):
    open_search(machine)
    tap(machine, PAD_START)
    machine.run(60)
    asked = requests(machine, p.NESP_JUKE_SEARCH)
    assert 6 <= len(asked) <= 9 and len(set(asked)) == 1      # every eighth frame
    assert search_status(machine) == "SEARCHING..."
    assert machine.stick.fetches == 1


def test_a_search_that_finds_nothing_says_so_on_the_search_screen(machine):
    found(machine, games=[])
    wait_for(machine, lambda: search_status(machine) == "NOTHING FOUND", limit=60)
    assert searching(machine) and machine.byte("state") == 0     # and another can be typed


def test_a_nesp32_with_no_wi_fi_says_so(machine):
    machine.stick.set_wifi(p.NESP_WIFI_IDLE)
    open_search(machine)
    tap(machine, PAD_START)
    wait_for(machine, lambda: search_status(machine) == "THE NESP32 HAS NO WI-FI", limit=60)


def test_b_deletes_and_never_leaves(machine):
    open_search(machine)
    for _ in range(len(gen_ui.SEARCH_DEFAULT) + 2):
        tap(machine, PAD_B)
    machine.run(20)
    assert field(machine) == gen_ui.KEYBOARD.field_text("") and searching(machine)


def test_select_is_the_menu_again_with_the_words_kept(machine):
    open_search(machine)
    tap(machine, PAD_SELECT)
    wait_for(machine, lambda: settled(machine), limit=60)
    # As after any change of list: at the track play would start.
    assert list_rows(machine)[:3] == ["  [SEARCH INTERNET]", "> First", "  Second"]
    assert machine.byte("ppu_base") == 0x80
    assert palettes(machine) == [color for palette in gen_ui.PALETTES[:2]   # the player's
                                 for color in (gen_ui.BACKDROP,) + tuple(palette)][1:]
    tap(machine, PAD_UP)
    tap(machine, PAD_A)
    wait_for(machine, lambda: searching(machine) and not machine.byte("draw_len"), limit=60)
    assert field(machine) == gen_ui.KEYBOARD.field_text(gen_ui.SEARCH_DEFAULT)


def test_select_during_a_search_gives_it_up_and_its_results_do_not_follow(machine):
    open_search(machine)
    tap(machine, PAD_START)
    wait_for(machine, lambda: machine.stick.fetch_wants_head, limit=30)
    tap(machine, PAD_SELECT)
    wait_for(machine, lambda: settled(machine), limit=60)
    answer(machine.stick, search_page(GAMES))       # they come after all
    machine.run(60)
    assert settled(machine) and machine.byte("menu_list") == p.NESP_LIST_FILES
    assert list_rows(machine)[:3] == ["  [SEARCH INTERNET]", "> First", "  Second"]


def test_on_the_cartridge_select_on_the_search_screen_is_back_too(link_rom):
    tracks = [("Game - First", short_track())]
    machine = LinkConsole(*link_rom, tracks=files(tracks))
    machine.run(2)                                  # no cartridge's stub here: on_cart by hand
    machine.memory[machine.labels["on_cart"]] = 1
    wait_for(machine, lambda: machine.byte("greeted") and settled(machine), limit=120)
    open_search(machine)
    tap(machine, PAD_SELECT)
    wait_for(machine, lambda: settled(machine), limit=60)     # the menu, not the cartridge's


# --- a game -----------------------------------------------------------------------------

def test_a_on_a_result_opens_it_and_its_tracks_are_the_menu(machine):
    found(machine)
    wait_for(machine, lambda: settled(machine), limit=120)
    opened(machine)
    wait_for(machine, lambda: settled(machine) and machine.byte("menu_list") == p.NESP_LIST_GAME,
             limit=120)
    assert list_rows(machine)[:4] == ["> First", "  Third", "  Track 2", ""]
    assert top_lines(machine) == ("Dr. Mario", "First")


def test_a_game_s_track_plays(machine):
    found(machine)
    wait_for(machine, lambda: settled(machine), limit=120)
    opened(machine)
    wait_for(machine, lambda: settled(machine) and machine.byte("menu_list") == p.NESP_LIST_GAME,
             limit=120)
    tap(machine, PAD_A)
    machine.run_until_played(60)
    assert requests(machine, p.NESP_JUKE_CHOOSE) == [bytes((0,))]
    assert top_lines(machine) == ("Dr. Mario", "First")
    # The tune's note: pulse 1 at constant volume 15, and its pitch.
    writes = [write for frame in machine.played_frames() for write in frame]
    assert (0x00, 0xBF) in writes and any(reg == 0x03 for reg, _ in writes)


def test_a_game_that_needs_a_chip_says_so_and_the_results_stay(machine):
    found(machine)
    wait_for(machine, lambda: settled(machine), limit=120)
    opened(machine, data=zip_of([("Game.nsf", nsf_file(chips=1))]))
    wait_for(machine, lambda: settled(machine), limit=120)
    assert machine.byte("menu_list") == p.NESP_LIST_RESULTS
    assert top_lines(machine)[1] == "NEEDS VRC6"


def test_b_while_a_game_opens_gives_it_up_and_a_again_opens_it_with_no_fetch(machine):
    """The nesp32 carries on and takes the game, but the menu stays on the
    results; the game is the menu only when the console asks for it."""
    found(machine)
    wait_for(machine, lambda: settled(machine), limit=120)
    tap(machine, PAD_A)
    wait_for(machine, lambda: machine.stick.fetch_wants_head, limit=30)
    assert machine.byte("opening")
    tap(machine, PAD_B)
    wait_for(machine, lambda: settled(machine), limit=60)
    answer(machine.stick, game_page(GAMES[0][0], "Game", ["A", "B", "C"]))  # they come after all
    wait_for(machine, lambda: machine.stick.fetch_url.startswith(ZIP_HOST)
             and machine.stick.fetch_wants_head, limit=30)
    data = zip_of([("Tune.nsf", TUNE), ("Tune.m3u", M3U)])
    answer(machine.stick, data, length=len(data))
    machine.run(60)
    fetches = machine.stick.fetch_id
    tap(machine, PAD_DOWN)          # the names of the row asked for: of the results still
    machine.run(60)
    assert settled(machine) and machine.byte("menu_list") == p.NESP_LIST_RESULTS
    assert list_rows(machine)[:2] == ["  " + GAMES[0][1], "> " + GAMES[1][1]]
    assert top_lines(machine)[0] == GAMES[1][1]
    tap(machine, PAD_UP)
    wait_for(machine, lambda: settled(machine), limit=60)
    tap(machine, PAD_A)
    wait_for(machine, lambda: settled(machine) and machine.byte("menu_list") == p.NESP_LIST_GAME,
             limit=60)
    assert machine.stick.fetch_id == fetches
    assert list_rows(machine)[:4] == ["> First", "  Third", "  Track 2", ""]


def test_b_goes_back_from_the_game_to_the_results_to_the_search(machine):
    found(machine)
    wait_for(machine, lambda: settled(machine), limit=120)
    opened(machine, row=1)
    wait_for(machine, lambda: settled(machine) and machine.byte("menu_list") == p.NESP_LIST_GAME,
             limit=120)
    tap(machine, PAD_B)
    wait_for(machine, lambda: settled(machine) and machine.byte("menu_list") == p.NESP_LIST_RESULTS,
             limit=120)
    assert list_rows(machine)[1] == "> Mega Man 2"                # at the game it opened
    tap(machine, PAD_B)
    wait_for(machine, lambda: searching(machine), limit=120)
    assert field(machine).startswith(gen_ui.SEARCH_DEFAULT)      # with its words
    assert len(requests(machine, p.NESP_JUKE_BACK)) == 2


def test_words_typed_on_a_bluetooth_keyboard_are_the_search(machine):
    """Backspace takes the field's words back, letters are typed as they
    are, and Enter searches."""
    open_search(machine)
    keys = bytes((p.NESP_KEY_BACKSPACE,)) * len(gen_ui.SEARCH_DEFAULT) + b"Zelda"
    machine.stick.kbd_type(keys)
    wait_for(machine, lambda: field(machine).startswith("Zelda_"), limit=120)
    machine.stick.kbd_type(bytes((p.NESP_KEY_ENTER,)))
    wait_for(machine, lambda: machine.stick.fetch_wants_head, limit=60)
    assert machine.stick.fetch_url == SITE + "/music/search?search=Zelda&search_consoleid=1"


def test_the_search_screen_s_writes_end_inside_vblank(machine):
    from test_ui import PPU_WRITE_BUDGET
    machine.ppu_write_offsets.clear()
    open_search(machine)
    machine.run(60)                                 # the cursor's colour pulses
    assert 0 < max(machine.ppu_write_offsets) < PPU_WRITE_BUDGET


def foot(machine):
    return machine.screen_text(gen_ui.FOOT_COLUMN, gen_ui.HELP_ROW, gen_ui.FOOT_WIDTH).strip()


def credit(machine):
    """The credit's row under the foot, as tiles."""
    start = gen_ui.address(gen_ui.CREDIT_COLUMN, gen_ui.CREDIT_ROW)
    return bytes(machine.vram[start:start + gen_ui.CREDIT_TILES])


CREDIT = gen_ui.build_screens()[0].credit
NO_CREDIT = bytes(gen_ui.CREDIT_TILES)


def test_the_foot_says_what_a_does_on_the_row_the_cursor_is_on(machine):
    """And Zophar's is credited under it on a search's results alone."""
    from test_ui import PPU_WRITE_BUDGET
    machine.ppu_write_offsets.clear()
    feet = dict(gen_ui.FOOT_TEXT)
    wait_for(machine, lambda: foot(machine) == feet["ALONE"], limit=30)   # at a track
    assert credit(machine) == NO_CREDIT and len(set(CREDIT)) == gen_ui.CREDIT_TILES
    tap(machine, PAD_UP)
    wait_for(machine, lambda: settled(machine) and foot(machine) == feet["SEARCH"], limit=60)
    tap(machine, PAD_DOWN)
    wait_for(machine, lambda: settled(machine) and foot(machine) == feet["ALONE"], limit=60)
    tap(machine, PAD_UP)
    tap(machine, PAD_A)
    wait_for(machine, lambda: searching(machine), limit=60)
    tap(machine, PAD_START)
    wait_for(machine, lambda: machine.stick.fetch_wants_head, limit=30)
    answer(machine.stick, search_page(GAMES))
    wait_for(machine, lambda: settled(machine) and foot(machine) == feet["OPEN"], limit=120)
    assert credit(machine) == CREDIT
    opened(machine)
    wait_for(machine, lambda: settled(machine) and machine.byte("menu_list") == p.NESP_LIST_GAME
             and foot(machine) == feet["GAME"], limit=120)
    assert credit(machine) == NO_CREDIT
    tap(machine, PAD_B)
    wait_for(machine, lambda: settled(machine) and foot(machine) == feet["OPEN"], limit=120)
    assert credit(machine) == CREDIT
    assert 0 < max(machine.ppu_write_offsets) < PPU_WRITE_BUDGET


def test_on_the_cartridge_the_files_feet_say_select_is_its_menu(link_rom):
    tracks = [("Game - First", short_track())]
    machine = LinkConsole(*link_rom, tracks=files(tracks))
    machine.run(2)                                  # no cartridge's stub here: on_cart by hand
    machine.memory[machine.labels["on_cart"]] = 1
    wait_for(machine, lambda: machine.byte("greeted") and settled(machine), limit=120)
    feet = dict(gen_ui.FOOT_TEXT)
    wait_for(machine, lambda: foot(machine) == feet["CART"], limit=30)
    tap(machine, PAD_UP)
    wait_for(machine, lambda: foot(machine) == feet["SEARCH_CART"], limit=60)
