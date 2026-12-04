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
the picture's own. Then the cars' and the objects' sprites as code
(car_sprites, obj_sprites, below): SPR0-SPR3 and OBJ0-OBJ3, pages for
$8000 each with its routines' tables at its start, and NETFAST's tables
of their pages.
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


# The cars' sprites: bank 5's $C28E draws a car's sprites from its layout,
# by the car's picture number ($B8, from $05EA): the layout's address from
# the tables at $B527 and $B60E, its first byte the sprites' count, the next
# two what the car's place is moved by, the fourth not read, then each
# sprite's two offsets, across and down. The drawing is unrolled already,
# and reads each offset through ($8A),y; with bit 6 of $B9 the car is
# mirrored ($C442: across subtracted). Here each layout and mirroring is a
# routine of its own with the offsets in its code, its tile counted in Y,
# in banks 11 and 12's four pages for $8000 (SPR0-SPR3); net/fast.inc's
# net_car_sprites runs it. Each leaves the RAM as the original's does, and
# A, X and Y; the flags may differ.
SPRITE_BANK = 5
SPRITE_LO, SPRITE_HI = 0xB527, 0xB60E
SPRITE_LAYOUTS = PICTURES          # the cars': $05EA is a car picture's number
SPRITES_MAX = 8                    # $C28E's unrolled blocks
ENTRY = {False: (0xC309, 0xC311), True: (0xC479, 0xC481)}   # by the count: $A4, $A5
SPRITE_TILE = 0xC43E               # by the car ($FB): its first tile
SPRITE_PAGES = 4
SPRITE_PAGE_ROOM = 0x4000 - 4 * SPRITE_LAYOUTS    # the tables at each page's start
FIRST_SPRITE_PAGE = 11 * 4 + 0x80  # $5115 for bank 11's first 16 KB


def car_sprite_routine(address, data, count, mirrored, entry):
    """data: the layout's bytes from its first. What the original leaves
    in the RAM: $8A-$8B the layout, $90 its count, $A4-$A5 its unrolled
    blocks' entry, $B6 past its sprites, $BE past their tiles; X $B6 as it
    began, Y 4 + 2 count. Off the screen ($C433's, here in line): the car
    marked in $0764, X $FB, Y where it read. Each goes back by
    net_spr_back, which puts bank 5's first half back: A and the flags are
    not the original's."""
    lines = ["    lda #$%02X" % (address & 0xFF), "    sta $8A", "    lda #$%02X" % (address >> 8),
             "    sta $8B", "    lda #$%02X" % count, "    sta $90"]
    head_off = ["    ldy #$01", "    jmp net_spr_off"]
    if mirrored:
        lines += ["    clc", "    lda $BA", "    adc #$%02X" % data[1], "    bcc @head1"]
        lines += head_off + ["@head1:", "    sec", "    sbc #$08", "    bcs @head2"]
        lines += head_off + ["@head2:", "    sta $BA", "    lda $BC", "    sbc #$%02X" % data[2],
                             "    sta $BC"]
    else:
        lines += ["    sec", "    lda $BA", "    sbc #$%02X" % data[1], "    bcs @head1"]
        lines += head_off + ["@head1:", "    sta $BA", "    sec", "    lda $BC",
                             "    sbc #$%02X" % data[2], "    sta $BC"]
    lines += ["    ldx $FB", "    ldy $%04X,x" % SPRITE_TILE,
              "    ldx $B6", "    lda #$%02X" % (count * 4), "    clc", "    adc $B6", "    sta $B6",
              "    lda #$%02X" % (entry & 0xFF), "    sta $A4", "    lda #$%02X" % (entry >> 8),
              "    sta $A5"]
    for sprite in range(count):
        across, down = data[4 + 2 * sprite], data[5 + 2 * sprite]
        oam = 0x0200 + 4 * (count - 1 - sprite)
        # Off the screen, with $BE and Y as the original leaves them.
        off = ["    sty $BE", "    ldy #$%02X" % (4 + 2 * sprite), "    jmp net_spr_off",
               "@on%d:" % sprite]
        if mirrored:
            lines += ["    sec", "    lda $BA", "    sbc #$%02X" % across, "    bcs @on%d" % sprite]
        else:
            lines += ["    clc", "    lda $BA", "    adc #$%02X" % across, "    bcc @on%d" % sprite]
        lines += off
        lines += ["    sta $%04X,x" % (oam + 3), "    clc", "    lda $BC", "    adc #$%02X" % down,
                  "    sta $%04X,x" % oam, "    lda $B9", "    sta $%04X,x" % (oam + 2),
                  "    tya", "    sta $%04X,x" % (oam + 1), "    iny"]
    lines += ["    sty $BE", "    ldy #$%02X" % (4 + 2 * count), "    jmp net_spr_back"]
    return lines


