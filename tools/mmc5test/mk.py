"""Builds the MMC5 check from code.bin (8 KB, at $E000): PRG ROM in pieces
of 8 KB, each the same code with its own number in its first byte.

    mk.py code.bin out.nes [n8|nes2]

n8     512 KB, with the header of an MMC5 ROM the EverDrive N8 replica runs:
       battery, PRG NVRAM 64 << 11, CHR RAM 64 << 13. Runs on that N8, the
       MiSTer and Mesen.
nes2   256 KB, NES 2.0: 8 KB of PRG RAM, 8 KB of CHR RAM. Runs on the MiSTer
       and Mesen; the N8 replica shows a gray screen with it.
"""
import sys

code = bytearray(open(sys.argv[1], 'rb').read())
kind = sys.argv[3] if len(sys.argv) > 3 else 'n8'
assert len(code) == 0x2000
pieces = {'n8': 64, 'nes2': 32}.get(kind)
if pieces is None:
    sys.exit("n8 or nes2")
prg = bytearray()
for n in range(pieces):
    # The code in every piece, so the ROM starts whichever 8 KB a cartridge
    # puts at $E000 first; the tests read only each piece's first byte.
    piece = bytearray(code)
    piece[0] = n
    prg += piece
header = bytearray(16)
header[0:4] = b'NES\x1a'
header[4] = len(prg) // 0x4000
header[5] = 0                        # CHR RAM
header[7] = 0x08                     # NES 2.0
if kind == 'n8':
    header[6] = 0x52                 # mapper 5, battery
    header[10] = 0xB0
    header[11] = 0x0D
else:
    header[6] = 0x50                 # mapper 5
    header[10] = 0x07
    header[11] = 0x07
open(sys.argv[2], 'wb').write(header + prg)
print("wrote", sys.argv[2], len(header + prg), "bytes, header", header.hex(' '))
