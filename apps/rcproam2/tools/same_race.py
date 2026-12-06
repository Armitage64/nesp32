#!/usr/bin/env python3
"""Whether a change to the netplay ROM's race leaves the game as it was:
two builds of the netplay ROM, with no session, in the same race from the
same RAM, tick by tick.

    same_race.py BEFORE_ROM BEFORE_DBG AFTER_ROM AFTER_DBG [--races 1,20,35] [--ticks 3000]

For each race (poked in on the initials screen, as tools/bench.py does):
BEFORE by its local game to the race's first frame, its RAM and the PPU's
memory put into AFTER's console there, then probes/common.lua's driving on
both, tick by tick (tests/drive.py's play_ticks). At each tick's read:
the RAM (but the stack's page, and $01-$80 and FAR_TARGET, as
tests/test_cart.py leaves them out), the tiles every sprite shows, and the
screen. Printed: the ticks alike, or the first that differs and how; and
how often AFTER's cars' sprites were drawn mirrored, and went off the
screen ($C433), so that a match says something of those paths.

tests/test_cart.py holds race 1 against the original; this holds a change
against the build before it on any race, where the original and the
netplay ROM part already (races 20, 25 and 35: not tick for tick from the
same RAM, an older difference).
"""

import argparse
import os
import sys
from concurrent.futures import ProcessPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import bench  # noqa: E402  (and the tests' and nesp32's paths)
from console import Console  # noqa: E402
from drive import (INITIALS_AT, PAD_A, PAD_DOWN, PAD_START, POKE_AT, play_ticks,  # noqa: E402
                   title_script, to_title)
from test_cart import race_digest  # noqa: E402

RACE = 0x0750
NMI_MODE_NUMBER = 0x0755
RACE_MODE = 0
COUNTDOWN = 30                  # frames into the race's NMI mode before the RAM is put across
CAR_SPRITES_OFF = 0xC433        # bank 5: a car off the screen
MIRRORED = 0x40                 # $B9's bit: the car drawn mirrored


def to_race(nes, race):
    """A local game on the netplay ROM to the race's first frame: Start on
    the title is its menu, LOCAL GAME is Down, Down, A; then the initials
    screen as title_script has it, the race poked in."""
    to_title(nes)
    script = [(PAD_START, 0)] * 3 + [(0, 0)] * 60
    for pad in (PAD_DOWN, PAD_DOWN, PAD_A):
        script += [(pad, 0)] * 3 + [(0, 0)] * 10
    initials = len(script)
    script += title_script(2)[INITIALS_AT + 3:]
    for frame, pads in enumerate(script):
        if frame == initials + POKE_AT - INITIALS_AT:
            nes.ram[RACE] = race
        nes.run(1, pads=pads)
        if frame > initials and nes.ram[NMI_MODE_NUMBER] == RACE_MODE:
            break
    for _ in range(bench.START_FRAMES):
        if nes.ram[NMI_MODE_NUMBER] == RACE_MODE:
            return
        nes.run(1, pads=(PAD_START if len(nes.frames) % 40 < 8 else 0, 0))
    raise AssertionError("race %d never started" % (race + 1))


def watch(nes):
    """Counts of AFTER's paths: cars drawn mirrored, and off the screen."""
    counts = {"mirrored": 0, "off": 0, "cars": 0}
    step = nes.mpu.step
    start = nes.labels.get("net_car_sprites")

    def stepped():
        pc = nes.mpu.pc
        if pc == start:
            counts["cars"] += 1
            if nes.ram[0xB9] & MIRRORED:
                counts["mirrored"] += 1
        elif pc == CAR_SPRITES_OFF and nes.bus.bank_at(pc) == 5:
            counts["off"] += 1
        step()
    nes.mpu.step = stepped
    return counts


OBJ_SPRITES = 0xC10A            # bank 5: the objects' sprites drawn, $B8 the layout


def layouts(nes, seen):
    """Into `seen`: each (layout, mirrored) the objects' drawer is given."""
    step = nes.mpu.step

    def stepped():
        if nes.mpu.pc == OBJ_SPRITES and nes.bus.bank_at(OBJ_SPRITES) == 5 and not nes.ram[0xB7]:
            seen.add((nes.ram[0xB8], bool(nes.ram[0xB9] & MIRRORED)))
        step()
    nes.mpu.step = stepped


def kept(nes, game):
    """play_ticks' digests, as many as there were: a race can end before
    the ticks do, and the screens after it wait for a Start that the
    driving has none of."""
    states = []

    def digest(console):
        state = race_digest(console)[:4]    # not the late colours' count
        states.append(state)
        return state
    try:
        play_ticks(nes, game, digest)
    except AssertionError:
        pass
    return states


def compare(before_rom, before_dbg, after_rom, after_dbg, race, ticks):
    before = Console(before_rom, before_dbg)
    to_race(before, race)
    seen = set()
    layouts(before, seen)
    after = Console(after_rom, after_dbg)
    to_race(after, race)
    before.run(COUNTDOWN)
    after.run(COUNTDOWN)
    after.ram[:] = before.ram
    after.vram[:] = before.vram
    counts = watch(after)
    game = bench.driving(ticks)
    first, second = kept(before, game), kept(after, game)
    if len(first) != len(second):
        return race, min(len(first), len(second)), len(first), ["ticks: %d and %d" % (
            len(first), len(second))], counts, seen
    for tick, (a, b) in enumerate(zip(first, second)):
        if a != b:
            what = [name for name, x, y in zip(("RAM", "sprites' tiles", "screen", "mode"), a, b)
                    if x != y]
            return race, tick, len(first), what, counts, seen
    return race, None, len(first), [], counts, seen


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("before_rom")
    parser.add_argument("before_dbg")
    parser.add_argument("after_rom")
    parser.add_argument("after_dbg")
    parser.add_argument("--races", default="1,20,35")
    parser.add_argument("--ticks", type=int, default=3000)
    parser.add_argument("--jobs", type=int, default=os.cpu_count())
    parser.add_argument("--layouts", help="write here the objects' layouts BEFORE drew "
                        "($C10A's $B8): number, and m for mirrored, a line each")
    args = parser.parse_args()
    parted = False
    drawn = set()
    with ProcessPoolExecutor(max_workers=args.jobs) as pool:
        futures = [pool.submit(compare, args.before_rom, args.before_dbg, args.after_rom,
                               args.after_dbg, race - 1, args.ticks)
                   for race in bench.races(args.races)]
        for future in futures:
            race, tick, ticks, what, counts, seen = future.result()
            drawn |= seen
            paths = "cars drawn %(cars)d, mirrored %(mirrored)d, off the screen %(off)d" % counts
            if tick is None:
                print("race %d: %d ticks alike; %s" % (race + 1, ticks, paths), flush=True)
            else:
                parted = True
                print("race %d: PARTED at tick %d of %d (%s); %s" % (
                    race + 1, tick, ticks, ", ".join(what), paths), flush=True)
    if args.layouts:
        with open(args.layouts, "w") as handle:
            for number, mirrored in sorted(drawn):
                handle.write("%d%s\n" % (number, " m" if mirrored else ""))
    sys.exit(1 if parted else 0)


if __name__ == "__main__":
    main()