def size_of(lines):
    """Bytes of 6502 code in these lines (only the instructions used here)."""
    size = 0
    for line in lines:
        text = line.strip()
        if not text or text.endswith(":"):
            continue
        op, _, arg = text.partition(" ")
        if not arg:
            size += 1
        elif arg.startswith("#") or op in ("bcc", "bcs") or (arg.startswith("$") and len(arg) == 3):
            size += 2
        else:
            size += 3
    return size


def car_sprites(rom):
    bank = rom[SPRITE_BANK * 0x8000:(SPRITE_BANK + 1) * 0x8000]

    def byte(address):
        return bank[address - 0x8000]

    routines = {}                   # (layout address, mirrored): (lines, size)
    numbers = []
    for number in range(SPRITE_LAYOUTS):
        address = byte(SPRITE_LO + number) | byte(SPRITE_HI + number) << 8
        count = byte(address) if 0x8000 <= address < 0xFFF0 else 0
        if not 1 <= count <= SPRITES_MAX:
            numbers.append(None)
            continue
        data = [byte(address + n) for n in range(4 + 2 * count)]
        for mirrored in (False, True):
            lo, hi = ENTRY[mirrored]
            entry = byte(lo + count) | byte(hi + count) << 8
            if (address, mirrored) not in routines:
                lines = car_sprite_routine(address, data, count, mirrored, entry)
                routines[address, mirrored] = (lines, size_of(lines))
        numbers.append(address)

    pages = [[] for _ in range(SPRITE_PAGES)]
    room = [SPRITE_PAGE_ROOM] * SPRITE_PAGES
    where = {}
    for address in sorted({a for a in numbers if a is not None},
                          key=lambda a: -(routines[a, False][1] + routines[a, True][1])):
        size = routines[address, False][1] + routines[address, True][1]
        page = next((p for p in range(SPRITE_PAGES) if room[p] >= size), None)
        if page is None:
            sys.exit("fast_gen.py: no room for the car sprites at $%04X" % address)
        room[page] -= size
        pages[page].append(address)
        where[address] = page

    out = [""]
    for page in range(SPRITE_PAGES):
        out.append('.segment "SPR%d"' % page)
        # The tables, by the picture's number: the routines' addresses,
        # plain and mirrored (0 where the layout is in the other page).
        mine = [a if a is not None and where[a] == page else None for a in numbers]
        for mirrored, name in ((False, "n"), (True, "m")):
            for half, part in ((0, "lo"), (1, "hi")):
                out.append("net_spr%d_%s_%s:" % (page, name, part))
                for row in range(0, SPRITE_LAYOUTS, 8):
                    out.append("    .byte " + ",".join(
                        ("<" if half == 0 else ">") + "net_spr_%04X_%s" % (a, name) if a else "0"
                        for a in mine[row:row + 8]))
        for address in pages[page]:
            for mirrored, name in ((False, "n"), (True, "m")):
                out.append(".proc net_spr_%04X_%s" % (address, name))
                out.extend(routines[address, mirrored][0])
                out.append(".endproc")
        out.append("")
    out.append('.segment "NETFAST"')
    out.append("; The $5115 value of the page with each picture's sprites' routines; 0: none.")
    out.append("net_spr_page:")
    for row in range(0, SPRITE_LAYOUTS, 16):
        out.append("    .byte " + ",".join(
            "$%02X" % (FIRST_SPRITE_PAGE + 2 * where[a] if a is not None else 0)
            for a in numbers[row:row + 16]))
    out.append("NET_SPR_LAYOUTS = $%02X" % SPRITE_LAYOUTS)
    out.append("NET_SPR_N_LO = $8000")
    out.append("NET_SPR_N_HI = $8000 + %d" % SPRITE_LAYOUTS)
    out.append("NET_SPR_M_LO = $8000 + %d" % (2 * SPRITE_LAYOUTS))
    out.append("NET_SPR_M_HI = $8000 + %d" % (3 * SPRITE_LAYOUTS))
    for page in range(SPRITE_PAGES):
        out.append(".assert net_spr%d_n_lo = NET_SPR_N_LO && net_spr%d_m_hi = NET_SPR_M_HI, error"
                   % (page, page))
    return out


