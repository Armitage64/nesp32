"""A session between two simulated consoles, each with a nesp32 and a
network between: the game is the same on both, tick for tick, whatever
the network and the nesp32s do to the timing. After Rescue Rangers'
tests (apps/rescuerangers/tests/test_lockstep.py)."""

import pytest

from drive import PAD_B, PAD_LEFT, PAD_RIGHT, PAD_START
from netplay import NOT_GAME, Table
from wire import ms

NMI_MODE_NUMBER = "NMI_MODE_NUMBER"
RACE_MODE = 0
INITIALS_MODE = 3
NET_SESSION = 0x0007            # in the PRG RAM (net/ticks.inc)


def modes(table):
    return tuple(console.byte(NMI_MODE_NUMBER) for console in table.consoles)


def to_race(table):
    """From a session's start to a race for two: the initials screen, where
    player 2 is in already (net_join), and each player's Start confirms
    their initials; then the screen before the race, which
    Start on player 1's console moves on from. Presses are held for a
    while, as a network that stalls may make a short one no tick at all."""
    for _ in range(600):
        if modes(table) == (INITIALS_MODE, INITIALS_MODE):
            break
        table.run(1)
    assert modes(table) == (INITIALS_MODE, INITIALS_MODE)
    table.run(60)
    script = [(0, PAD_START)] * 20 + [(0, 0)] * 30 + [(0, PAD_START)] * 8 + [(0, 0)] * 60
    script += ([(PAD_START, 0)] * 8 + [(0, 0)] * 60) * 2
    for pads in script:
        table.run(1, pads)
    for _ in range(80):
        if modes(table) == (RACE_MODE, RACE_MODE):
            break
        table.run(8, (PAD_START, 0))
        table.run(30)
    assert modes(table) == (RACE_MODE, RACE_MODE)


def drive(table, frames):
    """The gas on both, and some steering."""
    for frame in range(frames):
        turn = frame // 90 % 4
        steer = PAD_LEFT if turn == 1 else PAD_RIGHT if turn == 3 else 0
        table.run(1, (PAD_B | steer, PAD_B | (steer ^ (PAD_LEFT | PAD_RIGHT) if steer else 0)))


@pytest.mark.parametrize("delay", [ms(10), ms(40)])
def test_a_race_for_two(net_console, delay):
    """A session to a race, and a while of it: the same game on both
    consoles at every tick, both in the race, the session still up."""
    table = Table(net_console, delay=delay)
    table.start()
    to_race(table)
    drive(table, 900)
    ticks = table.same_game()
    assert ticks > 1000
    for console in table.consoles:
        assert console.byte("net_mode") == 1
        assert console.byte(NMI_MODE_NUMBER) == RACE_MODE


PLAYER_STATE = 0x90             # 4 on the initials screen: 0 not in, 1-3 a letter, 4 done
INITIALS_DONE = 4


def test_both_players_are_in_as_the_initials_screen_comes_up(net_console):
    """In a session both players have joined the race by themselves, as if
    each one's Start had been held, by the time the initials screen is up,
    with no button pressed on either console: player 1 cannot start the
    race without player 2. Each is at their first letter, not done with
    them, and the same on both consoles."""
    table = Table(net_console)
    table.start()
    for _ in range(600):
        if modes(table) == (INITIALS_MODE, INITIALS_MODE):
            break
        table.run(1)
    table.run(60)
    for console in table.consoles:
        assert console.ram[PLAYER_STATE] not in (0, INITIALS_DONE)
        assert console.ram[PLAYER_STATE + 1] not in (0, INITIALS_DONE)
        assert console.ram[PLAYER_STATE + 2] == 0
        assert console.ram[PLAYER_STATE + 3] == 0
    assert table.same_game() > 50


def longer(frame):
    """Cycles more in an NMI: 4,000 in one frame in 6, so that the race's
    NMI runs past the next vblank now and then, as on a busy stretch of
    track."""
    return 4000 if frame % 6 == 0 else 0


