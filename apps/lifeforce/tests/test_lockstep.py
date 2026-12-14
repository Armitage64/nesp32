"""A session between two simulated consoles: the game is the same on both,
whatever the network and the nesp32s do to the timing. Contra's tests
(apps/contra/tests/test_lockstep.py), for Life Force."""

import random

import pytest

from console import PAD_A, PAD_B, PAD_RIGHT
from drive import MODE_PLAY, moves
from netplay import NOT_GAME, Table
from wire import ms


def _net_rate():
    """NET_RATE, the Makefile's: the session's line the netplay ROM asks for."""
    import os
    import re
    with open(os.path.join(os.path.dirname(__file__), "..", "Makefile")) as handle:
        return int(re.search(r"^NET_RATE \?= (\d+)", handle.read(), re.M).group(1))


RATE = _net_rate()
PLAY_FRAMES = 400


def to_game(table):
    """A session starts at the title, which goes at once to a game for two
    (its jingle first), with nothing pressed."""
    for _ in range(600):
        if all(console.byte("MODE") == MODE_PLAY for console in table.consoles):
            break
        table.run(1)
    for console in table.consoles:
        assert console.byte("MODE") == MODE_PLAY
        assert console.byte("TWO_PLAYERS") == 1
        assert console.byte("STAGE") == 0


def play(table, frames=PLAY_FRAMES, seed=3):
    """Start a session and play. Returns the ticks both consoles took."""
    table.start()
    to_game(table)
    table.play(frames, moves(seed))
    return table.same_game()


@pytest.mark.parametrize("apart", [0.1, 0.9])
def test_two_consoles_play_the_same_game(net_console, apart):
    """A press is used one tick after it was read, and on a network that
    takes 5 ms to cross next to no frame waits for one, wherever the one
    console's frames fall in the other's. The delay is the nesp32s' advice
    from the first, and stays."""
    table = Table(net_console, delay=ms(5))
    table.start(apart)
    to_game(table)
    table.play(PLAY_FRAMES, moves(seed=3))
    assert table.same_game() > 0.9 * table.frames()
    assert table.stalls() <= 4
    assert table.delays() == (1, 1)
    assert table.consoles[0].samples == 0       # the game plays no samples


def test_both_players_buttons_reach_both_games(net_console):
    """The same session with other buttons on player 2's console alone is
    another game, on both."""
    def final(seed):
        table = Table(net_console)
        table.start()
        to_game(table)
        first = table.ticks(0)
        mine, theirs = moves(seed=3), moves(seed)
        for _ in range(200):
            table.run(1, pads=(next(mine)[0], next(theirs)[1]))
        assert table.same_game() > first + 150
        return table.traces[0][first + 150]
    assert final(4) != final(5)


@pytest.mark.parametrize("delay_ms, ticks", [(20, 2), (35, 3)])
def test_a_slower_network_begins_with_a_longer_delay(net_console, delay_ms, ticks):
    """The nesp32s know how long the network takes before the session
    starts, and say what delay covers it: next to no frame waits."""
    table = Table(net_console, delay=ms(delay_ms))
    assert play(table) > 0.9 * table.frames()
    assert table.delays() == (ticks, ticks)


@pytest.mark.parametrize("delay_ms, drift", [(150, 0.0005), (250, -0.0005)])
def test_a_network_slower_than_any_delay_slows_the_game_and_does_not_change_it(
        net_console, delay_ms, drift):
    table = Table(net_console, delay=ms(delay_ms), drift=drift)
    assert play(table, frames=300) > 100
    assert table.stalls() > 50


def test_a_network_that_comes_and_goes(net_console):
    rng = random.Random(5)
    table = Table(net_console, delay=lambda: ms(rng.choice((2, 5, 40, 90))))
    assert play(table) > 200


def test_replies_lost_and_damaged_on_the_line(net_console):
    rng = random.Random(9)

    def spoil(data):
        roll = rng.random()
        if roll < 0.03:
            return b""
        if roll < 0.06:
            data = bytearray(data)
            data[rng.randrange(len(data))] ^= 1 << rng.randrange(8)
            return bytes(data)
        return data

    table = Table(net_console, port_options=({"to_console": spoil}, {"to_console": spoil}))
    assert play(table) > 0.8 * table.frames()


def test_the_other_console_goes_away(net_console):
    """Its nesp32 says so, and this console starts again from the title,
    out of the session."""
    table = Table(net_console)
    play(table, frames=60)
    table.lan.cut()
    table.run(30)
    console = table.consoles[0]
    assert console.byte("net_mode") == 0
    table.run(200)
    assert console.byte("MODE") <= 2            # the title, or its demo


def test_the_nesp32_goes_quiet(net_console):
    """With no answer at all the console gives up after SILENT_FRAMES."""
    table = Table(net_console)
    play(table, frames=60)
    table.ports[0].deaf = True
    table.run(table.consoles[0].labels["SILENT_FRAMES"] - 30)
    assert table.consoles[0].byte("net_mode") == 1
    table.run(60)
    assert table.consoles[0].byte("net_mode") == 0


