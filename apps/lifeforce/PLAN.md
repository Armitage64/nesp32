# Life Force for two consoles: the plan

What was found out about Life Force (Konami, 1988, the US release) before
any work on its netplay ROM, and the plan for that work. Life Force is a
shooter for two played at once, on one screen: each player has a ship,
and the two scroll through the stage together. The measurements in "The
ROM" to "The cartridge" were made in Mesen 2 on the original ROM, or on
the original with a few bytes changed to stand in for a session
(`probes/`), with scripted play and no session, before the work.

**Where it stands** (2026-12-07): steps 1 to 5 of "The work" are done:
the netplay ROM has its session, its menu and two faster routines, and has
played in the simulation, in Mesen against `host/peer_player.py` and
between two Mesens. Nothing has been tried on hardware, and the release
(the patch, the web site, the docs' lists) is held. `README.md` says what
the netplay ROM is now and what was learned; this file, how it got there.

The short of it: a good candidate. Its NMI is built as Contra's is, and
Contra's port is the model for nearly all of it: the exchange at the
controller read, the music in every NMI, the random number from the main
loop, an MMC3 with PRG RAM for the room. Given the same buttons each tick,
the game plays the same whatever its timing, once the main loop's random
number is dealt with as Contra's was. The exchange's cycles cost little in
five stages of six; stage 3 stands still in 1.7% of frames at 14 cycles a
bit, against 0.1% alone. What is new next to Contra: there is no
disassembly, so the build makes one as Rescue Rangers' does; and the
screen is split at sprite 0 every frame, for the status bar, which a
stall has to keep doing.

## The ROM

| | |
|---|---|
| File | 131,088 bytes, iNES header `4E 45 53 1A 08 00 21 00 …` |
| Board | UxROM (mapper 2): 128 KB of PRG ROM in eight banks of 16 KB, bank 7 fixed at $C000; 8 KB of CHR RAM; vertical mirroring; no PRG RAM |
| PRG CRC32 | `C4BC85A2` (the whole file: `F7B55696`) |
| File SHA-1 | `56167c8fb79645b830934aba5f916d44bb36cad6` |
| File SHA-512 | `0bdfc5c0a0d4a117e82086f249d63b2520f9fc5258072ce35d87d90933630574a21801807c4970c51228cb1b82c487f5fa11a63075879090b69666f04ce9f98b` |

The game is not in the repository; `baserom.nes` is the player's own copy,
as for every port.

## The game, as far as it has been read

There is no disassembly, here or that a search of GitHub found. What is
below was read off the ROM with py65's disassembler and watched in Mesen.

- **The NMI** (`$E76B`) turns the picture off, makes the OAM DMA and
  looks at `$1B`, set while the last frame's work is under way.
  - *A tick* (`$1B` clear): the PPU's writes (`$C009`), the scroll, the
    sound engine (bank 3, `$8001`), **the controllers (`JSR $EE2F` at
    `$E7B4`)**, `$E663`, then the game's work (`$ED1D`, by the mode in
    `$18`; play is mode 5), the split at sprite 0 (`$E826`, `$E813`), and
    the end of the PPU's buffer (`$F54A`).
  - *A lag* (`$1B` set, `$E7D2`): the sound engine, and the split, which
    it waits for. It sets the split's budget, `$50`, to `$FF`.
  - So the music already runs in every NMI, and all of the game runs in
    the NMI, as in Contra, Jackal and TMNT II: a tick is the NMI that runs
    the game, and a lag is the game's own lag frame.
- **The main loop** (`$E761`) only adds the NMI's count of ticks (`$1A`)
  to `$2D` for as long as the CPU is idle, as Contra's does to its random
  number. The game reads `$2D` (in banks 4, 5 and 6), so two consoles
  given the same buttons would play different games. Contra's answer
  fits: a main loop that does nothing, and `$2D` stirred once a tick.