def test_the_status_bar_holds_in_frames_with_no_nmi(net_console):
    """In a session's race some frames come while the NMI before is still
    at work, and have no NMI of their own, which would have split the
    screen: the MMC5's scanline IRQ makes the split in them (net_irq). In
    every frame of the race the top 8 lines are the status bar's nametable,
    the console's second. (Race 1 seldom runs that long any more: here
    both consoles' NMIs are made longer now and then.)"""
    table = Table(net_console, console_options=({"nmi_extra": longer}, {"nmi_extra": longer}))
    table.start()
    to_race(table)
    starts = [len(console.frames) for console in table.consoles]
    drive(table, 400)
    for side, console in enumerate(table.consoles):
        frames = console.frames[starts[side]:]
        assert sum(1 for frame in frames if not frame.nmi_cycles) > 5
        assert [number for number, frame in enumerate(frames) if 0 in frame.top_pages] == []
        assert console.irqs > len(frames)


SPRITES_OF_LINE_0 = 2273 + 113 + 22    # cycles into a frame: line 0's sprites are looked for


def picture_in_time(frames):
    """The frames whose NMI ran (net/ticks.inc, net_nmi; the stub's NMI)
    but did not have the picture on as it began, so that the PPU took no
    scroll for it and it jumped (the race's NMI turns it off to write its
    tiles); or whose sprites' DMA was not done by line 0's sprites."""
    return [number for number, frame in enumerate(frames)
            if frame.scrolled is False
            or (frame.dma_end is not None and frame.dma_end > SPRITES_OF_LINE_0)]


def test_the_race_has_its_picture_on_in_time_in_a_session(net_console):
    """The race's NMI writes its tiles with the picture off, and has to
    turn it on before the PPU takes the frame's scroll, with its sprites'
    DMA done before line 0's: the original does with little to spare, and
    what the netplay adds to the NMI made the picture jump up and down.
    In a session's race, every frame."""
    table = Table(net_console)
    table.start()
    to_race(table)
    starts = [len(console.frames) for console in table.consoles]
    drive(table, 400)
    for side, console in enumerate(table.consoles):
        assert picture_in_time(console.frames[starts[side]:]) == []


def test_the_race_has_its_picture_on_in_time_with_no_session(net_console):
    """And with LOCAL GAME, a race for two on one console."""
    from drive import local_game, probe_driving, to_title
    nes = net_console()
    to_title(nes)
    local_game(nes)
    start = len(nes.frames)
    for pads in probe_driving(start=1450, frames=400):
        nes.run(1, pads=pads)
    frames = nes.frames[start:]
    assert all(frame.scrolled is not None for frame in frames)
    assert picture_in_time(frames) == []


def test_the_race_writes_its_tiles_to_the_playfields_nametable(net_console):
    """The status bar's nametable, the console's second, is one tile
    throughout, and the race writes its new rows and columns of tiles to
    the playfield's, the first: in a session too, where the split's IRQ
    picks the status bar's for each frame's top and the NMI has to pick
    the playfield's again before it writes."""
    table = Table(net_console)
    table.start()
    to_race(table)
    drive(table, 30)
    pages = [bytes(console.vram[0x2400:0x27C0]) for console in table.consoles]
    drive(table, 300)
    for console, page in zip(table.consoles, pages):
        assert len(set(page)) == 1
        assert bytes(console.vram[0x2400:0x27C0]) == page


def _net_rate():
    """NET_RATE, the Makefile's: the session's line the netplay ROM asks for."""
    import os
    import re
    with open(os.path.join(os.path.dirname(__file__), "..", "Makefile")) as handle:
        return int(re.search(r"^NET_RATE \?= (\d+)", handle.read(), re.M).group(1))


RATE = _net_rate()
CAR_X = 0x0504                  # a car's place across the track: in the digest's pages


def race(table, frames=300):
    """A session to a race for two, and a while of it. The ticks both
    consoles took, the game alike on both before each."""
    table.start()
    to_race(table)
    drive(table, frames)
    return table.same_game()


def not_game(address):
    """Not one of the bytes that keep each console's own time (NOT_GAME)."""
    return all(not start <= address < end for start, end in NOT_GAME)


def test_two_games_that_differ_end_the_session(net_console):
    """One tick in 256 carries a digest of each console's game in place of
    its buttons. Here a car is moved under one console: the digests differ
    at the next such tick, and both give the session up."""
    table = Table(net_console)
    assert race(table) > 256                    # past one check, the games alike
    for console in table.consoles:
        assert console.byte("net_mode") == 1
    table.consoles[0].ram[CAR_X] ^= 0x10
    drive(table, 560)
    for console in table.consoles:
        assert console.byte("net_mode") == 0
        assert console.bus.prg_ram[NET_SESSION] == 0


