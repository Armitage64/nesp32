"""The netplay ROM's menu: what it shows, what it tells the nesp32, and that
HOST GAME on one console and JOIN GAME on the other end in one game on
both, whether they meet by a room's code or, with Select on either screen,
by an address. R.C. Pro-Am II's tests (apps/rcproam2/tests/test_menu.py),
for Life Force."""

import nesp_proto as p

from console import PAD_A, PAD_B, PAD_DOWN, PAD_RIGHT, PAD_SELECT, PAD_START, PAD_UP
from drive import MODE_PLAY, marker_row, screen_row, screen_text
from netplay import APP, Table
from test_lockstep import to_game
from wire import ms

OWN_ROW, HOST_ROW, DIGITS_ROW, MARK_ROW, STATUS_ROW = 20, 14, 12, 13, 16
HOST_GAME_ROW, LOCAL_GAME_ROW = 9, 13
LETTERS = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789"
STATUS_POLL = 16                # frames between the menu's questions
NET_MENU_ON = 0x80
MODE_TITLE = 1


def tap(table, side, pad, rest=6):
    pads = [0, 0]
    pads[side] = pad
    table.run(3, pads=tuple(pads))
    table.run(rest)


def open_menu(table, side):
    """Select for 2 PLAYERS and Start, on the title, is the menu. A console
    left at its title long enough is in the demo: Start brings it back."""
    console = table.consoles[side]
    if console.byte("MODE") != MODE_TITLE:
        tap(table, side, PAD_START, rest=30)
    assert console.byte("MODE") == MODE_TITLE
    tap(table, side, PAD_SELECT)
    tap(table, side, PAD_START, rest=3 * STATUS_POLL)
    assert console.byte("net_menu") == NET_MENU_ON
    assert "NETWORK GAME" in screen_text(console)


def test_one_player_is_the_game_with_no_menu(net_console):
    """1 PLAYER's Start is the original's: a game for one, no menu, and
    nothing said to a nesp32."""
    table = Table(net_console)
    table.boot()
    tap(table, 0, PAD_START)
    console = table.consoles[0]
    assert console.byte("net_menu") == 0
    for _ in range(300):
        if console.byte("MODE") == MODE_PLAY:
            break
        table.run(1)
    assert console.byte("MODE") == MODE_PLAY and console.byte("TWO_PLAYERS") == 0
    assert table.sticks[0].hellos == 0


def test_local_game_with_no_nesp32(net_console):
    """Nothing on port 2 answers. The menu says so, and LOCAL GAME goes on
    to a game for two on this console, as the title's Start does on the
    original."""
    table = Table(net_console)
    table.ports[0].deaf = True
    table.boot()
    open_menu(table, 0)
    console = table.consoles[0]
    table.run(10 * STATUS_POLL)
    assert screen_row(console, HOST_GAME_ROW).strip() == "HOST GAME"
    assert screen_row(console, OWN_ROW).strip() == "NO NESP32"
    tap(table, 0, PAD_A, rest=10)               # HOST GAME does nothing without one
    assert "WAITING" not in screen_text(console)
    for _ in range(2):
        tap(table, 0, PAD_DOWN)
    assert marker_row(console) == LOCAL_GAME_ROW
    tap(table, 0, PAD_A, rest=2)
    assert console.byte("net_menu") == 0 and console.byte("net_mode") == 0
    for _ in range(400):
        if console.byte("MODE") == MODE_PLAY:
            break
        table.run(1)
    assert console.byte("MODE") == MODE_PLAY and console.byte("TWO_PLAYERS") == 1
    assert console.ctrl & 0x13 == 0x10          # the game's picture: its nametable and tiles


def test_the_menu_says_hello_and_shows_the_nesp32s_address(net_console):
    table = Table(net_console)
    table.boot()
    open_menu(table, 0)
    console, stick = table.consoles[0], table.sticks[0]
    assert screen_row(console, 18).strip() == "THIS NESP32 IS AT"
    assert screen_row(console, OWN_ROW).strip() == "192.168.001.023"
    assert stick.app == (APP, 1) and stick.active(p.NESP_SVC_PEER)
    assert stick.hellos == 1
    assert marker_row(console) == HOST_GAME_ROW
    table.run(4 * STATUS_POLL)
    assert stick.hellos == 1 and stick.repeats == 0


