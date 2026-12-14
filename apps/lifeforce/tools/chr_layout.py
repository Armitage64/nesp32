"""The 8x16 tile pairs each stage's objects can draw, from the ROM's tables
of sprites, and where those of the $1000 table could go among the $0000
table's free ones, so that every sprite came from one table and the
split's IRQ were exact in every frame (README.md, "Not done": looked into
and not built; nothing in the build uses this).

    chr_layout.py BASEROM [--asm OUT]

The sprite pass ($F676, net/sprites.inc) draws an object from one of
three tables in bank 3, by its sprite number ($0300,x): bit 7 clear, a pair
of tiles from the shared table ($A755) or, with bit 6, the stage's
(L7_C263 by STAGE); bit 7 set, a list from the stage's table of lists
(L7_C271 by STAGE). A tile's bit 0 picks its 8x16 sprite's pattern table,
and the rest its pair. Every entry of every table is read, used or not, so
the pairs a stage can draw are never fewer than it does draw.

Printed: for each stage, the pairs from $0000, those from $1000, and which
of $0000's pairs that no object of the stage draws each $1000 pair moves
to. With --asm, OUT gets net_pairs_N (N the stage, 0-5): 128 bytes each,
by a $1000 pair, its new tile (odd: $1000 with the CHR RAM's halves
swapped), or 0 for one the stage never draws; and net_moves_N, the moves
(from the pair's address, to the pair's address) the stage's load makes.
"""
import argparse
import sys

HEADER = 16
BANK = 0x4000
SOUND_BANK = 3                      # in while the pass runs
SHARED_PAIRS = 0xA755
STAGE_PAIRS = (0xAB68, 0xB05A, 0xB418, 0xB6F5, 0xB89D, 0xBAE9)
STAGE_LISTS = (0xAAA4, 0xAF66, 0xB39E, 0xB679, 0xB831, 0xBA67)
STAGES = 6
LIST_MAX = 32                       # tiles in a list, at the most a list can be
# Written during play, by the NMI's buffer (probes, PROBE_COUNTER_PPU):
# none of these may be where a pair moves to.
WRITTEN_IN_PLAY = {5: {0x63}}       # stage 6: $0C60-$0C7F


def bank3(rom):
    start = HEADER + SOUND_BANK * BANK
    return rom[start:start + BANK]


# The highest sprite number of each table a stage's objects were seen to
# take (probes, the debug build's players through each stage): the tables
# are shorter than the numbers can reach, and past their ends are other
# tables. Every number up to these is read, the gaps among them too.
SHARED_LAST = 0x0F
STAGE_PAIRS_LAST = (0x16, 0x16, 0x1A, 0x20, 0x35, 0x21)
STAGE_LISTS_LAST = (0x52, 0x6A, 0x3C, 0x3D, 0x34, 0x40)


def tiles_of_stage(b3, stage):
    """Every tile number an object of the stage can draw, with sprite 0's."""
    def at(address):
        return b3[address - 0x8000]

    tiles = {0x00}                  # sprite 0's (net_sprites)
    for table, last in ((SHARED_PAIRS, SHARED_LAST), (STAGE_PAIRS[stage], STAGE_PAIRS_LAST[stage])):
        for entry in range(last + 1):
            for offset in (0, 2):
                tile = at(table + 4 * entry + offset)
                if tile:
                    tiles.add(tile)
    lists = STAGE_LISTS[stage]
    for entry in range(STAGE_LISTS_LAST[stage] + 1):
        pointer = at(lists + 2 * entry) | at(lists + 2 * entry + 1) << 8
        if not 0x8000 <= pointer < 0xC000 - 4:
            continue
        count = at(pointer)
        if count == 0:
            continue
        if count & 0x80:            # one tile
            tiles.add(at(pointer + 1))
            continue
        for k in range(min(count, LIST_MAX)):
            place = pointer + 1 + 4 * k + 1
            if place < 0xC000:
                tiles.add(at(place))
    return tiles


def layout(rom):
    b3 = bank3(rom)
    stages = []
    for stage in range(STAGES):
        tiles = tiles_of_stage(b3, stage)
        low = {t >> 1 for t in tiles if not t & 1}
        high = sorted({t >> 1 for t in tiles if t & 1})
        free = [p for p in range(128)
                if p not in low and p not in WRITTEN_IN_PLAY.get(stage, ())]
        moves = dict(zip(high, free))
        stages.append((low, high, free, moves))
    return stages


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("baserom")
    parser.add_argument("--asm")
    args = parser.parse_args()
    rom = open(args.baserom, "rb").read()
    stages = layout(rom)
    for stage, (low, high, free, moves) in enumerate(stages):
        print("stage %d: %d pairs from $0000, %d from $1000, %d of $0000's free%s" % (
            stage + 1, len(low), len(high), len(free),
            "" if len(moves) == len(high) else "  TOO FEW"))
        print("   $1000 pairs:", " ".join("%02X" % p for p in high))
    if args.asm:
        out = ["; Made by tools/chr_layout.py from the ROM's tables of sprites: do not edit.", ""]
        for stage, (low, high, free, moves) in enumerate(stages):
            if len(moves) < len(high):
                sys.exit("stage %d: too few free pairs" % (stage + 1))
            out.append("net_pairs_%d:" % stage)
            row = [2 * moves[p] + 1 if p in moves else 0 for p in range(128)]
            for k in range(0, 128, 16):
                out.append("    .byte " + ",".join("$%02X" % b for b in row[k:k + 16]))
            out.append("net_moves_%d:" % stage)
            for p in high:
                out.append("    .word $%04X, $%04X" % (0x1000 + 32 * p, 32 * moves[p]))
            out.append("    .word $0000")
            out.append("")
        open(args.asm, "w").write("\n".join(out))


if __name__ == "__main__":
    main()
