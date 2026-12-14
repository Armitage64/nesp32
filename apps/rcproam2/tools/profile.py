#!/usr/bin/env python3
"""Where a race's frames go, routine by routine, on the simulated consoles.

    profile.py ROM DBG NET_ROM NET_DBG [--race 1] [--frames 600] [--original]
               [--top 60] [--each]

Player 1's console in a session's race (as tools/bench.py makes one: the
race poked in, probes/common.lua's driving from SETTLE frames after the
race's NMI begins), or with --original the original on one console. Each
instruction's cycles go to the routine it is in, by JSR and RTS, named by
its first instruction that is not a jump (so FAR_CALL's and NET_FAR's
targets are named, not the stub): bank:address for the game's code, the
label for the netplay's.

Printed: the race's frames, those with no NMI (dropped), the NMIs' cycles
(mean, percentiles, a count by thousands), then for each routine, a frame,
its own cycles (excl) and with what it called (incl), over all NMIs and
over the long ones only: those whose frame after had no NMI. With --each,
each long NMI on a line: its frame, cycles, the track's place as it began
($04D2-$04D3 across, $04D4-$04D5 down) and the cycles of the jobs that
make frames long (the scroll's row, column and attributes, the track
objects and their sprites, the catch-up exchange). Each is inclusive: the
objects' cycles include their sprites'.

A frame of the simulation's timing is near the hardware's, not exact.
"""

import argparse
import collections
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import bench  # noqa: E402  (and the tests' and nesp32's paths)
from console import Console  # noqa: E402
from drive import PAD_START, POKE_AT, title_script  # noqa: E402

JSR, RTS, RTI, JMP, JMP_INDIRECT = 0x20, 0x60, 0x40, 0x4C, 0x6C
# The jobs --each shows, by the names this profile gives them. Banks 1, 3
# and 6 have the scroll's builders by the track's theme; the netplay ROM's
# row and column are its own (net/fast.inc).
JOBS = (
    ("row", ("net_row", "1:80af", "3:80af", "6:84ed")),
    ("column", ("net_column", "1:8185", "3:8185", "6:85c3")),
    ("attributes", ("1:82e0", "3:82e0", "6:871e", "1:8647", "3:8647", "6:8a85")),
    ("objects", ("0:e17a",)),
    ("objects' sprites", ("5:c10a", "net_far_5_00")),
    ("catch-up", ("net_catch",)),
)
OAM = 0x0200                    # the sprites as the NMI found them: Y $EF or more, hidden
SCROLL = 0x04D2                 # 4 bytes: across, low and high; down, low and high


def labels_by_address(path):
    names = {}
    with open(path) as handle:
        for line in handle:
            if not line.startswith("sym\t"):
                continue
            fields = dict(field.split("=", 1) for field in line[4:].strip().split(","))
            name = fields["name"].strip('"')
            if "val" in fields and not name.startswith("@") and fields.get("type") == "lab":
                names.setdefault(int(fields["val"], 16), name)
    return names


class Profile:
    """A call profile of one console, an NMI at a time, from `on`."""

    def __init__(self, console, names):
        self.on = False
        self.nmis = []          # (frame, scroll, {routine: excl}, {routine: incl}, sprites)
        self.stack = []
        self.pending = None
        self.frame = None       # the NMI under way began before `on`: not kept
        self.scroll = b""
        self.sprites = 0
        self.excl = collections.Counter()
        self.incl = collections.Counter()
        mpu = console.mpu
        step, nmi, irq = mpu.step, mpu.nmi, mpu.irq

        def name(pc):
            if pc < 0x8000:
                return names.get(pc, "ram:%04x" % pc)
            bank = console.bus.bank_at(pc)
            if bank < 8:
                return "%d:%04x" % (bank, pc)
            return names.get(pc, "%d:%04x" % (bank, pc))

        def stepped():
            pc = mpu.pc
            opcode = console.bus[pc]
            if self.pending is not None and opcode not in (JMP, JMP_INDIRECT):
                self.pending[0] = name(pc)
                self.pending = None
            before = mpu.processorCycles
            step()
            cycles = mpu.processorCycles - before
            if self.on and self.stack:
                self.excl[self.stack[-1][0]] += cycles
                for routine in {entry[0] for entry in self.stack}:
                    self.incl[routine] += cycles
            if opcode == JSR:
                entry = ["?"]
                self.stack.append(entry)
                self.pending = entry
            elif opcode in (RTS, RTI) and self.stack:
                self.stack.pop()

        def nmi_taken():
            if self.on and self.excl and self.frame is not None:
                self.nmis.append((self.frame, self.scroll, self.excl, self.incl, self.sprites))
            self.excl, self.incl = collections.Counter(), collections.Counter()
            self.frame = len(console.frames) if self.on else None
            self.scroll = bytes(console.ram[SCROLL:SCROLL + 4])
            self.sprites = sum(1 for n in range(0, 256, 4) if console.ram[OAM + n] < 0xEF)
            self.stack = [["NMI"]]
            nmi()

        def irq_taken():
            self.stack.append(["IRQ"])
            irq()

        mpu.step, mpu.nmi, mpu.irq = stepped, nmi_taken, irq_taken


