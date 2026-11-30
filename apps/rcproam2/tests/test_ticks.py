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
    assert table.same_game() > 4000
    assert len(table.consoles[1].frames) != len(table.consoles[0].frames)
    assert all(console.byte("net_mode") == 1 for console in table.consoles)


def test_no_session_every_nmi_a_tick(net_console):
    """With no session every NMI is a tick, as on AxROM, the opening
    screens' too: Start at the title's frame reaches it."""
    nes = net_console()
    to_title(nes)
    assert nes.bus.prg_ram[NET_SESSION] == 0
    nes.run(20)
    assert nes.tick