def test_games_that_differ_send_their_ram_to_the_nesp32s_log(net_console):
    """Each console's RAM, as it stood at the tick whose digests differed,
    goes to its nesp32 before the session is given up (PEER's DUMP), which
    the nesp32 logs and keeps over power-off in its flash, for the web
    site's log page. The two dumps differ where the games do: here the car
    moved, at least."""
    table = Table(net_console)
    table.rams = ({}, {})
    assert race(table) > 256
    # Nothing is sent while the games are alike, nor as a session starts.
    assert [stick.peer_dump for stick in table.sticks] == [bytes(0x800)] * 2
    table.consoles[0].ram[CAR_X] ^= 0x10
    drive(table, 560)
    dumps = [stick.peer_dump for stick in table.sticks]
    differ = [address for address in range(0x800)
              if dumps[0][address] != dumps[1][address] and not_game(address)]
    assert CAR_X in differ
    # Each is its console's RAM at the start of that tick, the last that
    # both consoles came to.
    tick = min(max(rams) for rams in table.rams)
    for side, dump in enumerate(dumps):
        ram = table.rams[side][tick]
        assert [hex(address) for address in range(0x800)
                if dump[address] != ram[address] and not_game(address)] == []


def test_a_session_runs_its_line_at_the_rate_it_asks_for(net_console):
    """In its first exchange each console asks its nesp32 for the session's
    own rate, at the link's; from then on both ends of each line are at it."""
    table = Table(net_console, delay=ms(5))
    race(table, frames=100)
    assert [[period for _, period in port.rates] for port in table.ports] == [[RATE], [RATE]]
    assert all(console.byte("nesp_fast") == 0x80 for console in table.consoles)


def test_what_a_console_did_before_a_session_is_not_in_it(net_console):
    """A session starts both consoles from the state of one switched on:
    what one did before (here, bytes of its RAM written, its stack's page
    too) is not in the game."""
    table = Table(net_console)
    table.boot()
    for address in (0x0150, 0x0310, 0x0504, 0x06E5, 0x07F0):
        table.consoles[0].ram[address] = 0xA5
    table.boot = lambda apart=0.3: None         # already at the title
    assert race(table, frames=100) > 300


def heard(nes, have, buttons):
    """net_heard_one (net/session.inc) run on its own, with the tick that
    carries the digests next to take and the other's buttons here up to
    `have` ticks past it: whether it kept `buttons` as the next of them."""
    mpu = nes.mpu
    nes.write_mmc5(0x5115, 0x80 + NET_CODE_BANK * 4)       # bank 8, both halves
    nes.write_mmc5(0x5117, 0x80 + NET_CODE_BANK * 4 + 2)
    tick = nes.labels["CHECK_TICK"]
    nes.bus[nes.labels["net_tick"]] = tick
    nes.bus[nes.labels["net_have"]] = (tick + have) & 0xFF
    done = 0x0FF0                   # a return address no code is at
    mpu.sp = 0xF0
    nes.bus[0x1F0] = (done - 1) >> 8
    nes.bus[0x1EF] = (done - 1) & 0xFF
    mpu.sp = 0xEE
    mpu.pc, mpu.a = nes.labels["net_heard_one"], buttons
    for _ in range(200):
        if mpu.pc == done:
            break
        mpu.step()
    assert mpu.pc == done
    return not mpu.p & mpu.CARRY


NET_CODE_BANK = 8


def test_the_buttons_before_the_digests_tick_are_kept(net_console):
    """The tick that carries the digests takes the buttons of the tick
    before it, still in the ring: the other's buttons 7 ticks on, which
    would go in their place, wait (net_heard_one), or the two consoles take
    that tick with different buttons. Seen on two consoles at a delay of
    5 after a network outage of nearly 3 s (2026-12-04); here the ring as
    it was then."""
    nes = net_console()
    nes.run(5)
    ring = nes.labels["net_remote"]
    before = (nes.labels["CHECK_TICK"] - 1) & 7
    nes.bus[ring + before] = 0x41
    assert heard(nes, 6, 0x99)                     # the 6th on: kept
    nes.run(1)
    assert not heard(nes, 7, 0x99)                 # the 7th on, in its place: waits
    assert nes.bus[ring + before] == 0x41