def test_a_stall_still_splits_the_screen(net_console):
    """The status bar is split from sprite 0 in every NMI of play, the
    stalled ones too, as the game's work would have split it: by the IRQ
    (net/split.inc) or by the game's own looks."""
    table = Table(net_console, delay=ms(200))
    table.start()
    to_game(table)
    console = table.consoles[0]
    for _ in range(300):                        # the stage on the screen, its status bar split
        if console.byte("SPLIT_ON") and not console.byte("PICTURE_DELAY"):
            break
        table.run(1)
    table.run(10)
    console.count_calls("SPLIT")
    console.count_calls("net_split")            # the IRQ's (net/split.inc)
    frames = len(console.frames)
    table.play(200, moves(seed=3))
    assert table.stalls() > 50
    splits = console.calls_of("SPLIT") + console.calls_of("net_split")
    assert splits >= len(console.frames) - frames - 2


def test_two_games_that_differ_end_the_session(net_console):
    """One tick in 256 carries a digest of each console's game in place of
    its buttons. Here one console's random number is changed under it: the
    digests differ at the next such tick, and both give the session up."""
    table = Table(net_console)
    assert play(table, frames=300) > 256        # past one check, the games alike
    for console in table.consoles:
        assert console.byte("net_mode") == 1
    console = table.consoles[0]
    console.ram[console.labels["RANDOM"]] ^= 0x55
    table.play(560, moves(seed=4))
    for console in table.consoles:
        assert console.byte("net_mode") == 0


def not_game(address):
    """Not one of the bytes that keep each console's own time (NOT_GAME)."""
    return all(not start <= address < end for start, end in NOT_GAME)


def test_games_that_differ_send_their_ram_to_the_nesp32s_log(net_console):
    """Each console's RAM, as it stood at the tick whose digests differed,
    goes to its nesp32 before the session is given up (PEER's DUMP). The
    two dumps differ where the games do: here at the random number."""
    table = Table(net_console)
    table.rams = ({}, {})
    assert play(table, frames=300) > 256
    assert [stick.peer_dump for stick in table.sticks] == [bytes(0x800)] * 2
    console = table.consoles[0]
    rng = console.labels["RANDOM"]
    console.ram[rng] ^= 0x55
    table.play(560, moves(seed=4))
    dumps = [stick.peer_dump for stick in table.sticks]
    differ = [address for address in range(0x800)
              if dumps[0][address] != dumps[1][address] and not_game(address)]
    assert rng in differ
    # Each is its console's RAM at the start of that tick, the last that
    # both consoles came to: but for what the NMI writes before the
    # exchange: its scratch, the PPU's buffer as it writes it out, the
    # split's bytes, and the tick's NMI's own (WORK_BUSY, PICTURE_DELAY).
    tick = min(max(rams) for rams in table.rams)
    labels = console.labels
    nmi = set(range(0x10)) | set(range(0x700, 0x800)) | {
        labels[name] for name in ("WORK_BUSY", "PICTURE_DELAY", "PPU_BUFFER_END")}
    for side, dump in enumerate(dumps):
        ram = table.rams[side][tick]
        assert [hex(address) for address in range(0x800) if dump[address] != ram[address]
                and not_game(address) and address not in nmi] == []


def test_a_check_tick_takes_the_buttons_of_the_tick_before(net_console):
    """The games stay alike through it, with both players' buttons held."""
    table = Table(net_console)
    table.start()
    to_game(table)
    first = table.ticks(0)
    held = (PAD_RIGHT | PAD_B, PAD_RIGHT | PAD_A)
    for _ in range(300):
        table.run(1, pads=held)
    assert table.same_game() > first + 256
    assert all(console.byte("net_mode") == 1 for console in table.consoles)


def rates(table):
    return [[period for _, period in port.rates] for port in table.ports]


def test_a_session_runs_its_line_at_the_rate_it_asks_for(net_console):
    """In its first NMI each console asks its nesp32 for the session's own
    rate, at the link's; from then on both ends of each line are at it."""
    table = Table(net_console, delay=ms(5))
    table.start()
    to_game(table)
    table.play(200, moves(seed=3))
    assert rates(table) == [[RATE], [RATE]]
    assert all(console.byte("nesp_fast") == 0x80 for console in table.consoles)
    assert table.same_game() > 0.8 * table.frames()


@pytest.mark.parametrize("entered, lives", [(True, 0x1E), (False, 0x03)])
def test_the_hosts_konami_code_carries_into_the_session(net_console, entered, lives):
    """The Konami code entered on the host's title before the session
    (CODE_LIVES, which the session's cleared RAM had on neither console)
    gives both players 30 lives on both consoles; with none, 3. The guest's
    own counts for nothing, as only controller 1 enters it in the
    original."""
    table = Table(net_console)
    boot = table.boot

    def boot_with_code(apart=0.3):
        boot(apart)
        host, guest = table.consoles
        host.bus[host.labels["CODE_LIVES"]] = 1 if entered else 0
        guest.bus[guest.labels["CODE_LIVES"]] = 0 if entered else 1
    table.boot = boot_with_code
    table.start()
    to_game(table)
    for console in table.consoles:
        assert console.bus[0x34] == lives
        assert console.bus[0x35] == lives
    table.play(100, moves(seed=3))
    assert table.same_game() > 0
