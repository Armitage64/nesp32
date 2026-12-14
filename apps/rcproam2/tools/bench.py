#!/usr/bin/env python3
"""How R.C. Pro-Am II's race keeps up, the original against a session, on
the simulated consoles.

    bench.py ROM DBG NET_ROM NET_DBG [--races 1-40] [--frames 1500] [--jobs N] [--delay N]

For each race (RACE poked in on the initials screen, as the tests do): on
the original by its own screens, one console with both controllers; on the
netplay ROM in a session, two consoles each with nesp32's firmware and a
network between (tests/netplay.py). Then the same `--frames` frames of
both players' buttons on each, probes/common.lua's driving (the gas, a tap
of steering each way), counted from SETTLE frames after the race's NMI
mode begins, its countdown over. (RACE_STARTING is no help: some races,
race 9 among them, keep it 1 throughout.)

The race is all in its NMI, which turns the NMI off while it runs: a frame
whose vblank comes while the NMI before it is still at work has no NMI of
its own, and the race goes a frame slower. Counted, for each:

  dropped   frames with no NMI (Frame.lag), in 100
  speed     in a session, ticks of the race in 100 frames: 100 less the
            dropped ones and the stalls (NMIs that had no buttons from the
            other console, which leave the race's work out)

The two ROMs are not the same race once a session is in (a dropped frame in
a session moves which tick the buttons fall on), so they are compared race
against race, not tick for tick.
"""

import argparse
import functools
import os
import sys
from concurrent.futures import ProcessPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "tests"))
# The nesp32's firmware built for this computer, as the Makefile has it.
NESP32 = os.environ.get("NESP32", os.path.join(HERE, "..", "..", ".."))
NESP_BUILD = os.environ.get("NESP_BUILD", os.path.join(HERE, "..", "build", "nesp"))
os.environ["NESP_BUILD"] = os.path.abspath(NESP_BUILD)
sys.path.insert(0, os.path.abspath(NESP_BUILD))
sys.path.insert(0, os.path.join(os.path.abspath(NESP32), "host"))

from console import Console  # noqa: E402
from drive import PAD_START, POKE_AT, probe_driving, title_script  # noqa: E402

RACE = 0x0750
NMI_MODE_NUMBER = 0x0755
RACE_MODE = 0
INITIALS_MODE = 3
# Frames to wait at most for the race's NMI mode, and then for its countdown.
START_FRAMES = 1500
SETTLE = 240


def driving(frames):
    """probes/common.lua's buttons from the gas on (frame 1500), with
    neither Start nor the screens after a race: frame 4000's Start every
    150 frames would pause the race."""
    script = probe_driving(start=1500, frames=frames)
    return [tuple(pad & ~0x10 for pad in pads) for pads in script]


def under_way(console):
    return console.ram[NMI_MODE_NUMBER] == RACE_MODE


def original(rom, dbg, race, frames):
    """The original on one console: the dropped frames in `frames` of the
    race."""
    nes = Console(rom, dbg)
    for frame, pads in enumerate(title_script(2), 1):
        if frame == POKE_AT:
            nes.ram[RACE] = race
        nes.run(1, pads=pads)
    # Some races have a screen before them that Start moves on from, as
    # to_race (tests/test_lockstep.py) presses it in a session.
    for _ in range(START_FRAMES // 40):
        if under_way(nes):
            break
        nes.run(8, pads=(PAD_START, 0))
        for _ in range(32):
            if under_way(nes):
                break
            nes.run(1)
    else:
        raise AssertionError("race %d: the original's race never started" % (race + 1))
    nes.run(SETTLE)
    start = len(nes.frames)
    for pads in driving(frames):
        nes.run(1, pads=pads)
    counted = nes.frames[start:]
    return {"frames": len(counted), "dropped": sum(1 for f in counted if f.lag)}


def session(rom, dbg, race, frames, delay=None):
    """A session on two consoles: player 1's console's dropped frames and
    stalls, and the ticks the race took, in `frames` of the race. With
    `delay`, the delay is held there: the nesp32's advice (net_want) is
    overwritten every frame."""
    from netplay import Table
    from test_lockstep import to_race

    def make(**kwargs):
        return Console(rom, dbg, **kwargs)

    table = Table(make)
    table.start()
    for _ in range(600):
        if all(c.ram[NMI_MODE_NUMBER] == INITIALS_MODE for c in table.consoles):
            break
        table.run(1)
    for console in table.consoles:
        console.ram[RACE] = race
    table.run(30)
    table.traces = ({}, {})
    to_race(table)
    for _ in range(START_FRAMES):
        if all(under_way(c) for c in table.consoles):
            break
        table.run(1)
    else:
        raise AssertionError("race %d: the session's race never started" % (race + 1))
    for _ in range(SETTLE):
        if delay:
            for each in table.consoles:
                each.bus.prg_ram[each.labels["net_want"] - 0x6000] = delay
        table.run(1)
    console = table.consoles[0]
    start = len(console.frames)
    ticks = table.ticks(0)
    for pads in driving(frames):
        if delay:
            for each in table.consoles:
                each.bus.prg_ram[each.labels["net_want"] - 0x6000] = delay
        table.run(1, pads)
    counted = console.frames[start:]
    table.same_game()
    return {"frames": len(counted), "dropped": sum(1 for f in counted if f.lag),
            "ticks": table.ticks(0) - ticks, "in_session": console.byte("net_mode") == 1}


def bench_race(roms, frames, delay, race):
    rom, dbg, net_rom, net_dbg = roms
    return race, original(rom, dbg, race, frames), session(net_rom, net_dbg, race, frames, delay)


def races(text):
    numbers = set()
    for part in text.split(","):
        first, _, last = part.partition("-")
        numbers.update(range(int(first), int(last or first) + 1))
    return sorted(numbers)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("rom")
    parser.add_argument("dbg")
    parser.add_argument("net_rom")
    parser.add_argument("net_dbg")
    parser.add_argument("--races", default="1-40", help="1 to 40, as 1,16,32 or 1-40")
    parser.add_argument("--frames", type=int, default=1500)
    parser.add_argument("--jobs", type=int, default=os.cpu_count())
    parser.add_argument("--delay", type=int, help="the session's delay held at this many ticks")
    args = parser.parse_args()
    roms = (args.rom, args.dbg, args.net_rom, args.net_dbg)
    run = functools.partial(bench_race, roms, args.frames, args.delay)
    print("race  original dropped | session dropped  speed  (in 100 frames)")
    totals = [0, 0, 0, 0, 0]
    with ProcessPoolExecutor(max_workers=args.jobs) as pool:
        for race, orig, net in pool.map(run, [number - 1 for number in races(args.races)]):
            speed = 100.0 * net["ticks"] / net["frames"]
            print("%4d  %16.1f | %15.1f  %5.1f%s" % (
                race + 1, 100.0 * orig["dropped"] / orig["frames"],
                100.0 * net["dropped"] / net["frames"], speed,
                "" if net["in_session"] else "  (the session ended)"), flush=True)
            totals[0] += orig["dropped"]
            totals[1] += orig["frames"]
            totals[2] += net["dropped"]
            totals[3] += net["frames"]
            totals[4] += net["ticks"]
    print("all   %16.1f | %15.1f  %5.1f" % (
        100.0 * totals[0] / totals[1], 100.0 * totals[2] / totals[3],
        100.0 * totals[4] / totals[3]))


if __name__ == "__main__":
    main()
