"""The frames that ran no tick in each stage, per build, and whether the
builds played the same game.

    lags.py DIR BUILD...

DIR has BUILD-stN/nmi.csv for each build and stage, as run.sh stages
writes. Counted over 2P play only (mode 5, $1D set), up to the tick the
shortest run reached; the first build is the one the rest are compared
with, tick by tick, by the sum of the game's RAM (frame.lua).
"""
import csv, os, sys

D, builds = sys.argv[1], sys.argv[2:]


def play(build, st):
    p = os.path.join(D, '%s-st%d' % (build, st), 'nmi.csv')
    return [r for r in csv.DictReader(open(p)) if r['mode'] == '5' and r['twop'] == '1']


print('stage  ticks  ' + '  '.join('%-24s' % b for b in builds))
for st in range(6):
    runs = {b: play(b, st) for b in builds}
    ticks = {b: [r for r in p if r['sum']] for b, p in runs.items()}
    n = min(len(t) for t in ticks.values())
    cells = []
    for b, p in runs.items():
        seen = nmis = 0
        for r in p:
            nmis += 1
            if r['sum']:
                seen += 1
                if seen == n:
                    break
        lost = nmis - n
        first = next((i for i, (x, y) in enumerate(zip(ticks[builds[0]][:n], ticks[b][:n]))
                      if x['sum'] != y['sum']), None)
        cells.append('%4d lost %5.2f%% %s' % (lost, 100 * lost / nmis,
                                              'same' if first is None else 'parted@%d' % first))
    print('%-6d %5d  %s' % (st + 1, n, '  '.join('%-24s' % c for c in cells)))
