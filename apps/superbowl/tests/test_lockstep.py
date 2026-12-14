"""Two consoles in a session play the same game, tick by tick: from the
session's start through the menus to a preseason game for two, MAN VS MAN,
and a while of play with both players' buttons at random."""

import random

import pytest

from netplay import Table
from wire import ms


def moves(seed):
    rng = random.Random(seed)
    while True:
        pads = [0, 0]
        for player in range(2):
            if rng.random() < 0.6:
                pads[player] |= rng.choice([1, 2, 4, 8, 9, 10, 5, 6])
            if rng.random() < 0.35:
                pads[player] |= rng.choice([0x80, 0x40])
        for _ in range(rng.randint(2, 10)):
            yield tuple(pads)


@pytest.mark.parametrize("seed,delay", [(1, 5), (2, 20)])
def test_same_game(net_console, seed, delay):
    table = Table(net_console, delay=ms(delay))
    table.start()
    table.to_game()
    table.play(1500, moves(seed))
    ticks = table.same_game()
    assert ticks > 1400          # some 2000 frames from the main menu on
    # Both in the game, and still in the session.
    for console in table.consoles:
        assert console.byte("net_mode") == 0x80


def the_others_buttons_kept(build, labels, have, buttons, ring):
    """The store of a tick of the other's buttons in the exchange
    (net/net.inc: lda net_have, sec, sbc net_tick, cmp #, found in the ROM by
    its bytes) run on its own, in a memory of its own, with the tick that
    carries the digests next to take and the other's buttons here up to
    `have` ticks past it. Its branches are relative and its operands RAM,
    so it runs anywhere. Whether it kept `buttons`, and the ring after."""
    import re

    from py65.devices.mpu6502 import MPU

    def operand(opcode_zp, address):
        if address < 0x100:
            return re.escape(bytes([opcode_zp, address]))
        return re.escape(bytes([opcode_zp + 8, address & 0xFF, address >> 8]))

    rom = (build / "superbowl_net.nes").read_bytes()
    code = re.compile(operand(0xA5, labels["net_have"]) + b"\\x38"
                      + operand(0xE5, labels["net_tick"]) + b"\\xC9", re.DOTALL)
    found = [m.start() for m in code.finditer(rom)]
    assert len(found) == 1
    memory = [0] * 0x10000
    start, done = 0x8000, 0x0FF0            # a return address no code is at
    memory[start:start + 48] = rom[found[0]:found[0] + 48]
    tick = labels["CHECK_TICK"]
    memory[labels["net_tick"]] = tick
    memory[labels["net_have"]] = (tick + have) & 0xFF
    memory[labels["nesp_rx"] + 3] = buttons
    remote = labels["net_remote"]
    memory[remote:remote + len(ring)] = ring
    memory[0x1FF], memory[0x1FE] = (done - 1) >> 8, (done - 1) & 0xFF
    mpu = MPU(memory=memory, pc=start)
    mpu.sp = 0xFD
    for _ in range(100):
        if mpu.pc == done:
            break
        mpu.step()
    assert mpu.pc == done
    kept = not mpu.p & mpu.CARRY
    assert memory[labels["net_have"]] == (tick + have + kept) & 0xFF
    return kept, memory[remote:remote + len(ring)]


def test_the_buttons_before_the_digests_tick_are_kept(build, net_console):
    """The tick that carries the digests takes the buttons of the tick
    before it, still in the ring: the other's buttons 7 ticks on, which
    would go in their place, wait, or the two consoles take that tick with
    different buttons. Found in R.C. Pro-Am II on two consoles at a delay
    of 5 after a network outage of nearly 3 s (2026-12-04); this game's
    ring was the same."""
    labels = net_console().labels
    ring_size = labels["RING"]
    tick = labels["CHECK_TICK"]
    before = (tick - 1) % ring_size
    ring = [0] * ring_size
    ring[before] = 0x41
    kept, after = the_others_buttons_kept(build, labels, 6, 0x99, ring)
    assert kept                                     # the 6th on: kept
    assert after[(tick + 6) % ring_size] == 0x99
    assert after[before] == 0x41
    kept, after = the_others_buttons_kept(build, labels, 7, 0x99, ring)
    assert not kept                                 # the 7th on, in its place: waits
    assert after[before] == 0x41
