"""The game by its ticks in a session (net/ticks.inc): two consoles that
take other numbers of frames for the same game, as two in a session do
when one's exchanges take longer or it stalls, play it alike, tick for
tick, through the screens whose loading and delays go by the board's
speed."""

import random
from itertools import islice

import pytest

from drive import (POKE_AT, PAD_START, TITLE_SEEN_AT, from_title, moves, play_ticks, press,
                   probe_driving, to_title)

NET_SESSION = 0x0007                # in the PRG RAM
NMI_MODE_NUMBER = 0x0755
RACE = 0x0750


def slow(seed):
    """Cycles more in each NMI, at random by the frame: none, or as much as
    a session's exchange at the link's own rate, or more."""
    rng = random.Random(seed)
    extra = {}
    return lambda frame: extra.setdefault(frame, rng.choice((0, 0, 1500, 4000)))


def session_from_title(nes):
    to_title(nes)
    nes.bus.prg_ram[NET_SESSION] = 0x80


@pytest.mark.parametrize("race, ticks, modes", [
    (13, 11000, {3, 0, 4, 5, 1, 2}),    # a race, its results, mode 5's screen, the next
    (39, 14200, {0, 4, 7, 6}),          # the last race, the season's end, the title
])
def test_two_speeds_one_game(net_console, race, ticks, modes):
    """The same buttons by the tick, the race poked in on the initials
    screen at the same tick: the same game at every tick, with the screen
    the same, on a console whose NMIs are as the ROM's and on one whose
    are longer, by as much as 4,000 cycles, at random."""
    poke_tick = POKE_AT - TITLE_SEEN_AT
    game = from_title(2) + list(islice(moves(3), 1000)) + press(PAD_START, rest=60) * 2
    game = (game + probe_driving(frames=ticks))[:ticks]
    consoles = [net_console(), net_console(nmi_extra=slow(race))]
    traces = []
    for nes in consoles:
        session_from_title(nes)
        count = [0]

        def digest(nes):
            if count[0] == poke_tick:
                nes.ram[RACE] = race
            count[0] += 1
            return nes.state(), nes.nametable, nes.ram[NMI_MODE_NUMBER]
        traces.append(play_ticks(nes, game, digest))
    first, second = traces
    assert {state[2] for state in first} >= modes
    assert len(consoles[0].frames) != len(consoles[1].frames)
    for tick, (one, other) in enumerate(zip(first, second)):
        assert one == other, "tick %d (NMI mode %d)" % (tick, one[2])


def test_no_session_every_nmi_a_tick(net_console):
    """With no session every NMI is a tick, as on AxROM, the opening
    screens' too: Start at the title's frame reaches it."""
    nes = net_console()
    to_title(nes)
    assert nes.bus.prg_ram[NET_SESSION] == 0
    nes.run(20)
    assert nes.tick