# The track's objects' sprites (and the cars' smoke and the like): bank 5's
# $C10A draws a layout from the same tables at $B527 and $B60E, by $B8,
# at the place $BA-$BB across and $BC-$BD down, from OAM's $B6 (with $B7
# set, the sprites are full: none). A layout's first byte is its sprites'
# count, with bit 7 for an attribute of each sprite's own (eored with $B9);
# the next two what the place is moved by, the fourth not read; then each
# sprite's tile, its two offsets and, with bit 7, its attribute. A sprite
# off the screen (a high byte not 0) is left out. With bit 6 of $B9 it is
# mirrored ($C1DD): across subtracted. Some 85 cycles a sprite, its four
# bytes read through ($8A),y; here some 61, each layout and mirroring a
# routine with them in its code, in banks 13 and 14's four pages for
# $8000 (OBJ0-OBJ3); net/fast.inc's net_obj_sprites runs it.
OBJ_LAYOUTS = SPRITE_HI - SPRITE_LO
OBJ_PAGES = 4
OBJ_PAGE_ROOM = 0x4000 - 4 * OBJ_LAYOUTS
FIRST_OBJ_PAGE = 13 * 4 + 0x80     # $5115 for bank 13's first 16 KB


def obj_sprite_routine(address, data, mirrored):
    """data: the layout's bytes. What the original leaves: $8A-$8B the
    layout, $90 0, $B6 past the sprites drawn, X the same, Y past the
    layout's last byte, and mirrored $94 and $95; full (count 4 + $B6 past
    255), $B7 1, Y 0. Back by net_spr_back: A and the flags are not the
    original's."""
    first = data[0]
    count = first & 0x7F
    own = first & 0x80
    step = 4 if own else 3
    lines = ["    lda #$%02X" % (address & 0xFF), "    sta $8A", "    lda #$%02X" % (address >> 8),
             "    sta $8B",
             "    ldx $B6", "    lda #$%02X" % (first * 4 & 0xFF), "    clc", "    adc $B6",
             "    bcc @room", "    lda #$01", "    sta $B7", "    ldy #$00", "    jmp net_spr_back",
             "@room:",
             "    lda #$%02X" % first, "    sta $90"]
    if mirrored:
        moved = (data[1] - 8) & 0xFF
        high = 0xFF if data[1] < 8 else 0x00
        lines += ["    lda #$%02X" % moved, "    sta $94", "    lda #$%02X" % high, "    sta $95",
                  "    clc", "    lda $BA", "    adc #$%02X" % moved, "    sta $BA", "    lda $BB",
                  "    adc #$%02X" % high, "    sta $BB"]
    else:
        lines += ["    sec", "    lda $BA", "    sbc #$%02X" % data[1], "    sta $BA", "    lda $BB",
                  "    sbc #$00", "    sta $BB"]
    lines += ["    sec", "    lda $BC", "    sbc #$%02X" % data[2], "    sta $BC", "    lda $BD",
              "    sbc #$00", "    sta $BD"]
    for sprite in range(count):
        at = 4 + step * sprite
        tile, across, down = data[at], data[at + 1], data[at + 2]
        lines += ["    lda #$%02X" % tile, "    sta $0201,x"]
        if mirrored:
            lines += ["    sec", "    lda $BA", "    sbc #$%02X" % across, "    sta $0203,x",
                      "    lda $BB", "    sbc #$00"]
        else:
            lines += ["    clc", "    lda $BA", "    adc #$%02X" % across, "    sta $0203,x",
                      "    lda $BB", "    adc #$00"]
        lines += ["    bne @left%d" % sprite, "    clc", "    lda $BC", "    adc #$%02X" % down,
                  "    sta $0200,x", "    lda $BD", "    adc #$00", "    bne @left%d" % sprite,
                  "    lda $B9"]
        if own:
            lines.append("    eor #$%02X" % data[at + 3])
        lines += ["    sta $0202,x", "    inx", "    inx", "    inx", "    inx", "@left%d:" % sprite]
    lines += ["    lda #$00", "    sta $90", "    stx $B6", "    ldy #$%02X" % (4 + step * count),
              "    jmp net_spr_back"]
    return lines


