"""What a two-Mesen session did (probes/session.lua's files).

    pair.py DIR

For each side: its frames of play by kind (tick, stall, lag), the delays
it kept, the line's rate, and its frames of play with no split of the
status bar; then whether the two sides' games were alike at every tick
both took.
"""
import collections
import csv
import os
import sys

out = sys.argv[1]
sums = []
for side in (0, 1):
    folder = os.path.join(out, "side%d" % side)
    rows = list(csv.DictReader(open(os.path.join(folder, "frames.csv"))))
    play = [r for r in rows if r["mode"] == "5"]
    kinds = collections.Counter(r["kind"] or "none" for r in play)
    delays = collections.Counter(r["delay"] for r in rows)
    fast = collections.Counter(r["fast"] for r in rows)
    nosplit = [int(r["s"]) for r in play if not r["split_line"]]
    lines = collections.Counter(r["split_line"] for r in play if r["split_line"])
    print("side %d: %d frames, %d of play: %s" % (side, len(rows), len(play), dict(kinds)))
    print("  stood still in play: %.2f%%" % (100 * (len(play) - kinds["tick"]) / max(1, len(play))))
    print("  delays %s  line %s  rate tries %s" % (dict(delays), dict(fast), rows[-1]["rate_tries"]))
    print("  play with no split: %d (first %s); split lines %s" % (
        len(nosplit), nosplit[:8], dict(lines.most_common(4))))
    sums.append({int(r["n"]): r["sum"] for r in csv.DictReader(open(os.path.join(folder, "ticks.csv")))})
both = sorted(set(sums[0]) & set(sums[1]))
differ = [n for n in both if sums[0][n] != sums[1][n]]
print("ticks both took: %d; differ: %d%s" % (len(both), len(differ),
      " (first %d)" % differ[0] if differ else ""))
