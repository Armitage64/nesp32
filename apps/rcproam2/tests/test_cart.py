"""The netplay ROM's cartridge, an MMC5 (net/cart.inc): with no session,
it is the original game on another board.

Not tick for tick from power-on: the MMC5's bank switches take longer
than AxROM's single write, and some of the game goes by the board's speed.
Rare's screens before the title, and the delays between some screens, are
busy loops in the main code; a screen's loading takes as many frames as
it takes; and the NMI counts every frame in FRAME_COUNT, which the random
numbers (RANDOM) add in. So a load that takes a frame more on this board
makes the next race another, as it would on a slower console. The tests
hold the two alike where the game goes by its ticks: from the title to
the first load, and through a race from the same RAM."""

import hashlib

from drive import (INITIALS_AT, TITLE_SEEN_AT, from_title, local_game, play_ticks, probe_driving,
                   to_title)

FRAME_COUNT = 0x043C
NMI_MODE_NUMBER = 0x0755
RACE_MODE = 0
RACE = 0x0750
GAME_RESET = 0x879D
# From the title to its Start, which on the netplay ROM goes to the menu
# (net/menu.inc) and from there to the initials as the original.
TITLE_TICKS = INITIALS_AT - TITLE_SEEN_AT
RACE_TICKS = 3500
CAR_PICTURE = slice(0x01, 0x81)
FAR_TARGET = slice(0xA8, 0xAA)
CARS_WRITTEN = 8
# The playfield's colours (attributes) as the game keeps them, the
# screen's $23C0-$23FF, and the original's queue of them for the NMIs
# ($04CF-$04D1), which the netplay ROM leaves for the row or column that
# changed (net/fast.inc, net_attrs).
ATTRS = slice(0x048F, 0x04CF)
ATTRS_QUEUE = slice(0x04CF, 0x04D2)
PLAYFIELD = 0                           # the console's first nametable


def digest(nes):
    """The game's state, with the screen shown and the NMI's mode."""
    return nes.state(), nes.nametable, nes.ram[NMI_MODE_NUMBER]


def race_digest(nes):
    """digest's, but for $01-$80, where the original copies a car's picture
    for its NMI to write to the CHR RAM, and the netplay ROM writes it
    from code instead, and FAR_TARGET, which the netplay ROM's far calls
    in the race do not write (net/fast.inc): with the tiles every sprite
    shows, as the CHR RAM has them; and the attributes' queue, which the
    netplay ROM does not use. (Only the RAM is the same as the race starts:
    each car's tiles are written again within 4 ticks, CARS_WRITTEN.) Last,
    how many of the 64 bytes of colours on the playfield's screen are not
    the game's yet: not compared, the original's are often late."""
    ram = bytearray(nes.ram)
    ram[CAR_PICTURE] = bytes(len(ram[CAR_PICTURE]))
    ram[FAR_TARGET] = bytes(len(ram[FAR_TARGET]))
    ram[ATTRS_QUEUE] = bytes(len(ram[ATTRS_QUEUE]))
    table = 0x1000 if nes.ctrl & 0x08 else 0
    shown = b"".join(bytes(nes.vram[table + 16 * nes.oam[n + 1]:table + 16 * nes.oam[n + 1] + 16])
                     for n in range(0, 256, 4) if nes.oam[n] < 0xEF)
    return (hashlib.sha1(bytes(ram[:0x100]) + bytes(ram[0x200:])).hexdigest(),
            hashlib.sha1(shown).hexdigest(), nes.nametable, nes.ram[NMI_MODE_NUMBER],
            late_colours(nes))


def late_colours(nes):
    """The bytes of the playfield's colours on its screen that are not the
    game's."""
    shown = nes.tiles(0x3C0, 64, PLAYFIELD)
    return sum(a != b for a, b in zip(shown, nes.ram[ATTRS]))


def test_the_same_game_from_the_title(console, net_console):
    """The same buttons, tick by tick on the title, make the same game on
    both ROMs, with the same screen showing at each read, up to Start,
    which on the netplay ROM is the menu's. (Each tick is compared at the game's read of the
    controllers: the netplay ROM's may fall in other frames.)"""
    game = from_title(2)[:TITLE_TICKS]
    original, net = console(), net_console()
    to_title(original)
    to_title(net)
    assert play_ticks(original, game, digest) == play_ticks(net, game, digest)