- **The controllers** are read once, in `$EE2F`, each port's D0 and D1
  ORed (a Famicom's pads), into `$04` and `$05`; held in `$F1`/`$F2`,
  newly pressed in `$F5`/`$F6`. With `$1D` clear (1 PLAYER) port 2 is
  ORed into player 1. The pause (`$FD81`, `$24`) looks at player 1's
  Start alone, so only player 1 can pause, as in Contra.
- **No samples.** No write to `$4010`-`$4013`, nor one to `$4015` with
  the sample channel's bit, in all the play below (some 100,000 frames of
  play for two over the six stages). A play for one wrote `$4011` (the
  channel's level) a few times, which fetches nothing. So the session's
  read can read once: no "phantom Right" (`docs/PHANTOM-RIGHT.md`).
- **The split.** The status bar at the foot is the other nametable, from
  sprite 0's hit at line 198. The game keeps a budget in `$50`, set each
  tick (`$FC16`, from a table by `$40`) and spent by its objects
  (`$C394`, `$CC69`, `$D4B6`); when it runs out the work stops to make the
  split (`JSR $E826`, or `$E817` if the hit has come), and goes on after.
  So the work may run past line 198 and the split still comes on time.
  At the start of play's work (`$FC41`) it waits for the hit's flag to
  clear, which is at the end of the vblank. None of these waits changes
  the game: see "Timing", below.
- **The sound engine** writes `$E0`-`$EF` and `$0600`-`$06FF`
  (`probes/frame.lua`'s `sound.txt`).
- **The stage** is `$30`, 0 to 5, which also picks the stage's bank
  (`$E66B`, a table at `$E681`). Poked between Start on the title and the
  stage's load, the game starts there.
- **Banks.** Each bank has its own number at `$8000`; `$E619` switches by
  writing the number to a table of them at `$FFD0` (`STA $FFD0,Y`, for
  the bus conflict), keeping the last in `$27`. The NMI puts the game's
  bank back as it leaves.
- **The reset** (`$E70A`) clears `$xx01`-`$xxDF` of each page, not
  `$xx00` nor `$xxE0`-`$xxFF`, and keeps the top score at `$07E0` and up
  while a signature at `$07F0` holds. A session clears all 2 KB, as every
  port now does.
- **The Konami code** on the title gives 30 lives, to each player in a
  game for two.

## Timing: the same game whatever its cycles

The netplay ROM's NMI will make an exchange at the controller read, so
every tick's work will start some 2,500 cycles later than the original's
(the line at 14 cycles a bit; some 3,100 at the link's 21). The split's
budget, the waits for sprite 0 and the lags will fall elsewhere than on
the other console. That must change nothing of the game.

`probes/delayrom.py` makes the controller read 2,549 or 3,079 cycles
longer, and with `--noidle` stills the main loop; `probes/frame.lua`
plays each stage for two with the same buttons by the tick on each build,
and sums the game's RAM at each tick's start, less the stack, the sound
engine's (`$E0`-`$FF`, `$0600`-`$06FF`), `$2D` and `$50`. With the main
loop still, the three builds played the same game tick for tick in all six
stages: 6,000 frames each, some 33,000 ticks a build. (The bytes the
sum leaves out did differ, as they should: `$50` from the first tick,
the sound engine's once the lags fell differently.)

So the digest leaves out the sound engine's memory, `$2D`'s stir (or
`$2D` is stirred once a tick, and then it is in), `$50`, and the split's
flags `$F9`-`$FB`; and the netplay ROM's main loop does nothing.

## The frame time

The same buttons by the tick, a game for two, each stage from its start
(`probes/run.sh stages`, 6,000 frames a stage). "Lost" is the frames of
play that ran no tick up to the tick the slowest build reached:

| Stage | Ticks | Original | +2,549 cycles (14 cycles a bit) | +3,079 (21) |
|---|---|---|---|---|
| 1 | 5,607 | 2 (0.04%) | 12 (0.21%) | 28 (0.50%) |
| 2 | 5,242 | 390 (6.92%) | 391 (6.94%) | 393 (6.97%) |
| 3 | 5,486 | 6 (0.11%) | 96 (1.72%) | 149 (2.64%) |
| 4 | 5,552 | 81 (1.44%) | 81 (1.44%) | 83 (1.47%) |
| 5 | 5,600 | 8 (0.14%) | 25 (0.44%) | 35 (0.62%) |
| 6 | 5,421 | 210 (3.73%) | 211 (3.75%) | 213 (3.78%) |

Contra's stages 1, 4 and 6 stood still in 0.74% of frames of play at 21
before its port made the game faster, and Rescue Rangers' in 1.41%. At 14
Life Force is near those in five stages; stage 3 is the one to work on.
Stages 2, 4 and 6 lag about as much in the original, and the exchange
hardly changes that; why their lags do not grow with it is not known
yet (frames that overrun by far more than an exchange, perhaps).

**With power-ups.** The scripted players above die often and keep no
power-up. With `PROBE_POWER=1` both ships are powered up as fully as the
probe can: the power meter (`$78`, `$79`: 1 speed to 6 the shield, which
A takes, `$C604`) is put at missile, laser, option four times and speed
twice before each A press, and again every 150 ticks, as the deaths take
them away. `PROBE_POWER=1 probes/run.sh stages`:

| Stage | Ticks | Original | +2,549 cycles (14 cycles a bit) | +3,079 (21) |
|---|---|---|---|---|
| 1 | 5,390 | 48 (0.88%) | 182 (3.27%) | 245 (4.35%) |
| 2 | 5,180 | 437 (7.78%) | 449 (7.98%) | 454 (8.06%) |
| 3 | 5,415 | 59 (1.08%) | 173 (3.10%) | 220 (3.90%) |
| 4 | 5,545 | 84 (1.49%) | 88 (1.56%) | 90 (1.60%) |
| 5 | 5,570 | 3 (0.05%) | 37 (0.66%) | 65 (1.15%) |
| 6 | 5,104 | 495 (8.84%) | 512 (9.12%) | 531 (9.42%) |

So with power-ups stages 1 and 3 stand still in some 3% of frames at
14, 2.4 and 2.0 points more than the original; the rest change little.

**Where a tick's work goes** (`PROBE_PROFILE=1`, `probes/profile.py`;
the original with power-ups, stage 1, 2,630 ticks): 15,790 cycles a tick
on average, the waits for sprite 0 among them. The sprite pass is the
most of it: `$F676` (its loop over the objects, 2,290 cycles a tick)
and `$F6F0` (each object's 8x16 sprites into the OAM's page, a step of
`$C4` places for the flicker, 2,560), together some 30%. It is Contra's
engine's pass (the same step of `$4C` from frame to frame, the places
left in `$07`), which Contra's netplay ROM builds with less work
(`apps/contra/net/sprites.inc`, some 900 cycles a frame there); the
same could be done here. Next, at 400 to 1,100 cycles a tick each:
`$E3B8`, `$CBDB`, `$D49B` (the objects, with the split's budget),
`$CD7A`, `$D219`.

## The cartridge

The fixed bank has 149 bytes in runs of 64 or more of `$00`/`$FF`, and the
whole ROM some 1.7 KB, spread over the banks; bank 3, the sound's, has
none. Rescue Rangers' netplay is some 4.6 KB and Bubble Bobble's 5.2 KB.
So the netplay ROM moves to an MMC3
(mapper 4) with 8 KB of PRG RAM and the same 8 KB of CHR RAM, as Contra's
did from the same board (`apps/contra/net/cart.inc`, its
`docs/Netplay.md`, "The cartridge"): twice the PRG ROM, the game's banks
kept, the session's code in a bank of its own, and what has to run
whatever bank is in from the PRG RAM. `$E619`'s write to `$FFD0,Y` becomes
the MMC3's; the vertical mirroring is set at the reset.

## The work

1. **The build.** Done (2026-12-07): `make && make verify` rebuilds the
   original byte for byte from source that `tools/convert.py` (Rescue
   Rangers', for a UxROM, with the dispatcher's tables of addresses)
   makes from the ROM, `tools/game.map` and `tools/entries.txt`.
   `tools/trace.py` (`make trace`, some 2 minutes) runs the game in Mesen,
   not on py65, which has no sprite 0 yet: the title and its demo, a game
   for one to a game over and the continue, and each stage for one and
   for two, with the pause. It saw 9,622 instructions; 24.6 KB of the
   128 KB is placed as code, the rest written as bytes. Not traced yet:
   the end of the game, and stages past the one poked in.
2. **The simulated console.** Done (2026-12-07): `tests/console.py` is
   Contra's (UxROM, and the MMC3 for later) with sprite 0's hit, whose
   flag stands until the next vblank ends, as the game's waits need; the
   waits on it are skipped rather than stepped (some 100 frames a second
   of play for two). Against Mesen, with the same buttons by the tick and
   the main loop still in both: the same RAM at every tick's controller
   read for 2,500 ticks, power-on to stage 1 for two, but for scratch, the
   stack, the sound's and the split's timing. `make test`: a game for two
   with its split; the original not the same on two consoles; with the
   main loop's stir left out, the same game at frames 7% shorter and 5%
   longer.
3. **The MMC3 cartridge.** Done (2026-12-07): `build/lifeforce_net.nes`,
   256 KB on an MMC3 with 8 KB of PRG RAM, an NES 2.0 header
   (`net/cart.inc`, `net/lifeforce_net.cfg`, `patches/`). The fixed bank
   keeps only the reset's setting of the MMC3, in `FREE_7_3F3B` (64 of
   its 149 bytes); the bank switch and the lag's repair of a switch it
   broke into (Contra's `net_lag_leave`) run from the PRG RAM, copied
   there from bank 8 before the game's reset. In the simulation the same
   game as the original tick for tick, power-on through 1,500 ticks of
   stage 1 for two, and a lag that breaks into a switch before any of its
   instructions leaves it right (a test that fails without the repair).
   In Mesen, stage 3 for two plays with its picture and split.
4. **The session and the menu.** Done in the simulation, and the menu
   and a session's start in Mesen (2026-12-07). `net/net.inc` is
   Contra's session for this NMI: a gate after the NMI's OAM DMA (the
   menu, a lag, a stalled tick, or a tick); the exchange in place of
   `CTRL_READ`, which a stall leaves for the end of the NMI, splitting the
   status bar as the work would have; a stalled NMI's picture, scroll and
   sound; `RANDOM` stirred once a tick and the main loop still; all 2 KB
   cleared at a session's start, which begins at the title with player
   1's Start pressed for 2 PLAYERS; the digest of the zero page from
   `$10` less `SPLIT_BUDGET`, `BANK_LAST` and the sound's, the pads, the
   scroll and the sprites; `net_differ`'s dump; the line at 14. Its
   memory is in the PRG RAM; the library has the five bytes of zero page
   the game never touches (`$F0`, `$F3`-`$F4`, `$F7`-`$F8`) and the
   game's scratch `$07`. The menu (`net/menu.inc`, bank 9) is R.C. Pro-Am
   II's, with its own font in the CHR RAM at `$0000` (empty at the
   title), on the second nametable, in the title's palette: LOCAL GAME
   goes back to the title as it was. `make test`: 29 tests, among them
   sessions on networks slow, jittery and lossy, a stall's split, the
   digests that differ and their dumps, the line's rate, and the menu by
   code and by address. In Mesen, against the bridge's idle peer: the
   menu, HOST GAME, the line at 14 and a game for two; and LOCAL GAME.
   Two Mesens in a session (`tools/mesen_pair.py` with
   `probes/session.lua`, paced to the NES's frame rate, by address on one
   computer; `probes/pair.py` reads what each side wrote), 2026-12-07:
   each side's menu, HOST GAME and JOIN GAME, then play. Stage 1, 4,000
   frames: the same game on both at all 3,477 ticks both took, the delay
   1 throughout, the line at 14, no stalls, 0.47% of the frames of play
   standing still (the game's own lags, and frames with no NMI), until a
   game over and the CONTINUE screen, the same on both. Stage 3 with 30
   lives each (`SESSION_STAGE=2`), 6,500 frames: alike at all 5,894
   ticks, delay 1, no stalls, 1.68% standing still, all lags: what the
   probe's stand-in for the exchange said (1.72%, "The frame time"). The
   split at lines 198 to 201, as the original's.
5. **The sprite pass, faster.** Done (2026-12-07): `net/sprites.inc`,
   from the PRG RAM, in place of `$F676` (`$E663`'s jump), but in the
   `_slow` build: the empty slots in a shorter loop, each tile's next
   place from a table, and the places left hidden by a run of stores in
   the order the step visits them, entered at the first and ended after
   the last. It leaves the OAM's page, `$00`-`$0F`, X and Y as the
   game's does (`tests/test_sprites.py`: 150 random memories; and the
   game, tick by tick, against the `_slow` build). A frame of stage 1's
   objects: 2,282 cycles, where the game's took 3,511; every slot full:
   3,883 against 4,826. With power-ups, in the netplay ROM with an
   exchange's cycles burned and no menu (`make probe-roms`,
   `PROBE_POWER=1 probes/run.sh passes`; the two builds the same game at
   every tick of every stage):

   | Stage | The game's pass | `net/sprites.inc` |
   |---|---|---|
   | 1 | 3.83% | 2.94% |
   | 2 | 9.71% | 9.63% |
   | 3 | 3.23% | 2.28% |
   | 4 | 1.58% | 1.53% |
   | 5 | 0.89% | 0.53% |
   | 6 | 9.36% | 9.10% |

   (The netplay ROM stands still more than the original with the
   exchange's cycles alone, "With power-ups": its stir, its read and the
   MMC3's switches cost too.) Four sessions between two Mesens with
   power-ups, stages 1 and 3, each build: alike at all 23,333 ticks.
   What is left of the pass is mostly the tiles of objects that are lists
   (some 92 cycles a tile).

   **And the background's map** (`net/playfield.inc`, 2026-12-07):
   `$E3B8` takes a point of the screen to its bit in the map of the
   background at `$0500`; the objects that keep to the ground ask it some
   12 times a tick (`$CC9C` 61% of the calls, `$CD8D` 32%, `$C3DF` the
   rest: `PROBE_CALLERS=E3B8`). Its column's bit and byte from tables
   save some 10 cycles a call of its 100; it leaves A, X, Y, the flags,
   `$00`, `$07` and the pads' bytes as the game's
   (`tests/test_playfield.py`, 3,000 random memories). With both, stage 1
   powered up stands still in 2.75% of frames (2.94% with the sprite pass
   alone), stage 3 in 2.26% (2.28%), stage 6 in 9.05% (9.10%): what was
   reckoned. More would mean the callers' own loops (`$CC66`, `$CD87`),
   which keep what the map's look leaves; next in the work after them,
   `$CBDB` and `$D49B`.
6. **The frame time** with power-ups (above), and if stage 3 or the
   options need it, the game's own routines made faster from the PRG RAM,
   as Contra's sprite pass and bullet test were.

   **Where a tick's work goes, again** (2026-12-07, before the split's
   IRQ; the netplay ROM with the faster pass and map, power-ups, 4,000
   frames a stage, `PROBE_PROFILE=1`): 13,200 to 15,600 cycles a tick.
   The sprite pass, still the most, some 3,300 (25%: most of it the
   lists' tiles, some 97 cycles each); the map's look 820; the enemies'
   loop `$D49B` 600 with what it calls, among them the bullets' test
   `$D219` 450-550 (an unrolled loop's worth some 200); the shots'
   `$CBDB`/`$CC66` 500-600 and `$CD7A` 400-500; the game's looks at sprite
   0 (`SPLIT_IF_HIT_2`) 400-440, 20 to 27 a tick; `DISPATCH` 270-290;
   the wait for sprite 0 as the budget runs out (`SPLIT_WAIT`) 0 in
   stages 1 and 3 but 726 a tick in stage 2 and 1,224 in stage 6, which
   is what the IRQ below was for. `build/annot.py` (not kept) put the
   profile against the source line by line: no line past the sprite
   pass is hot, the work is spread over the objects' routines.

   **After the hardware trial** (2026-12-08): the status bar's jump
   fixed (README.md, "The frame rate"); the music's step after the work
   tried and dropped; the $1000 table's pairs moved into the $0000
   table's looked into and stopped; the exchange after the work reckoned
   again, at a few tenths of a point a stage (README.md, "Not done", and
   "What has been learned"). Stopped there, the frame time as the table
   in README.md has it.

   **The split from the MMC3's IRQ** (`net/split.inc`, 2026-12-07). A
   probe of the waits (`wait` and `polls` in `nmi.csv`) found that the
   lags of stages 2 and 6 were mostly the work waiting for sprite 0 once
   its budget ran out ($2C a tick in the stages that scroll up): of 527
   frames that stood still in stage 2, 285 would not have without the
   wait; of 488 in stage 6, 343. The IRQ at the end of line 197 makes the
   split, and the work's looks and waits return at once. The CHR RAM's
   halves swapped and each sprite's tile bit 0 turned over, for the
   counter to count once a line (README.md, "The frame rate"). In Mesen,
   with power-ups, the same game as the `_slow` build at every tick of
   every stage, standing still in 2.26%, 6.06%, 2.49%, 1.19%, 0.52% and
   2.69% (with the faster pass and map alone: 2.75%, 9.63%, 2.26%,
   1.53%, 0.53%, 9.05%). Two Mesens in a session, stages 2 and 3: alike
   at every tick, the split on line 198. The simulated console has the
   MMC3's IRQ now (`tests/console.py`). Not tried on hardware.
7. **The rest of a game for two**: what happens when one player runs out
   of lives (a life taken from the other, as in Contra, or a wait), the
   continue, a game over and the title in a session. Not read yet.
8. Hardware, then the docs and the release (the skill's "Shipping a
   change").

## The probe

```sh
probes/run.sh stages                          # the table above (some 80 s)
probes/run.sh one baserom.nes build/p 2 6000  # stage 3, one ROM
```

`nmi.csv` has an NMI a line: cycles from the NMI to the controller read
(`pad`), to the end of the work (`work`) and to the split (`split`), each
with its line, `lag` on a lag, and `sum`, the game's RAM at the tick's
start. `PROBE_DUMP_FROM`/`PROBE_DUMP_TO` (ticks) write the whole RAM at
each tick between to `dumps.txt`, and `probes/dumpdiff.py` shows where two
builds' first part.
