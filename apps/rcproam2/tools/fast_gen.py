#!/usr/bin/env python3
"""What the netplay ROM's quicker routines (net/fast.inc) take from the
player's ROM: the race's cars' pictures as code, and the routines the
race's far calls go to.

    fast_gen.py BASEROM OUT.inc

Each frame of a race, bank 2's $8036 (FAR_CALL 2,#$12) copies one car's
picture, the 64 to 128 bytes of its tiles, from the ROM to zero page $01
upwards, and the next NMI writes $01-$80 to that car's tiles in the CHR
RAM: some 1,370 cycles of copying a frame, then 896 of the NMI's in the
vblank. Here every picture becomes a routine of its own that writes its
bytes to PPUDATA straight from the code: `lda #byte / sta PPUDATA`, or the
`sta` alone where a byte is the one before it again. The race's work only
notes which routine (net_car_pick); the NMI runs it (net_car_tiles).

The pictures are the game's, so this is made at build time from the
player's own ROM, as tools/convert.py makes the source: nothing of the
game's is in the repository.

The far calls: FAR_CALL X,#Y goes to the address at $8000+Y of bank X,
which net/fast.inc's NET_FAR calls directly. Each is named NET_FAR_X_YY
here, with its address in the player's ROM.

What it writes: CARS0 to CARS3, each 16 KB of code for $C000 (the MMC5's
second 16 KB, $5117) that ends at the stub, which net.inc adds; and
NETFAST's tables, by the picture's number ($05EA, below
NET_CAR_PICTURES): the $5117 value of its routine's page (0 where there is
none, which the original's copy is left to), the routine's address, and
the picture's own.
"""

import sys

BANK = 2
TABLE_LO, TABLE_HI = 0x82EE, 0x8378
PICTURES = 0x8A                 # entries in the tables (TABLE_HI - TABLE_LO)
# The number of bytes for each kind (a picture's first byte): $805E's.
LENGTHS = (0x80, 0x70, 0x60, 0x50, 0x40)
# The far calls net/fast.inc makes directly: bank, index.
FAR_CALLS = ((1, 0x00), (2, 0x24), (2, 0x28), (2, 0x30), (3, 0x00), (3, 0x06), (5, 0x00),
             (5, 0x02), (5, 0x04), (5, 0x0E), (5, 0x10), (6, 0x00), (6, 0x04))
PAGES = 4                       # CARS0-CARS3: banks 9 and 10, both halves
PAGE_ROOM = 0xFF80 - 0xC000     # to the stub
FIRST_PAGE = 9 * 4 + 0x80       # $5117 for bank 9's first 16 KB, as ROM


def routine(data):
    lines, before = [], None
    for value in data:
        if value != before:
            lines.append("    lda #$%02X" % value)
        lines.append("    sta PPUDATA")
        before = value
    lines.append("    rts")
    size = sum(2 if line.startswith("    lda") else 3 if "sta" in line else 1 for line in lines)
    return lines, size


def main():
    rom_path, out_path = sys.argv[1:3]
    with open(rom_path, "rb") as handle:
        rom = handle.read()[16:]
    bank = rom[BANK * 0x8000:(BANK + 1) * 0x8000]

    def byte(address):
        return bank[address - 0x8000]

    routines = {}                   # the picture's address: (lines, size)
    numbers = []
    for number in range(PICTURES):
        address = None
        if number < PICTURES:
            address = byte(TABLE_LO + number) | byte(TABLE_HI + number) << 8
            if not 0x8000 <= address <= 0xFF00 or byte(address) >= len(LENGTHS):
                address = None
        if address is not None and address not in routines:
            length = LENGTHS[byte(address)]
            routines[address] = routine([byte(address + 1 + n) for n in range(length)])
        numbers.append(address)

    # Into the pages, biggest first.
    pages = [[] for _ in range(PAGES)]
    room = [PAGE_ROOM] * PAGES
    where = {}
    for address in sorted(routines, key=lambda a: -routines[a][1]):
        size = routines[address][1]
        page = next((p for p in range(PAGES) if room[p] >= size), None)
        if page is None:
            sys.exit("fast_gen.py: no room for the picture at $%04X" % address)
        room[page] -= size
        pages[page].append(address)
        where[address] = page

    out = ["; Made by tools/fast_gen.py from the player's ROM: do not edit.", ""]
    for far_bank, index in FAR_CALLS:
        table = rom[far_bank * 0x8000 + index:far_bank * 0x8000 + index + 2]
        out.append("NET_FAR_%d_%02X = $%04X" % (far_bank, index, table[0] | table[1] << 8))
    out.append("")
    for page in range(PAGES):
        out.append('.segment "CARS%d"' % page)
        for address in pages[page]:
            out.append("net_car_%04X:" % address)
            out.extend(routines[address][0])
        out.append("")
    out.append('.segment "NETFAST"')
    out.append("net_car_page:")
    for row in range(0, PICTURES, 16):
        out.append("    .byte " + ",".join(
            "$%02X" % (FIRST_PAGE + 2 * where[a] if a is not None else 0)
            for a in numbers[row:row + 16]))
    for half, name in ((0, "net_car_lo"), (1, "net_car_hi")):
        out.append(name + ":")
        for row in range(0, PICTURES, 8):
            out.append("    .byte " + ",".join(
                ("<net_car_%04X" if half == 0 else ">net_car_%04X") % a if a is not None else "0"
                for a in numbers[row:row + 8]))
    # The picture's own address, which the original's copy leaves in $8A.
    for half, name in ((0, "net_car_src_lo"), (1, "net_car_src_hi")):
        out.append(name + ":")
        for row in range(0, PICTURES, 16):
            out.append("    .byte " + ",".join(
                "$%02X" % ((a >> 8 * half) & 0xFF if a is not None else 0)
                for a in numbers[row:row + 16]))
    out.append("NET_CAR_PICTURES = $%02X" % PICTURES)
    with open(out_path, "w") as handle:
        handle.write("\n".join(out) + "\n")


if __name__ == "__main__":
    main()