# Which layouts: all of them would not fit (some 84 KB). Those the race
# was seen to draw with $C10A, over the 40 races' first 2,000 ticks
# (tools/same_race.py --layouts), were 103 to 230: here 100 to 230, plain
# and mirrored, some 49 KB. A layout below is drawn by the original's.
OBJ_FIRST = 100


def obj_sprites(rom):
    bank = rom[SPRITE_BANK * 0x8000:(SPRITE_BANK + 1) * 0x8000]

    def byte(address):
        return bank[address - 0x8000]

    routines = {}
    numbers = []
    for number in range(OBJ_LAYOUTS):
        address = byte(SPRITE_LO + number) | byte(SPRITE_HI + number) << 8
        first = byte(address) if 0x8000 <= address < 0xFFC0 else 0
        if first & 0x7F == 0:
            numbers.append(None)
            continue
        length = 4 + (4 if first & 0x80 else 3) * (first & 0x7F)
        if address + length > 0x10000:
            numbers.append(None)
            continue
        data = [byte(address + n) for n in range(length)]
        if number < OBJ_FIRST:
            numbers.append(None)
            continue
        for mirrored in (False, True):
            if (address, mirrored) not in routines:
                lines = obj_sprite_routine(address, data, mirrored)
                routines[address, mirrored] = (lines, size_of(lines))
        numbers.append(address)
    return pack("obj", "OBJ", routines, numbers, OBJ_LAYOUTS, OBJ_PAGES, OBJ_PAGE_ROOM,
                FIRST_OBJ_PAGE)


def size_both(routines, address):
    return sum(routines[address, m][1] for m in (False, True) if (address, m) in routines)


def pack(prefix, segment, routines, numbers, layouts, page_count, page_room, first_page):
    """The routines into pages of 16 KB for $8000, each with the tables of
    the routines in it at its start; and NETFAST's table of their pages."""
    pages = [[] for _ in range(page_count)]
    room = [page_room] * page_count
    where = {}
    for address in sorted({a for a in numbers if a is not None},
                          key=lambda a: -size_both(routines, a)):
        size = size_both(routines, address)
        page = next((p for p in range(page_count) if room[p] >= size), None)
        if page is None:
            sys.exit("fast_gen.py: no room for the %s sprites at $%04X" % (prefix, address))
        room[page] -= size
        pages[page].append(address)
        where[address] = page
    up = prefix.upper()
    out = [""]
    for page in range(page_count):
        out.append('.segment "%s%d"' % (segment, page))
        mine = [a if a is not None and where[a] == page else None for a in numbers]
        for name in ("n", "m"):
            for half, part in ((0, "lo"), (1, "hi")):
                out.append("net_%s%d_%s_%s:" % (prefix, page, name, part))
                for row in range(0, layouts, 8):
                    out.append("    .byte " + ",".join(
                        ("<" if half == 0 else ">") + "net_%s_%04X_%s" % (prefix, a, name)
                        if a and (a, name == "m") in routines else "0"
                        for a in mine[row:row + 8]))
        for address in pages[page]:
            for mirrored, name in ((False, "n"), (True, "m")):
                if (address, mirrored) not in routines:
                    continue
                out.append(".proc net_%s_%04X_%s" % (prefix, address, name))
                out.extend(routines[address, mirrored][0])
                out.append(".endproc")
        out.append("")
    out.append('.segment "NETFAST"')
    out.append("; The $5115 value of the page with each layout's routines; 0: none.")
    out.append("net_%s_page:" % prefix)
    for row in range(0, layouts, 16):
        out.append("    .byte " + ",".join(
            "$%02X" % (first_page + 2 * where[a] if a is not None else 0)
            for a in numbers[row:row + 16]))
    out.append("NET_%s_LAYOUTS = $%02X" % (up, layouts))
    for n, name in enumerate(("N_LO", "N_HI", "M_LO", "M_HI")):
        out.append("NET_%s_%s = $8000 + %d" % (up, name, n * layouts))
    for page in range(page_count):
        out.append(".assert net_%s%d_n_lo = NET_%s_N_LO && net_%s%d_m_hi = NET_%s_M_HI, error"
                   % (prefix, page, up, prefix, page, up))
    return out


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
    out.extend(car_sprites(rom))
    out.extend(obj_sprites(rom))
    with open(out_path, "w") as handle:
        handle.write("\n".join(out) + "\n")


if __name__ == "__main__":
    main()
