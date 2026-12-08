"""The netplay ROM's sprite pass (net/sprites.inc) leaves what the game's
does: on any memory, and in the game, tick by tick. And it is faster."""

import random
from itertools import islice

from drive import moves, play, title_script

DONE = 0x0FF0                           # a return address no code is at
OBJECTS = 0x21                          # slots of objects
SLOTS = (0x0300, 0x0321, 0x0342, 0x0363)    # sprite, Y, X, attributes


def run_from(nes, entry, limit=400000):
    """Run a routine to its RTS, from DONE's return; its cycles."""
    mpu = nes.mpu
    nes.bus[0x100 + mpu.sp] = (DONE - 1) >> 8
    nes.bus[0x100 + mpu.sp - 1] = (DONE - 1) & 0xFF
    mpu.sp -= 2
    mpu.pc = entry
    start = mpu.processorCycles
    for _ in range(limit):
        if mpu.pc == DONE:
            return mpu.processorCycles - start
        mpu.step()
    raise AssertionError("never returned")


def at_play(net_console):
    """A console in a game for one, its stage on the screen, bank 3 in."""
    nes = net_console()
    play(nes, title_script(two_players=False) + list(islice(moves(1), 300)))
    nes.write_mapper(0x8000, 6)         # bank 3, as the pass's entry has it
    nes.write_mapper(0x8001, 6)
    nes.write_mapper(0x8000, 7)
    nes.write_mapper(0x8001, 7)
    return nes


def test_the_same_on_any_memory(net_console):
    """Random objects in every slot, or few, at random places, with any
    attributes; the stage, the flicker's offset ($2E, a place: the game
    only ever adds $4C to it, from 0), the tick and the status bar's split
    at random: the two passes leave the same RAM and X and Y, but for bit 0
    of each tile written, which the netplay's turns over for the split's
    IRQ when the split is on and the last pass had no tile from $1000
    (net/split.inc)."""
    nes = at_play(net_console)
    labels = nes.labels
    mpu = nes.mpu
    rng = random.Random(4)
    ram0, sp0 = bytes(nes.ram), mpu.sp
    for trial in range(150):
        ram = bytearray(ram0)
        full = rng.random() < 0.3
        for slot in range(OBJECTS):
            ram[SLOTS[0] + slot] = rng.randrange(256) if full or rng.random() < 0.3 else 0
            for table in SLOTS[1:]:
                ram[table + slot] = rng.randrange(256)
        ram[0x2E] = 4 * rng.randrange(64)  # a place: from 0, $4C a frame
        ram[labels["STAGE"]] = rng.randrange(6)
        ram[labels["TICK_COUNT"]] = rng.randrange(256)
        ram[labels["SPLIT_ON"]] = rng.randrange(2)
        ram[0x40] = rng.randrange(2)
        ram[0x0200:0x0300] = bytes(rng.randrange(256) for _ in range(256))
        results = []
        for entry in ("L7_F676", "net_sprites"):
            nes.ram[:] = ram
            mpu.sp, mpu.x, mpu.y = sp0, 0, 0
            run_from(nes, labels[entry])
            results.append([bytes(nes.ram[:0x100]), bytearray(nes.ram[0x200:0x800]), mpu.x, mpu.y])
        # The tiles the game's pass wrote have bit 0 turned over in the
        # netplay's when it turns them over for the split's IRQ, as sprite
        # 0's tile says (net/split.inc, net_flip_set): the places the game's
        # wrote are those whose tile is the same from another page before.
        if results[1][1][1] & 0x01:
            nes.ram[:] = ram
            nes.ram[0x0200:0x0300] = bytes(b ^ 0xFF for b in ram[0x0200:0x0300])
            mpu.sp, mpu.x, mpu.y = sp0, 0, 0
            run_from(nes, labels["L7_F676"])
            for place in range(1, 256, 4):
                if nes.ram[0x200 + place] == results[0][1][place]:
                    results[0][1][place] ^= 0x01
        assert results[0] == results[1], "trial %d" % trial


def test_the_same_game_as_the_games_pass(net_console, slow_console):
    """The netplay ROM and the _slow one (the game's own pass), the same
    buttons tick by tick through stage 1: the same game, sprites and all."""
    game = title_script(two_players=False) + list(islice(moves(5), 1500))
    assert play(net_console(), game) == play(slow_console(), game)


def test_it_is_faster(net_console):
    """On the stage's own objects as they come, and with every slot full."""
    nes = at_play(net_console)
    labels = nes.labels
    mpu = nes.mpu
    ram0, sp0 = bytes(nes.ram), mpu.sp
    cycles = {}
    for name, ram in (("stage", ram0), ("full", None)):
        if ram is None:
            ram = bytearray(ram0)
            for slot in range(OBJECTS):
                ram[SLOTS[0] + slot] = ram0[SLOTS[0] + (slot % 3)] or 0x01
        for entry in ("L7_F676", "net_sprites"):
            nes.ram[:] = ram
            mpu.sp = sp0
            cycles[name, entry] = run_from(nes, labels[entry])
    print(cycles)
    for name in ("stage", "full"):
        assert cycles[name, "net_sprites"] < cycles[name, "L7_F676"]
