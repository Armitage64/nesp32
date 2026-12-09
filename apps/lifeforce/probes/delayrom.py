"""Life Force with the NMI's controller read made longer: a stand-in for a
session's exchange, to see what its cycles cost before there is a netplay
ROM.

    delayrom.py baserom.nes out.nes CYCLES [--noidle]

The NMI's JSR $EE2F goes to a loop of some CYCLES in the fixed bank's
free bytes at $D8F4, and from there to $EE2F. CYCLES 0 leaves the read as
it was. --noidle makes the main loop ($E761) do nothing: it stirs $2D by
the frame count for as long as the CPU is idle, so with it two builds
given the same buttons by the tick play different games.
"""
import sys

raw = bytearray(open(sys.argv[1], 'rb').read())
cycles = int(sys.argv[3])
FIX = 16 + 7 * 0x4000          # bank 7, at $C000
FREE = 0xD8F4                  # 27 bytes of $00 that nothing seen reads
JSR_READ = 0xE7B4              # the NMI's JSR $EE2F


def at(addr):
    return FIX + addr - 0xC000


assert raw[at(JSR_READ):at(JSR_READ) + 3] == bytes([0x20, 0x2F, 0xEE])
if cycles:
    # LDX #n / LDY #20 / DEY, BNE / DEX, BNE / JMP $EE2F: 106 cycles an n.
    k = 20
    n = max(1, round((cycles - 5) / (2 + 5 * k - 1 + 5)))
    code = bytes([0xA2, n, 0xA0, k, 0x88, 0xD0, 0xFD, 0xCA, 0xD0, 0xF8, 0x4C, 0x2F, 0xEE])
    assert raw[at(FREE):at(FREE) + len(code)] == bytes(len(code))
    raw[at(FREE):at(FREE) + len(code)] = code
    raw[at(JSR_READ) + 1] = FREE & 0xFF
    raw[at(JSR_READ) + 2] = FREE >> 8
    print('%s: the read %d cycles longer' % (sys.argv[2], 5 + n * (2 + 5 * k - 1 + 5)))
if '--noidle' in sys.argv:
    raw[at(0xE761):at(0xE761) + 3] = bytes([0x4C, 0x61, 0xE7])   # JMP $E761
open(sys.argv[2], 'wb').write(raw)
