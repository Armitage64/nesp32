#!/usr/bin/env python3
"""Run the game in Mesen and note where its code is.

    trace.py BASEROM ENTRIES [--seen=PATH] [--out=DIR]

Plays the game in Mesen with no window (probes/frame.lua, PROBE_TRACE),
several runs at once: the title and its demo with nothing pressed; a game
for one with no Konami code, the pause, a game over and the continue; and
each of the six stages for one and for two, with the code's 30 lives and
the pause. Every instruction run in ROM is noted with its bank.
tools/convert.py follows the code from where it begins, and places first
the instructions the game ran, which ENTRIES holds as runs of them one
after another: run B:ADDR LAST. The addresses are the game's; none of its
bytes.

It is Mesen and not the simulated console because the game waits for
sprite 0's hit, in its split and in its work, which py65 does not have
(yet). MESEN is the Mesen program (default: the one in /Applications).

Not reached yet: the end of the game, and stages past the one poked in.
"""

import os
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
APP = os.path.dirname(HERE)
sys.path.insert(0, HERE)

from convert import BANK_SIZE, BANKS, HEADER, base, find_code, decode  # noqa: E402

MESEN = os.environ.get("MESEN", "/Applications/Mesen.app/Contents/MacOS/Mesen")
FRAMES = 6000

# (name, environment for frame.lua)
RUNS = [("idle", {"PROBE_IDLE": "1", "PROBE_LAST": "3000"}),
        ("one", {"PROBE_PLAYERS": "1", "PROBE_KONAMI": "0", "PROBE_PAUSE": "1",
                 "PROBE_LAST": "8000"})]
for _stage in range(6):
    for _players in (1, 2):
        RUNS.append(("st%d-%dp" % (_stage, _players),
                     {"PROBE_STAGE": str(_stage), "PROBE_PLAYERS": str(_players),
                      "PROBE_PAUSE": "1", "PROBE_LAST": str(FRAMES)}))


def run(rom, out, name, env):
    path = os.path.join(out, name)
    os.makedirs(path, exist_ok=True)
    environ = dict(os.environ, PROBE_OUT=path, PROBE_TRACE="1", PROBE_SHOT="100000", **env)
    with open(os.path.join(path, "mesen.log"), "w") as log:
        subprocess.run([MESEN, "--testrunner", "--timeout=1800", rom,
                        os.path.join(APP, "probes", "frame.lua")],
                       env=environ, stdout=log, stderr=subprocess.STDOUT, check=False)
    seen = set()
    with open(os.path.join(path, "seen.txt")) as handle:
        for line in handle:
            if line.strip():
                bank, address = line.split()
                seen.add((int(bank), int(address)))
    return seen


def runs_of(prg, seen):
    """The instructions run, as runs of them one after another: (bank,
    first address, last instruction's address)."""
    runs = []
    for bank, address in sorted(seen):
        found = decode(prg, bank, address - base(bank))
        if found is None:
            continue
        size = found[2]
        if runs and runs[-1][0] == bank and runs[-1][3] == address:
            runs[-1] = (bank, runs[-1][1], address, address + size)
        else:
            runs.append((bank, address, address, address + size))
    return [r[:3] for r in runs]


def main(rom_path, entries_path, seen_path=None, out=None):
    rom_path = os.path.abspath(rom_path)
    with open(rom_path, "rb") as handle:
        prg = handle.read()[HEADER:HEADER + BANKS * BANK_SIZE]
    out = os.path.abspath(out or os.path.join(APP, "build", "trace"))
    seen = set()
    with ThreadPoolExecutor(max_workers=os.cpu_count()) as pool:
        for result in pool.map(lambda r: run(rom_path, out, *r), RUNS):
            seen |= result
    if seen_path:
        with open(seen_path, "w") as handle:
            handle.write("".join("%d %d\n" % key for key in sorted(seen)))
    runs = runs_of(prg, seen)
    code = find_code(prg, runs)
    inside = sorted((bank, address) for bank, address in seen
                    if (bank, address - base(bank)) not in code.code)
    with open(entries_path, "w") as handle:
        handle.write("# Made by tools/trace.py: the instructions the game was seen to run, as\n")
        handle.write("# runs of them one after another, bank:first last.\n")
        for bank, first, last in runs:
            handle.write("run %d:%04X %04X\n" % (bank, first, last))
    print("%d instructions run, in %d runs; %d inside another: %s" % (
        len(seen), len(runs), len(inside), " ".join("%d:%04X" % key for key in inside)))


if __name__ == "__main__":
    args = [arg for arg in sys.argv[1:] if not arg.startswith("--")]
    opts = dict(arg[2:].split("=", 1) for arg in sys.argv[1:] if arg.startswith("--"))
    main(*args, seen_path=opts.get("seen"), out=opts.get("out"))