def original(rom, dbg, race, frames):
    nes = Console(rom, dbg)
    for frame, pads in enumerate(title_script(2), 1):
        if frame == POKE_AT:
            nes.ram[bench.RACE] = race
        nes.run(1, pads=pads)
    for _ in range(bench.START_FRAMES // 40):
        if bench.under_way(nes):
            break
        nes.run(8, pads=(PAD_START, 0))
        for _ in range(32):
            if bench.under_way(nes):
                break
            nes.run(1)
    nes.run(bench.SETTLE)
    profile = Profile(nes, labels_by_address(dbg))
    profile.on = True
    start = len(nes.frames)
    for pads in bench.driving(frames):
        nes.run(1, pads=pads)
    return profile, nes.frames, start


def session(rom, dbg, race, frames):
    from netplay import Table
    from test_lockstep import to_race

    table = Table(lambda **kwargs: Console(rom, dbg, **kwargs))
    table.start()
    for _ in range(600):
        if all(c.ram[bench.NMI_MODE_NUMBER] == bench.INITIALS_MODE for c in table.consoles):
            break
        table.run(1)
    for console in table.consoles:
        console.ram[bench.RACE] = race
    table.run(30)
    table.traces = ({}, {})
    to_race(table)
    for _ in range(bench.START_FRAMES):
        if all(bench.under_way(c) for c in table.consoles):
            break
        table.run(1)
    table.run(bench.SETTLE)
    console = table.consoles[0]
    profile = Profile(console, labels_by_address(dbg))
    profile.on = True
    start = len(console.frames)
    for pads in bench.driving(frames):
        table.run(1, pads)
    return profile, console.frames, start


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("rom")
    parser.add_argument("dbg")
    parser.add_argument("net_rom")
    parser.add_argument("net_dbg")
    parser.add_argument("--race", type=int, default=1, help="1 to 40")
    parser.add_argument("--frames", type=int, default=600)
    parser.add_argument("--original", action="store_true", help="the original, no session")
    parser.add_argument("--top", type=int, default=60, help="routines listed")
    parser.add_argument("--each", action="store_true", help="each long NMI on a line")
    parser.add_argument("--sprites", type=int,
                        help="the right-hand columns over the NMIs with this many sprites or more "
                             "on the screen, in place of the long ones")
    args = parser.parse_args()
    if args.original:
        profile, frames, start = original(args.rom, args.dbg, args.race - 1, args.frames)
    else:
        profile, frames, start = session(args.net_rom, args.net_dbg, args.race - 1, args.frames)

    race_frames = frames[start:]
    nmis = profile.nmis
    dropped = sum(1 for frame in race_frames if frame.lag)
    print("race %d%s: %d frames, %d dropped (%.1f in 100), %d NMIs profiled" % (
        args.race, " (original)" if args.original else "", len(race_frames), dropped,
        100.0 * dropped / len(race_frames), len(nmis)))
    lengths = sorted(sum(excl.values()) for _, _, excl, _, _ in nmis)
    print("NMI cycles: mean %.0f, median %d, 90%% %d, 99%% %d, most %d" % (
        sum(lengths) / len(lengths), lengths[len(lengths) // 2], lengths[len(lengths) * 9 // 10],
        lengths[len(lengths) * 99 // 100], lengths[-1]))
    print("by thousands:", " ".join("%d:%d" % pair for pair in
                                    sorted(collections.Counter(n // 1000 for n in lengths).items())))

    long = [nmi for nmi in nmis if nmi[0] + 1 < len(frames) and frames[nmi[0] + 1].lag]
    if args.sprites is not None:
        right = [nmi for nmi in nmis if nmi[4] >= args.sprites]
        busy = sorted(sum(excl.values()) for _, _, excl, _, _ in right) or [0]
        print("NMIs with %d sprites or more: %d, cycles mean %.0f, long %d" % (
            args.sprites, len(right), sum(busy) / len(busy),
            sum(1 for nmi in right if nmi in long)))
        label = "%d+ sprites" % args.sprites
    else:
        right, label = long, "the long ones"
    totals = [collections.Counter() for _ in range(4)]
    for _, _, excl, incl, _ in nmis:
        totals[0].update(excl)
        totals[1].update(incl)
    for _, _, excl, incl, _ in right:
        totals[2].update(excl)
        totals[3].update(incl)
    print("long NMIs (the frame after dropped): %d" % len(long))
    print("%-24s %7s %7s | %7s %7s   a frame; | %s" % ("routine", "excl", "incl", "excl", "incl", label))
    count, long_count = max(1, len(nmis)), max(1, len(right))
    order = totals[2] if args.sprites is not None else totals[0]
    for routine, _ in order.most_common(args.top):
        cycles = totals[0][routine]
        print("%-24s %7.0f %7.0f | %7.0f %7.0f" % (
            routine, cycles / count, totals[1][routine] / count,
            totals[2][routine] / long_count, totals[3][routine] / long_count))

    if args.each:
        print()
        print("%6s %6s %6s %6s  %s" % ("frame", "cycles", "across", "down",
                                       "  ".join(job for job, _ in JOBS)))
        for frame, scroll, excl, incl, _ in long:
            jobs = [max((incl[name] for name in names), default=0) for _, names in JOBS]
            print("%6d %6d %6d %6d  %s" % (
                frame, sum(excl.values()), scroll[0] | scroll[1] << 8, scroll[2] | scroll[3] << 8,
                "  ".join("%*d" % (len(job), cycles) for (job, _), cycles in zip(JOBS, jobs))))


if __name__ == "__main__":
    main()
