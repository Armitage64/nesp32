# mmc5test

A test ROM that checks whether a cartridge's MMC5 does what an AxROM game
moved to MMC5 needs. It was written for R.C. Pro-Am II's netplay ROM
(`apps/rcproam2/PLAN.md`), which needs CHR RAM, one-screen nametables
switched mid-frame, whole 32 KB banks of PRG and PRG RAM.

```sh
make            # build/mmc5test.nes and build/mmc5test_nes2.nes
```

It needs ca65 and ld65 (cc65) and Python 3.

- `build/mmc5test.nes` is 512 KB, with the header of an MMC5 test ROM that
  an EverDrive N8 replica runs: `20 00 52 08 00 00 B0 0D` (battery, PRG
  NVRAM 64 << 11, CHR RAM 64 << 13). Use this one.
- `build/mmc5test_nes2.nes` is 256 KB with a plain NES 2.0 header (8 KB of
  PRG RAM, 8 KB of CHR RAM). The N8 replica shows a gray screen with it.

## What it shows

Blue for a moment once the set-up is done, then yellow while CHR RAM is
tested: there is no font before that test. If it stays yellow, CHR RAM
does not work. After that, white text on teal. Each test shows its name
and "..." while it runs, then PASS or FAIL. A ROM that stops shows the
test it stopped in, with the "..." still there.

At the end the backdrop is green when every test passed and red when any
failed. The scanline IRQ switches to the other nametable from line 140
down, as a status bar's split would. The three lines at the bottom are
from that nametable. If they can be read and hold still, the mid-frame
switch works. The IRQ line shows the IRQs counted in 60 frames.

| Line | What it checks |
|---|---|
| CHR RAM WRITE/READ | 1 KB of font into $0000 and a pattern into $1000 through $2007, read back, in 4 KB CHR mode (mode 1) |
| ONE-SCREEN $5105 | a byte written with all four nametables from CIRAM A ($00), another with all from B ($55), each read back under each, and A B A B ($44) |
| PRG RAM 8K | all 8 KB at $6000 written and read back |
| EXRAM AS RAM | the 1 KB at $5C00, in ExRAM mode 2 |
| MULTIPLIER | $5205/$5206: 13 x 11 and 255 x 255 |
| CHR 8K MODE 0 | the same CHR RAM read back in 8 KB CHR mode |
| PRG 8K MODE 3 | each 8 KB at $8000 by $5114 |
| PRG 16K MODE 1 | each 16 KB at $8000 by $5115 |
| PRG 32K BY MODE 1 | each 32 KB bank as two writes, $5115 then $5117, the second one swapping $C000-$FFFF under the running code |
| RAM KEPT OVER BANKS | PRG RAM still holds after switches in modes 1 and 3 |
| SCANLINE IRQ | $5203/$5204: one IRQ a frame at line 140 |

## What it was seen to do (2026-11-30)

- **Mesen** and the **MiSTer**: every test passes.
- **EverDrive N8 replica** (firmware with full MMC5 support, by its owner's
  account): every test passes except CHR 8K MODE 0, which fails. With
  `mmc5test_nes2.nes` the screen is gray. An earlier version that tested
  MMC5's 32 KB PRG mode (mode 0) stopped in that test. An earlier one that
  went straight to mode 0 at reset showed a gray screen. This version sets
  the MMC5 up as that N8's own MMC5 test ROM does: PCM and its IRQ off
  ($5010, $5015), PRG mode 3 with $5117 = $FF, CHR mode 1.

So on that N8 a game gets its 32 KB banks from PRG mode 1 (two writes)
and its 8 KB of CHR RAM from CHR mode 1 ($5123 = 0, $5127 = 1).