def host_room(table, side=0):
    """HOST GAME, by a room's code: the room's code, once it is shown."""
    open_menu(table, side)
    console = table.consoles[side]
    tap(table, side, PAD_A, rest=4 * STATUS_POLL)
    assert "THE ROOM CODE IS" in screen_text(console)
    code = screen_row(console, HOST_ROW).strip()
    assert len(code) == 4 and all(letter in LETTERS for letter in code)
    return code


def enter_code(table, side, code):
    """On the join screen, from the code it shows, to this one."""
    console = table.consoles[side]
    shown = screen_row(console, DIGITS_ROW).strip()
    for place, (now, wanted) in enumerate(zip(shown, code)):
        steps = (LETTERS.index(wanted) - LETTERS.index(now)) % len(LETTERS)
        pad = PAD_UP if steps <= len(LETTERS) // 2 else PAD_DOWN
        for _ in range(steps if pad == PAD_UP else len(LETTERS) - steps):
            tap(table, side, pad, rest=2)
        if place < 3:
            tap(table, side, PAD_RIGHT, rest=2)
    assert screen_row(console, DIGITS_ROW).strip() == code


def join_room(table, side, code):
    open_menu(table, side)
    tap(table, side, PAD_DOWN)
    tap(table, side, PAD_A, rest=2 * STATUS_POLL)
    console = table.consoles[side]
    assert "JOIN THE ROOM OF CODE" in screen_text(console)
    enter_code(table, side, code)
    tap(table, side, PAD_START, rest=2)


def test_a_host_by_room_shows_its_code_and_back(net_console):
    table = Table(net_console)
    table.boot()
    code = host_room(table)
    stick = table.sticks[0]
    assert stick.lobby == p.NESP_LOBBY_HOSTING
    assert code in table.lan.rooms.rooms
    tap(table, 0, PAD_B, rest=2 * STATUS_POLL)
    assert marker_row(table.consoles[0]) == HOST_GAME_ROW
    assert stick.lobby == p.NESP_LOBBY_IDLE


def test_host_and_join_by_code_start_one_game(net_console):
    """HOST GAME on one console, the room's code entered on the other: a
    session, from the title straight into a game for two, the same on
    both."""
    table = Table(net_console, delay=ms(5))
    table.boot()
    code = host_room(table, 0)
    join_room(table, 1, code)
    assert screen_row(table.consoles[1], STATUS_ROW).strip() == "CONNECTING"
    # The host hears of player 2 when it next asks the rendezvous.
    table.run(p.NESP_PEER_POLL_MS * 60 // 1000 + 6 * STATUS_POLL)
    for side, console in enumerate(table.consoles):
        assert console.byte("net_mode") == 1
        assert console.byte("net_role") == side
    table.begun()
    to_game(table)
    table.run(300)
    assert table.same_game() > 300


def test_host_and_join_by_address_start_one_game(net_console):
    """With Select on both screens: by address."""
    table = Table(net_console)
    table.boot()
    open_menu(table, 0)
    tap(table, 0, PAD_A, rest=2 * STATUS_POLL)
    tap(table, 0, PAD_SELECT, rest=2 * STATUS_POLL)
    assert "PLAYER 2 JOINS AT" in screen_text(table.consoles[0])
    open_menu(table, 1)
    tap(table, 1, PAD_DOWN)
    tap(table, 1, PAD_A)
    tap(table, 1, PAD_SELECT, rest=3 * STATUS_POLL)
    console = table.consoles[1]
    assert screen_row(console, DIGITS_ROW).strip() == "192.168.001.042"
    for _ in range(10):
        tap(table, 1, PAD_RIGHT)
    tap(table, 1, PAD_DOWN)
    tap(table, 1, PAD_DOWN)
    tap(table, 1, PAD_RIGHT)
    tap(table, 1, PAD_UP)
    assert screen_row(console, DIGITS_ROW).strip() == "192.168.001.023"
    tap(table, 1, PAD_START, rest=6 * STATUS_POLL)
    for side, console in enumerate(table.consoles):
        assert console.byte("net_menu") == 0
        assert console.byte("net_mode") == 1
        assert console.byte("net_role") == side
    table.begun()
    to_game(table)
