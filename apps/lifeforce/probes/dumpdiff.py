"""The first ticks at which two builds' RAM differs, and where.

    dumpdiff.py A/dumps.txt B/dumps.txt [IGNORE...]

Each dumps.txt is frame.lua's (PROBE_DUMP_FROM, PROBE_DUMP_TO). IGNORE is
an address or a range in hex (`50`, `E0-FF`, `600-6FF`); the stack's page
is always left out.
"""
import sys

ignore = set()
for a in sys.argv[3:]:
    lo, _, hi = a.partition('-')
    ignore.update(range(int(lo, 16), int(hi or lo, 16) + 1))


def load(path):
    out = {}
    for line in open(path):
        if line.strip():
            tick, frame, ram = line.split()
            out[int(tick)] = (int(frame), bytes.fromhex(ram))
    return out


a, b = load(sys.argv[1]), load(sys.argv[2])
shown = 0
for t in sorted(set(a) & set(b)):
    ra, rb = a[t][1], b[t][1]
    diffs = [i for i in range(0x800)
             if ra[i] != rb[i] and i not in ignore and not 0x100 <= i < 0x200]
    if diffs:
        print('tick %d (frames %d / %d): %s' % (t, a[t][0], b[t][0], ' '.join(
            '%03X:%02x/%02x' % (i, ra[i], rb[i]) for i in diffs[:24])))
        shown += 1
        if shown == 6:
            break
if not shown:
    print('the same at every tick both have')