def test_the_same_race(console, net_console):
    """From the same RAM as a race starts, the same buttons make the same
    race on both ROMs, tick for tick to its end, with the same screen at
    each read, though the netplay ROM's frames take longer. (Then the
    screens after it load, each at its board's speed.)"""
    original, net = console(), net_console()
    to_title(original)
    play_ticks(original, from_title(2), digest)
    to_title(net)
    local_game(net)                     # Start on its title is the menu
    for nes in (original, net):
        while nes.ram[NMI_MODE_NUMBER] != RACE_MODE:
            nes.run(1)
    net.ram[:] = original.ram
    game = probe_driving(frames=RACE_TICKS)
    first, second = (play_ticks(nes, game, race_digest) for nes in (original, net))
    assert original.ram[RACE] == 1, "the race never ended"
    end = next(tick for tick, state in enumerate(first) if state[3] != RACE_MODE)
    assert end > 2000
    for each in (first, second):
        each[:CARS_WRITTEN] = [(state[0], None) + state[2:] for state in each[:CARS_WRITTEN]]
    assert [state[:4] for state in first[:end + 1]] == [state[:4] for state in second[:end + 1]]
    # The colours: the original's a tick or more late after each change,
    # the netplay ROM's at once, but for a column held back a tick when a
    # row and a column of tiles were due too, and a car's picture.
    late = [sum(1 for state in each[:end] if state[4]) for each in (first, second)]
    assert late[0] > 300
    assert late[1] < late[0] / 20


def test_the_mmc5_is_set_up(net_console):
    """After the reset, as tools/mmc5test found an EverDrive N8 replica
    needs: PRG mode 1, game bank 0 in both halves, CHR mode 1 with the 8 KB
    of CHR RAM, the PRG RAM writable, its IRQs off."""
    nes = net_console()
    while nes.mpu.pc != GAME_RESET:
        nes.mpu.step()
    regs = nes.mmc5
    assert nes.prg_mode == 1
    assert nes.prg_registers[1] == 0x80 and nes.prg_registers[3] == 0x82
    assert regs[0x5101] == 1 and regs[0x5123] == 0 and regs[0x5127] == 1
    assert regs[0x512B] == 1
    assert nes.bus.prg_ram_writable
    assert regs[0x5204] == 0 and regs[0x5010] == 0
    nes.bus[0x6000] = 0x5A
    assert nes.bus[0x6000] == 0x5A


def test_far_call_keeps_the_carry(net_console):
    """FAR_CALL in a bank of the game's: a carry set before it reaches the
    routine called, and the one it sets comes back, as AxROM's stub, which
    has no instruction that changes it. A and X are 0 after, with bank 0
    in and the first screen."""
    nes = net_console()
    nes.run(5)
    mpu = nes.mpu
    done = 0x0FF0                   # a return address no code is at
    # A routine in the PRG RAM, reached through bank 3's table entry 0 put
    # there: rol $00 (the carry in), sec, rts.
    for offset, byte in enumerate((0x26, 0x00, 0x38, 0x60)):
        nes.bus[0x6100 + offset] = byte
    bank3 = 3 * 0x8000
    prg = bytearray(nes.bus.prg)
    prg[bank3:bank3 + 2] = (0x00, 0x61)
    nes.bus.prg = bytes(prg)
    nes.ram[0] = 0
    mpu.sp = 0xF0
    nes.bus[0x1F0] = (done - 1) >> 8
    nes.bus[0x1EF] = (done - 1) & 0xFF
    mpu.sp = 0xEE
    mpu.pc, mpu.x, mpu.y = 0xFFA7, 3, 0
    mpu.p |= mpu.CARRY
    for _ in range(1000):
        if mpu.pc == done:
            break
        mpu.step()
    assert mpu.pc == done
    assert nes.ram[0] == 1
    assert mpu.p & mpu.CARRY
    assert mpu.a == 0 and mpu.x == 0
    assert nes.bank == 0 and nes.bus.bank_at(0x8000) == 0
    assert nes.pages == [0, 0, 0, 0]
