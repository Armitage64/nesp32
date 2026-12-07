"""The netplay ROM's look into the background's map (net/playfield.inc)
leaves what the game's $E3B8 does, on any memory, with any registers and
flags in."""

import random

from test_sprites import DONE

FLAGS = 0xC3                            # N, V, Z and C: what the routine may change


def call(nes, entry, ram, a, x, y, p):
    mpu = nes.mpu
    nes.ram[:] = ram
    mpu.a, mpu.x, mpu.y, mpu.p = a, x, y, p
    nes.bus[0x100 + mpu.sp] = (DONE - 1) >> 8
    nes.bus[0x100 + mpu.sp - 1] = (DONE - 1) & 0xFF
    mpu.sp -= 2
    mpu.pc = entry
    for _ in range(200):
        if mpu.pc == DONE:
            break
        mpu.step()
    else:
        raise AssertionError("never returned")
    return bytes(nes.ram[:0x100]), mpu.a, mpu.x, mpu.y, mpu.p & FLAGS


def test_the_same_as_the_games(net_console, slow_console):
    fast, slow = net_console(), slow_console()
    for nes in (fast, slow):
        nes.run(20)
    labels = fast.labels
    rng = random.Random(7)
    base = bytearray(fast.ram)
    for trial in range(3000):
        ram = bytearray(base)
        ram[0x00:0x100] = bytes(rng.randrange(256) for _ in range(256))
        ram[0x500:0x600] = bytes(rng.randrange(256) for _ in range(256))
        regs = (rng.randrange(256), rng.randrange(256), rng.randrange(256),
                0x20 | rng.randrange(256))
        want = call(slow, labels["L7_E3B8"], ram, *regs)
        got = call(fast, labels["L7_E3B8"], ram, *regs)
        assert got == want, "trial %d: %r" % (trial, regs)
