#!/usr/bin/env python3
"""Look for the two consoles' games parting in a session on a bad network,
on the simulated consoles.

    desync_hunt.py NET_ROM NET_DBG [--races 1-4] [--frames 3000] [--delay 5]
                   [--seeds 1-4] [--burst 0.01] [--most 250] [--drift 0.001] [--slow 0.02]
                   [--outage-every 15000] [--outage-most 2900]

For each race and seed: a session on two consoles (tests/netplay.py), the
race poked in as tools/bench.py does, both players driving
(probes/common.lua's script), each console's delay held at --delay, and a
network of datagrams (the firmware's arq.c between) each some 3 to 8 ms
late, but in bursts: with chance --burst a datagram begins one of 5 to 40
that are each 60 ms to --most late, as the Sticks' Wi-Fi was seen to be
(PLAN.md, 2026-12-04). The game's state before each tick on each console
is compared (netplay.py's trace, the RAM but what is not the game's); at
the first tick that differs, the bytes that differ, the frame each
console was at, and what each NMI around it was (tick, stall, lag).

A desync seen on hardware (2026-12-04): two Sticks at delay 5, buttons
coming later than that, the games apart by a frame of the race's work.
"""

import argparse
import os
import random
import sys
from concurrent.futures import ProcessPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import bench  # noqa: E402  (and the tests' and nesp32's paths)
from console import Console  # noqa: E402

RACE = 0x0750


def bursty(seed, burst, most):
    from wire import ms
    rng = random.Random(seed)
    left = [0]

    def delay():
        if left[0] == 0 and rng.random() < burst:
            left[0] = rng.randint(5, 40)
        if left[0]:
            left[0] -= 1
            return ms(rng.uniform(60, most))
        return ms(rng.uniform(3, 8))
    return delay


def replies(seed, slow):
    """The nesp32's time to its reply's first byte: 0.2 ms, but with chance
    `slow` one of 3 to 7 ms, past the console's timeout (4.15 ms) or near it,
    as a nesp32's log has seen ("slowest 7028")."""
    from wire import ms
    rng = random.Random(seed)

    def turnaround():
        return ms(rng.uniform(3, 7)) if rng.random() < slow else ms(0.2)
    return turnaround


def outages(seed, every, longest):
    """Whether the network is down at this many ms of the table's clock:
    one outage in each `every` ms, of 1,500 ms to `longest`, at a random
    place in it (none in the first window: the session's start)."""
    rng = random.Random(seed)
    windows = {}

    def down(now_ms):
        window = int(now_ms // every)
        if window == 0:
            return False
        if window not in windows:
            length = rng.uniform(1500, longest)
            windows[window] = (rng.uniform(0, every - length), length)
        start, length = windows[window]
        return start <= now_ms - window * every < start + length
    return down


def hunt(rom, dbg, race, frames, delay, seed, burst, most, drift=0.0, slow=0.0, every=0.0,
         longest=2900.0):
    from netplay import NOT_GAME, Table
    from test_lockstep import to_race

    table = Table(lambda **kwargs: Console(rom, dbg, **kwargs), delay=bursty(seed, burst, most),
                  network={"datagrams": True, "seed": seed,
                           "outage": outages(seed * 7, every, longest) if every else None},
                  drift=drift,
                  port_options=({"turnaround": replies(seed * 2, slow)},
                                {"turnaround": replies(seed * 2 + 1, slow)}))
    table.rams = ({}, {})
    table.start()
    for _ in range(600):
        if all(c.ram[bench.NMI_MODE_NUMBER] == bench.INITIALS_MODE for c in table.consoles):
            break
        table.run(1)
    for console in table.consoles:
        console.ram[RACE] = race
    table.run(30)
    table.traces = ({}, {})
    table.rams = ({}, {})
    to_race(table)

    def hold():
        for each in table.consoles:
            each.bus.prg_ram[each.labels["net_want"] - 0x6000] = delay

    for _ in range(bench.START_FRAMES):
        hold()
        if all(bench.under_way(c) for c in table.consoles):
            break
        table.run(1)
    for pads in bench.driving(frames):
        hold()
        table.run(1, pads)
        if table.consoles[0].ram[bench.NMI_MODE_NUMBER] != bench.RACE_MODE:
            break
    shared = sorted(set(table.traces[0]) & set(table.traces[1]))
    stalls = tuple(c.byte("net_stalls") for c in table.consoles)
    for tick in shared:
        if table.traces[0][tick] != table.traces[1][tick]:
            a, b = table.rams[0].get(tick), table.rams[1].get(tick)
            skip = set()
            for start, end in NOT_GAME:
                skip.update(range(start, end))
            diff = [(at, a[at], b[at]) for at in range(0x800)
                    if a and b and a[at] != b[at] and at not in skip]
            return race, seed, tick, len(shared), diff, stalls
    return race, seed, None, len(shared), [], stalls


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("rom")
    parser.add_argument("dbg")
    parser.add_argument("--races", default="1-4")
    parser.add_argument("--frames", type=int, default=3000)
    parser.add_argument("--delay", type=int, default=5)
    parser.add_argument("--seeds", default="1-4")
    parser.add_argument("--burst", type=float, default=0.01)
    parser.add_argument("--most", type=float, default=250)
    parser.add_argument("--drift", type=float, default=0.0,
                        help="the second console's frames this much longer (0.001: 0.1%%)")
    parser.add_argument("--slow", type=float, default=0.0,
                        help="the chance a nesp32's reply is 3 to 7 ms late")
    parser.add_argument("--outage-every", type=float, default=0.0,
                        help="ms: one network outage of 1.5 s to --outage-most in each so many")
    parser.add_argument("--outage-most", type=float, default=2900.0)
    parser.add_argument("--jobs", type=int, default=os.cpu_count())
    args = parser.parse_args()
    jobs = [(race - 1, seed) for race in bench.races(args.races) for seed in bench.races(args.seeds)]
    parted = False
    with ProcessPoolExecutor(max_workers=args.jobs) as pool:
        futures = [pool.submit(hunt, args.rom, args.dbg, race, args.frames, args.delay, seed,
                               args.burst, args.most, args.drift, args.slow,
                               args.outage_every, args.outage_most)
                   for race, seed in jobs]
        for future in futures:
            race, seed, tick, ticks, diff, stalls = future.result()
            if tick is None:
                print("race %d seed %d: %d ticks alike; stalls %s" % (race + 1, seed, ticks, stalls),
                      flush=True)
                continue
            parted = True
            print("race %d seed %d: PARTED at tick %d (of %d); stalls %s; %d bytes: %s" % (
                race + 1, seed, tick, ticks, stalls, len(diff),
                " ".join("$%04X:%02X/%02X" % d for d in diff[:30])), flush=True)
    sys.exit(1 if parted else 0)


if __name__ == "__main__":
    main()
