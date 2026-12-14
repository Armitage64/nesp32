"""The game by its ticks in a session (net/ticks.inc): two consoles that
take other numbers of frames for the same game, as two in a session do
when one's NMIs take longer, play it alike, tick for tick, through the
screens whose loading and delays go by the board's speed."""

import random

from drive import probe_driving, to_title
from netplay import Table
from test_lockstep import to_race

NMI_MODE_NUMBER = "NMI_MODE_NUMBER"
NET_SESSION = 0x0007                # in the PRG RAM
RACE = 0x0750


def slow(seed):
    """Cycles more in each NMI, at random by the frame: none, or as much as
    a session's exchange at the link's own rate, or more."""
    rng = random.Random(seed)
    extra = {}
    return lambda frame: extra.setdefault(frame, rng.choice((0, 0, 1500, 4000)))


def test_two_speeds_one_game(net_console):
    """A session in which one console's NMIs are longer, by as much as
    4,000 cycles at random, through a race to its end, its results and the
    screens after them, and into the next race: the same game at every
    tick, though the two took other numbers of frames for it."""
    table = Table(net_console, console_options=({}, {"nmi_extra": slow(1)}))
    table.start()
    to_race(table)
    seen = set()
    for pads in probe_driving(start=1500, frames=9000):
        table.run(1, pads)
        seen.add(tuple(console.byte(NMI_MODE_NUMBER) for console in table.consoles))
        if all(console.byte("RACE") == 1 and console.byte(NMI_MODE_NUMBER) == 0
               for console in table.consoles):
            break
    assert {(4, 4), (1, 1)} <= seen             # the results, a load
    assert all(console.byte("RACE") == 1 for console in table.consoles)
    assert table.same_game() > 3000         # its length is the driving's
    assert len(table.consoles[1].frames) != len(table.consoles[0].frames)
    assert all(console.byte("net_mode") == 1 for console in table.consoles)


def test_the_screens_draw_in_the_vblank_in_a_session(net_console):
    """Through a race, its results and the upgrades' screen and into the
    next race, in a session: no write to the PPU's memory while it draws
    (the results' medals came out as wrong tiles), and on the race, the
    results and the upgrades no picture turned on after the PPU took its
    scroll (the upgrades' screen jumped up and down as its cursor moved).
    What the session does before each screen's NMI writes to the PPU has
    to be little (net/ticks.inc, net_nmi)."""
    table = Table(net_console)
    table.start()
    to_race(table)
    console = table.consoles[0]
    frames = []
    for pads in probe_driving(start=1500, frames=7500):
        table.run(1, pads)
        frames.append((console.frames[-1], console.byte(NMI_MODE_NUMBER)))
        if console.byte("RACE") == 1 and console.byte(NMI_MODE_NUMBER) == 0:
            break
    modes = {mode for _, mode in frames}
    assert {0, 2, 4} <= modes
    assert [mode for frame, mode in frames if frame.late_writes] == []
    assert [mode for frame, mode in frames
            if mode in (0, 2, 4) and frame.scrolled is False and frame.turned_on is not None] == []
    assert all(console.byte("net_mode") == 1 for console in table.consoles)


def test_no_session_every_nmi_a_tick(net_console):
    """With no session every NMI is a tick, as on AxROM, the opening
    screens' too: Start at the title's frame reaches it."""
    nes = net_console()
    to_title(nes)
    assert nes.bus.prg_ram[NET_SESSION] == 0
    nes.run(20)
    assert nes.tick
