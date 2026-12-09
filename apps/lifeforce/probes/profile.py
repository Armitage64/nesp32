"""Where a tick's work goes: probes/frame.lua's profile.txt, by routine.

    profile.py SOURCE profile.txt [TICKS]

SOURCE is the converted source (build/gen/lifeforce.asm). A routine is
the code from an address something calls or jumps to (JSR, JMP) or the
dispatcher's tables go to, to the next such address in the same bank;
each instruction's cycles go to the routine it is in, the game's waits for
sprite 0 among them. TICKS, if given, makes the figures cycles a tick.
"""
import collections
import re
import sys

source, prof = sys.argv[1], sys.argv[2]
ticks = int(sys.argv[3]) if len(sys.argv) > 3 else 1

labels = {}          # name -> (bank, address)
bank = None
called = set()
for line in open(source):
    m = re.match(r'\.segment "BANK(\d)"', line)
    if m:
        bank = int(m.group(1))
    m = re.match(r"(\w+):", line)
    pending = m.group(1) if m else None
    if pending:
        labels_pending = pending
    m = re.match(r"\s+\.assert \* = \$([0-9A-F]{4}), error", line)
    if m and labels_pending:
        labels[labels_pending] = (bank, int(m.group(1), 16))
        labels_pending = None
    m = re.match(r"\s+(?:jsr|jmp|\.addr) (\w+)", line)
    if m:
        called.add((m.group(1), bank))

starts = collections.defaultdict(list)       # bank -> sorted addresses
names = {}
for name, b in called:
    if name in labels:
        lb, address = labels[name]
        starts[lb].append(address)
        names[(lb, address)] = name
for b in starts:
    starts[b] = sorted(set(starts[b]))

cost = collections.Counter()
total = 0
for line in open(prof):
    if not line.strip():
        continue
    b, address, cycles = map(int, line.split())
    total += cycles
    if address >= 0xC000:
        b = 7
    if address < 0x8000:
        key = ("RAM", address & 0xFF00)     # the netplay's code in the PRG RAM, by page
        cost[key] += cycles
        continue
    before = [s for s in starts.get(b, []) if s <= address]
    key = (b, before[-1]) if before else (b, None)
    cost[key] += cycles
print("all the work: %d cycles%s" % (total, " (%d a tick)" % (total // ticks) if ticks > 1 else ""))
for (b, start), cycles in cost.most_common(25):
    name = names.get((b, start), "?") if start is not None else "?"
    if b == "RAM":
        name = "the PRG RAM's page %04X" % start
    print("%5.1f%%  %8d%s  %s:%s  %s" % (100 * cycles / total, cycles,
          "  (%5d a tick)" % (cycles // ticks) if ticks > 1 else "",
          b, "%04X" % start if start is not None else "????", name))
