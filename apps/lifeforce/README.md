# Life Force for two consoles

Konami's Life Force (NES, 1988, the US release) is a shooter for two
played at once, on one screen. This is its netplay ROM for nesp32: each
player on a console of their own, each console with a nesp32 on
controller port 2.

**Played through on hardware**, on a real NES and on the MiSTer, each
time with nesp32 firmware 0.5.0 (2026-12-07, the build of 39f0875, a
session between two consoles): no bug that broke the game. It plays well
but where many sprites are on the screen at once and in the bosses' fights,
which slow down a lot, as the original's do. The one glitch: in stages 2
and 6, among many asteroids or the moai heads, the status bar jumped up
and down. Tried again with the build of 1ea8976 (2026-12-08): it still
jumped, mostly by a little and now and then by a lot, and was now and
then torn for a frame, on hardware and in Mesen. Both found and fixed
in Mesen ("The frame rate", the split from the MMC3's IRQ), and tried with
the build of 8d29bfc: greatly better, but still a line's jump among
dozens of small asteroids, and now and then the status bar at the top of
the screen for a frame among the three big ones. Fixed for that (an NMI
that breaks into a late split ends it) and tried with the build of
e1262a3 (2026-12-09): the line's jump, which the original has too (a
longplay of it shows the same), and the status bar at the top more often
than before. That one's cause, found in Mesen since, was a lost NMI (the
play routine's wait, "A frame with no NMI"); fixed, and tried with the
build of bd10a6d (2026-12-09): stages 2 and 6 played through, the status
bar never at the top. What else has been tried, and where (December 2026):

- **In Mesen, against `host/peer_player.py`** as the other console: a
  session through stage 1, which worked and felt responsive (2026-12-07).
- **Two Mesens in a session** (`tools/mesen_pair.py`, paced to the NES's
  frame rate, on one computer by address): stage 1, and stage 3 with
  power-ups, each console the same game as the other at every tick; and
  with the status bar split from the MMC3's IRQ, stages 2 and 3 with
  power-ups, alike at every tick, the split on line 198.
- **One Mesen with the bridge's idle peer:** the menu, HOST GAME, the
  line at 14 cycles a bit, a game for two; and LOCAL GAME.
- **The simulation** (py65: two consoles, each with nesp32's firmware
  built for this computer, and a network between): sessions on networks
  slow, jittery and lossy, the menu by code and by address, the digests
  and their dumps, the split's IRQ (`make test`).

`PLAN.md` has what was found out before the work began, the measurements
the work was guided by, and each step of it as it was done.

## Building

You need your own copy of the US release, as `baserom.nes` here. It is
not in the repository (`*.nes` is ignored).

```sh
make && make verify     # build/lifeforce.nes, and its SHA-512 checked;
                        # build/lifeforce_net.nes, the netplay ROM;
                        # build/lifeforce_net_slow.nes, the same with the
                        # game's own routines where the netplay has faster ones
make debug              # build/lifeforce_net_debug.nes: Select in the
                        # pause ends the stage ("Trying every stage")
make test               # the simulation's tests
make trace              # tools/entries.txt again, from the game in Mesen
make probe-roms         # the probes' builds ("Measuring")
make bps                # dist/lifeforce_net.bps again, for players
```

Players don't build it: `dist/lifeforce_net.bps` is the netplay ROM as a
patch to the US release (262160 bytes made from the original's 131088,
CRC32 `F7B55696`), which they apply to their own copy, and which holds
none of the game (`tests/test_patch.py`). After a change to the netplay,
`make bps` and commit it.

The ROM's SHA-512 is in the Makefile (`SHA512_ORIGINAL`); its SHA-1 is
`56167c8fb79645b830934aba5f916d44bb36cad6`.

There is no disassembly of the game to start from, so the build makes one,
as Rescue Rangers' does. `tools/trace.py` runs the game in Mesen and notes
every instruction it runs (`tools/entries.txt`); `tools/convert.py`
follows the code from there and from the names in `tools/game.map`, and
writes ca65 source of the whole ROM to `build/gen`, every byte from
`baserom.nes`. None of the game is in the repository: only addresses,
names and comments. The trace runs in Mesen, not on py65 as Rescue
Rangers' does, because the game waits for sprite 0's hit, which py65 did
not have when the trace was made. It has seen 9,622 instructions: the
title and its demo, a game for one to a game over and the continue, and
each of the six stages for one and for two, with the pause. Some 24.6 KB
of the 128 KB of PRG ROM is placed as code; the rest is written as bytes,
which rebuild the ROM all the same. The end of the game is not traced.

`tools/game.map` is in the repository although `*.map` is ignored (for
ld65's maps): it was added with `git add -f`, as Rescue Rangers' was.

**Changing the game's source.** `patches/` holds the netplay's lines, as
diffs with no lines of context, so they apply by line number alone: a
change to `tools/game.map` or `tools/entries.txt` that moves the converted
source's lines would put them in the wrong place. `tools/net_edits.py`
puts the same lines into `build/src` from `build/gen` by what they
replace, wherever it has moved to; after such a change:

```sh
rm -rf patches build/src build/upstream.stamp
make build/upstream.stamp && python3 tools/net_edits.py && make patches && make
```

A new change to the game is made in `tools/net_edits.py`, and `patches/`
written from it so.

## The cartridge

The game's own board is a UxROM: 128 KB of PRG ROM in eight banks of
16 KB, the last fixed at $C000, 8 KB of CHR RAM, vertical mirroring, and
no PRG RAM. The fixed bank has 149 bytes free (`FREE_7_3F3B`), and the
whole ROM some 1.7 KB, in pieces.

So the netplay ROM is on an MMC3 (mapper 4) with 256 KB of PRG ROM, 8 KB
of PRG RAM and the game's 8 KB of CHR RAM, with an NES 2.0 header, as
Contra's is (`net/cart.inc`, `net/lifeforce_net.cfg`).

- **The banks.** The game's banks 0 to 6 are the MMC3's 8 KB banks two by
  two, R6 at $8000 and R7 at $A000; its fixed bank 7 is the MMC3's last
  two, the last in the file. Bank 8 (after bank 6 in the file) holds the
  PRG RAM's image, and bank 9 the menu; banks 10 to 15 are empty. Each
  bank begins with its own number, as the game's do: `LDA $8000` is how
  the game tells which bank is in.
- **The fixed bank keeps only the reset's setting of the MMC3**, in
  `FREE_7_3F3B` (64 of its 149 bytes): the PRG RAM on, the scanline
  counter's IRQ off, vertical mirroring, the CHR RAM in order, bank 8 in
  to copy the PRG RAM's image from, then bank 0 and the game's reset.
- **The PRG RAM** holds the session, nesp32's library, the bank switch,
  the faster routines, and the netplay's memory (`net/ram.inc`). The game
  switches its bank in one place (`SET_BANK_Y`, a write to a table of the
  banks' numbers, for the bus conflict), which now jumps to the PRG RAM's
  `net_set_bank`: R6 and R7, two writes each.
- **A lag that breaks into a switch.** A lag's NMI switches to bank 3 for
  the sound engine and back, and may come between a register picked and
  its bank written. As in Contra, the NMI's switch back
  (`net_lag_leave`) looks at where it returns to, and if that is in
  `net_set_bank` it returns to its start, so the switch is made again
  whole (`tests/test_cart.py` breaks in before each of its
  instructions).
- **The scanline counter's IRQ** splits the status bar in play, and needs
  the CHR RAM's halves swapped by the MMC3 while the picture is drawn
  ("The frame rate"). The NMI puts them back in order for its own writes
  to the PPU (stage 3 writes tiles in its NMIs), and swaps them after; and
  so does `L7_E8C3`, which turns the picture and the NMI off for a screen's
  load of tiles from the work (`net_picture_off`).
  The IRQ vector is `net_irq`'s, in the PRG RAM.

With no session the netplay ROM plays the same game as the original, tick
for tick, given RANDOM's stir once a tick ("What had to change in the
game"; `tests/test_cart.py`).

## The game, as far as it has been read

- **The NMI** (`$E76B`) turns the picture off, makes the OAM DMA and
  looks at `WORK_BUSY` ($1B), set while the last tick's work is under way.
  A tick's NMI (`NMI_TICK`) makes the PPU's writes, sets the picture and
  the scroll, runs the sound engine (bank 3, `$8001`), reads the
  controllers (`CTRL_READ`, `$EE2F`), and does the tick's work
  (`GAME_TICK`, by `MODE`). A lag's (`NMI_LAG`) runs the sound engine and
  little else. All of the game runs in the NMI, as all of Contra's does:
  a tick is the NMI that runs the game, and a lag the game's own lag
  frame. The music already runs in every NMI.
- **The status bar is split from sprite 0's hit**, at line 198, in every
  frame of play. The work keeps a budget of cycles (`SPLIT_BUDGET`, $50),
  set each tick and spent by its objects; when it runs out the work stops
  to make the split (`SPLIT_WAIT`), and goes on after, so a tick's work may
  run past the split and the split still comes on time. Play's work also
  waits at its start for the hit's flag to clear (the vblank's end). None
  of these waits changes the game; the budget and the split's bytes
  ($F9-$FB) are left out of the digest.
- **The main loop** (`MAIN_LOOP`) only adds `TICK_COUNT` to `RANDOM` ($2D)
  for as long as the CPU is idle, as Contra's does: the game's random
  number hangs on each frame's cycles.
- **The controllers** are read once, D0 and D1 of each port ORed (a
  Famicom's pads), into `PAD_1` and `PAD_2`; held in `HELD_1`/`HELD_2`,
  newly pressed in `PRESSED_1`/`PRESSED_2`. In a game for one, port 2's
  buttons are player 1's too. The pause (`PAUSE`, `$FD81`) is player 1's
  Start alone.
- **No samples.** No write to the sample channel's registers in some
  100,000 frames of play for two, so a single read of the controller is
  safe (no "phantom Right", `docs/PHANTOM-RIGHT.md`).
- **Lives** are at $34 and $35. A player out of lives who presses A takes
  one of the other's (`$C449`), as in Contra.
- **The power meter** is at $78 and $79 (1 speed to 6 the shield), which A
  takes (`$C604`): speed in $80, missile in $86, ripple or laser in $76,
  the options in places from $90.
- **The title** (`MODE` 1): Select moves `TITLE_CURSOR` ($22) between 1
  PLAYER and 2 PLAYERS, and Start begins a game (`TITLE_GAME`, `MODE` 3),
  for which `TWO_PLAYERS` is set from it. The Konami code gives 30 lives
  each. Some 240 ticks with nothing pressed, and the demo begins.
- **The stage** is `STAGE` ($30), 0 to 5, which also picks its bank. Put
  in while a game starts, the game starts there.
- **The sound engine** keeps $E0-$EF and $0600-$06FF.
- **The reset** clears $xx01-$xxDF of each page, not the rest.
- **The zero page is all but full**: the game never touches only $F0,
  $F3-$F4 and $F7-$F8 (the trace's record of the RAM it uses).

## How the netplay works

Contra's session (`apps/contra/net/net.inc`), for this NMI, which is built
like Contra's, with nesp32's other games' menu. What every netplay game
shares (the menu, what a tick, a stall and a lag are, the exchange, the
delay, the digest and the dump) is in nesp32's
[`docs/MULTIPLAYER.md`](../../docs/MULTIPLAYER.md). This is what is Life
Force's own.

### Playing

At the title, Select moves the cursor to 2 PLAYERS, and Start there opens
the menu: HOST GAME, JOIN GAME (by a room's code, or with Select by an
address) and LOCAL GAME. 1 PLAYER is the original's, and says nothing to
a nesp32. Once the two nesp32s are joined, both consoles start again from
a reset with all 2 KB of RAM cleared, and the title's Start is pressed
for 2 PLAYERS on both at its first tick, so the two go from the title's
jingle into a game for two. Player 1 is on the host's console. Only
player 1 can pause.

The Konami code, entered on the host's title before the menu, carries
into the session: both players have 30 lives, on both consoles. The game
keeps it at `CODE_LIVES` ($07EF), which its reset leaves but the
session's cleared RAM does not, so `net_start_session` keeps the host's
beside `net_boot`, and the host sends it at tick 0 (`CODE_TICK`) in
place of its buttons. Both consoles put player 1's byte of that tick in
`CODE_LIVES`, with no buttons (`net_code_tick`), before the title's Start.
The guest's own counts for nothing, as only controller 1 enters it in the
original (`tests/test_lockstep.py`). Tried between Mesen and a console on
the MiSTer, each with a nesp32 (2026-12-09): 30 lives on both.

The hello is `LIFE`, version 1.

### The NMI in a session

The NMI's own first part (the picture off, the OAM DMA) is left as it
is, and then a gate (`net_nmi_gate`, in place of the NMI's test of
`WORK_BUSY`) turns the split's IRQ off, puts the CHR RAM's halves back in
order for the NMI's writes to the PPU, and picks one of four:

- **the menu's**, while it has the console (`net_menu_nmi`);
- **a lag**, the game's own (`NMI_LAG`);
- **a stalled tick's**: the NMI after one that had no buttons for its
  tick (`net_nmi_stalled`) sets the picture and the scroll as a tick's
  does, clears the split's bytes, runs the sound engine, and tries the
  exchange again;
- **a tick**, the game's.

The exchange is in place of `CTRL_READ` (`net_nmi_read`), after the PPU's
writes and the sound. With the buttons there, the game's read goes on
from its two pads (`CTRL_EDGES`) and the work runs. With none, the NMI
ends with no work, but the status bar is split as the work would have
split it (`net_stall_end`): a stall's picture keeps its status bar.

Each NMI but the menu's, once its writes to the PPU are made, sets up the
frame's split (`net_picture`, after the picture's address and scroll):
with the split on and the sprites' tiles turned over by the sprite pass,
the CHR RAM's halves swapped, the picture's tiles from $0000, the
counter loaded for an IRQ at the end of line 197, and the work's looks
at sprite 0 and its waits made an RTS ("The frame rate"). The IRQs are
let in from there on: the game's work runs in the NMI, and the main loop,
where the CPU is once the work is done, now begins with a CLI.

### What had to change in the game

- **The random number.** The main loop does nothing, and `RANDOM` is
  stirred once a tick (`net_stir`), from the number itself, `TICK_COUNT`
  and both pads, in a local game too.
- **The controller read** leaves OUT0 at mark, the line to the nesp32.
- **The NMI**: the gate, the exchange, the stall's end.
- **The reset**: OUT0 to mark, and into a session if one was asked for
  (`net_reset`, in place of the reset's `APU_INIT`).
- **The title's Start on 2 PLAYERS** opens the menu (`net_title_start`).
- **The Konami code** is carried into a session from the host's title
  ("Playing").
- **The bank switch and the lag's switch back** (the cartridge).
- **The sprite pass and the look into the background's map**, faster,
  from the PRG RAM ("The frame rate").
- **The status bar's split**, from the MMC3's IRQ in place of the work's
  looks at sprite 0 and its waits for it; and the main loop lets the IRQ
  in ("The frame rate").

### The digest, and what differs by design

The digest is of the zero page from $10, less `SPLIT_BUDGET`,
`BANK_LAST` ($27) and the sound engine's, with the pads, the scroll and
the PPU's copies; and the sprites' page. `BANK_LAST` is the bank the last
switch came from, which a stalled NMI's switch for the sound sets as a
tick's does not: the two consoles' differ when one has stalled.

A dump (`net_differ`) is the RAM as it stood at the start of the tick
whose digests differed, after the NMI's writes to the PPU: so its scratch
($00-$0F), the PPU's buffer ($0700, and `PPU_BUFFER_END`, $21, which the
NMI's writes put back to 0), `WORK_BUSY` and `PICTURE_DELAY` are the NMI's
and not where the games parted.

### Memory

The library needs six bytes of zero page: the five the game never touches
($F0, $F3-$F4, $F7-$F8) and the game's scratch $07, which its own read
leaves the last of port 2's bits in. The exchange is made in its place,
and a session leaves $07 the same on both consoles after. Everything else
of the netplay's is in the PRG RAM (`net/ram.inc`): its code up to
$7C00 (the IRQ's handler and the trampolines it rewrites among it), its
memory on the page after, the request on the next, the menu's
memory and its sprites, and `net_boot` at $7FF0, which a reset keeps.

### The menu

`net/menu.inc` is R.C. Pro-Am II's, in bank 9. The title has only the
letters of its own lines in its tiles (no G, H or J, no 0 or 3 to 7), so
the menu loads a font of its own (`tools/font.py`) into the pattern table
at $0000, which the title leaves empty (its tiles are at $1000), and
draws on the second nametable, in the title's own first palette: LOCAL
GAME goes back to the title as it was. The game's NMI sends its own
sprites' page to the OAM before the gate gives the menu the NMI, which
then sends the menu's: both in the vblank, and the menu's is what is
shown.

## The frame rate

The figures here are Mesen's, with scripted play: two players who fire,
weave and drift, by the tick (`probes/frame.lua`). "Standing still" is
the frames of play that ran no tick.

**The exchange's cost.** A stand-in for it (`probes/delayrom.py`: the
original with its controller read made 2,549 cycles longer, the
exchange's at 14 cycles a bit) stood still in each stage, with players
who keep no power-ups, in 0.21%, 6.94%, 1.72%, 1.44%, 0.44% and 3.75% of
frames, against 0.04%, 6.92%, 0.11%, 1.44%, 0.14% and 3.73% for the
original. Stages 2, 4 and 6 stand still as much in the original. In a
session between two Mesens, stage 3 stood still in 1.68%.

**With power-ups** (missile, laser, four options and speed, given again
every 150 ticks as the scripted players die; `PROBE_POWER=1`), stages 1
and 3 are the heavy ones. The netplay ROM with an exchange's cycles
burned and no menu (`make probe-roms`, `probes/run.sh passes`), the two
builds the same game at every tick:

| Stage | The original | Netplay, the game's routines | The faster pass and map | And the split's IRQ |
|---|---|---|---|---|
| 1 | 0.88% | 3.83% | 2.75% | 2.54% |
| 2 | 7.78% | 9.71% | 9.63% | 9.89% |
| 3 | 1.08% | 3.23% | 2.26% | 3.37% |
| 4 | 1.49% | 1.58% | 1.53% | 1.37% |
| 5 | 0.05% | 0.89% | 0.53% | 0.69% |
| 6 | 8.84% | 9.36% | 9.05% | 3.57% |

(The original's column is the original with no exchange. The netplay
ROM stands still more than the original with the exchange's cycles
alone: its stir, its read and the MMC3's switches cost too. With the
split's IRQ, stages 4 and 6 stand still less than the original's. The
last column is the build with the check of each sprite's table and the
split once below, 2026-12-08; without them, the first build of the
split's IRQ stood still in 2.26%, 6.06%, 2.49%, 1.19%, 0.52% and 2.69%,
but its status bar jumped.)

**The faster routines**, each from the PRG RAM, each leaving what the
game's leaves (the `_slow` build has the game's, and the tests hold the
two alike):

- **The sprite pass** (`net/sprites.inc`, in place of `$F676`), the most
  of a tick's work: some 30% of it in a powered-up stage 1. Contra's
  engine's pass, which Contra's netplay ROM makes faster too. The empty
  slots in a shorter loop, each tile's next place from a table, and the
  places left hidden by a run of stores in the order the step visits
  them. A frame of stage 1's objects: 2,282 cycles, where the game's took
  3,511; every slot full, 3,883 against 4,826.
- **The look into the background's map** (`net/playfield.inc`, in place
  of `$E3B8`'s work), which the objects that keep to the ground ask some
  12 times a tick: its column's bit and byte from tables, some 10 cycles
  a call of its 100. A little: stage 1 from 2.94% to 2.75%.
- **The status bar's split, from the MMC3's IRQ** (`net/split.inc`). The
  game splits at sprite 0's hit, early on line 197, from its work: it
  looks at the hit's flag between objects (20 to 30 looks a tick), and
  keeps a budget of cycles that its objects spend ($FF a tick in a stage
  that scrolls across, $2C in one that scrolls up), and when the budget
  runs out it waits for the hit, so that the split comes on time. The
  budget runs out early, and the CPU waits in the frames with the most
  work: in stages 2 and 6, the ones that scroll up, that wait (some 2,500
  cycles in a frame that stood still) was in most of the frames that
  stood still, in the original as here. The netplay ROM's NMI loads the
  counter of lines for an IRQ at the end of line 197; the IRQ writes the
  split's registers at the dots of line 198 that the game's wait writes
  them at, in its hblank (Mesen: line 198, dots 260 to 340, as the
  original's), and the work's looks and waits return at once.

  The MMC3 counts a line when the PPU's A12 rises after a while low,
  which it does once a line only with the picture's tiles from $0000 and
  the sprites' from $1000. The game has them the other way round, with
  8x16 sprites, whose empty slots are fetched from $1FF0: its lines would
  be counted or not by the sprites on them. So while the split is on the
  MMC3 swaps the CHR RAM's halves (its CHR mode bit, in every write to
  $8000), the picture's tiles are taken from $0000 (PPUCTRL's bit 4
  clear), and the sprite pass turns over bit 0 of each sprite's tile
  number, which picks an 8x16 sprite's table: the same tiles from the same
  CHR RAM.

  A few objects' sprites are from $1000: stage 3's big ones, stage 2's
  asteroids, stage 6's moai heads. Turned over, they are fetched from
  $0000, and the counter goes wrong on their lines both ways: a line with
  one after another sprite is counted twice, and the IRQ comes early; a
  line whose eight sprites are all such is not counted at all, and the IRQ
  comes late, after the hit, so that the status bar starts lines below its
  place (as low as line 222). That was the glitch of the first hardware
  trial. The sprite pass checks each tile it writes (`net_flip_set`,
  `net_flip_inexact`, some 5 cycles a tile), and a frame with one from
  $1000 has the game's own split (its looks and its wait as the budget
  runs out, but for the split's PPUCTRL), with the IRQ as well:

  - **In a stage that scrolls up** (2, 4 and 6) the tiles are always
    turned over, and an IRQ that comes before the hit waits for it and
    makes the split on time; one that comes after finds it made by the
    game's looks, or makes it. The game's own split there is not on time
    in a netplay ROM: its budget is counted from the work's start, which
    the exchange puts some 22 lines later than the original's, so that it
    runs out late, the hit has come, and the split is made where the work
    is, lines late, its PPUADDR written in the middle of a line. The
    original with only the exchange's cycles added (`probes/delayrom.py`)
    made stage 2's split in its hblank in 93.0% of frames, against 99.1%,
    and as late as line 204; with many sprites from $1000, as late as line
    235. Every netplay build has had it, the `_slow` one too; a smaller
    budget made it worse, the frames that stand still more and their
    splits later.
  - **In one that scrolls across** a late split only puts the status bar
    a line or two lower, as the original's own does. After a pass with a
    tile from $1000 the next turns none over, and its frame is the game's,
    with no swap, until a pass has none; an IRQ that comes early gives the
    split to the game's looks.

  **The split once.** In a frame with the game's looks and the IRQ both,
  a look that had seen the hit and the IRQ that came between it and its
  split both made one, the second two lines on, writing PPUADDR in the
  middle of the picture: the status bar torn for a frame (a session
  between two Mesens showed it, one Mesen with the probe's buttons
  hardly). `net_split_flagged` now looks at SPLIT_DONE again with the IRQ
  held off (10 cycles, which the pauses before it are short by). And one
  of the game's looks, in bank 5 at $9753, was in code the trace never
  ran, so the patches had left it calling the game's own split ($B1, the
  wrong table with the halves swapped): `tools/game.map` has an entry for
  it now, and the converted source its JSR, patched as the other eleven.

  **A split the next NMI breaks into.** The three big asteroids fill
  lines with eight $1000 sprites each, the counter misses most of the
  frame, and the IRQ comes near line 240, after the hit; its split, or a
  late one of the game's looks, was then broken into by the next frame's
  NMI, and its writes went on after the NMI had set the next frame's
  scroll: the whole of that frame from the status bar's nametable, the
  status bar at the top (on hardware). The NMI's gate now looks at where
  it broke in (`net_split_broken`): in the IRQ, it ends it; in a look or a
  wait, it returns from it; before or in the split's writes, it leaves
  the rest out. `tests/test_split.py` breaks in before each instruction
  of a split from its IRQ, and fails without it.

  **A frame with no NMI.** A read of PPUSTATUS on the dot the vblank
  begins clears its flag before the NMI is made, and that frame has no
  NMI: no picture or scroll is set, and the next frame is drawn from
  where the split left the PPU, the status bar at the top of a black
  screen. The play routine (PLAY_TICK, $FC3F) waits at the work's start
  for sprite 0's flag to clear, reading PPUSTATUS in a loop. In the
  original the work starts in the vblank and the wait is short; here,
  among the big asteroids, the IRQ comes 80 or 90 lines early (lines on
  which the counter is clocked more than once), waits for the hit, and
  the work's first part ends after the split: the loop then ran up to the
  next vblank, about one frame in a hundred in stage 2, and took the NMI
  away in 6 frames of 15,000 there and 15 in stage 6 (the probe's
  PROBE_STATUS shows each read at line 241's dot 0 or 1; the original, 2
  or 3 a stage, at the stage's end). `net_play_wait` waits instead, once
  the frame's split is made, for the next NMI (a lag's, which waits for
  the flag itself) to clear SPLIT_DONE, with no read. Now none in either
  stage. The game's own split wait at the work's end (`net_wait_game`)
  now looks at SPLIT_DONE before its first read too. Left: stage 3 lost
  4 NMIs in 15,000 frames to the IRQ waiting for a hit that did not come
  that frame (sprite 0 not hit at all), which the game's own wait at the
  work's end does as well, reading PPUSTATUS until the next hit.

  With the debug build's players, who don't die and get further into a
  stage (15,000 frames a stage, powered up): no frame split twice in any
  stage, none at line 230 or later; in stage 2, the split in line 198's
  hblank in 98.1% of frames, 20 frames at line 202 or later (worst 209);
  stage 4, all of them; stage 6, 97.4% and 29 (worst 226). What is left
  is the IRQ late by a line or more where lines full of $1000's sprites
  are not counted (dozens of small asteroids), which the original's
  status bar does too: an IRQ 8 lines sooner in
  those frames made it 98.4% in stage 2 at 0.8 points of frames standing
  still, and was left out. The game's own split, in the `_slow`
  build with the same play: 81.6% and 117 in stage 2, 86.8% and 80 in
  stage 6. Three sessions between two Mesens (stages 2, 4 and 6, 6,000
  frames each): one split a frame, all on line 198. The cost is stage
  2's: it stands still about as much as with the game's routines.
  With `net_play_wait` (the same 15,000 frames): stage 2, 99.8% in the
  hblank, none at line 202 or later, 8.58% of frames standing still
  (8.72% before it); stage 6, 99.2%, 3 (worst 205), 3.81% (3.82%).

  The sprites' bit 0 is left out of the tests' and the probes' sums of
  the game, which are the same at every tick as the `_slow` build's.

## Trying every stage

`build/lifeforce_net_debug.nes` (`make debug`, or any `make`) is the
netplay ROM with two things more (`NET_DEBUG`):

- **Select in the pause ends the stage**, as its end does after the boss:
  while the game is paused, player 1's Select ends the pause, each player
  still in the game gets a life, and the next stage loads
  (`net_debug_pause`).
- **The players can't die**: the death (`L7_C3E5`, from the background
  and from an enemy or a bullet) returns at once, as it does while a
  player blinks after a life lost. The ships go through the background's
  walls. In a session both consoles do it at the
same tick, from the tick's buttons; only player 1 (the host's console)
can pause. It says hello as version $81, so it joins only another debug
ROM, never the netplay ROM (nor `host/peer_player.py`).

From stage 6 it goes back to stage 4, as the game itself does unless the
last boss has been beaten: the ending is not reached by skipping. In Mesen
(2026-12-07, `PROBE_SKIP=500` in `probes/frame.lua`, on a build of it
for the probes): stages 1 to 6 in turn, then 4, each with its picture
right; and powered up through stage 3, the scripted players kept their
lives (29 each, 4,000 frames), where the netplay ROM's lost 11.

`make probe-roms` builds it for the probes too (`build/probe/net_debug.nes`,
no menu, an exchange's cycles burned): the scripted players then keep
their power-ups and get further into a stage. Its frame time is not the
netplay ROM's game: with no deaths the stage has more on it.

## Measuring

`probes/` has the tools, each run from here in Mesen with no window:

- `probes/run.sh one ROM OUT [STAGE] [FRAMES]`: `probes/frame.lua` on one
  ROM (its header lists the options: the split's writes by line and dot,
  the IRQ's time, the MMC3's counter, a byte of the PRG RAM by tick). Each NMI's cycles to the controller read, to the work's end and to
  the split, and a sum of the game's RAM at each tick (`nmi.csv`); with
  `PROBE_DUMP_FROM`/`PROBE_DUMP_TO` the RAM at each tick between
  (`probes/dumpdiff.py` finds where two builds' first part);
  `PROBE_POWER=1` the power-ups; `PROBE_PROFILE=1` each tick's work by
  instruction (`probes/profile.py` puts it by routine);
  `PROBE_CALLERS=ADDR` a routine's calls by caller; `PROBE_TRACE=1` the
  code run and the RAM used (`make trace`).
- `probes/run.sh stages`: the original and the stand-ins for the
  exchange, each stage (`probes/lags.py`'s table).
- `probes/run.sh passes`: the netplay ROM's routines against the game's,
  each stage (`make probe-roms`).
- `tools/mesen_pair.py build/lifeforce_net.nes probes/session.lua`: two
  Mesens in a session; `probes/pair.py` says what each did and whether
  they were alike at every tick. `SESSION_STAGE=N`, `SESSION_POWER=1`;
  `probes/pairs.sh` four at once (run that way, the computer is busy
  enough that the delay goes to 2, and each session is its own game:
  for one build against another, `probes/run.sh passes`).

## What has been learned

- **Buttons by the tick, not the frame.** To hold two builds to each
  other, the probe answers the controllers itself at `$4016`/`$4017`,
  latched at each tick's read (`CTRL_READ`): Mesen's `inputPolled` did
  not line up with the ticks, and buttons by the frame make every lag
  move them to another tick, so two builds play two games.
- **The stand-in's figures held.** The original with 2,549 cycles more at
  its read said stage 3 would stand still in 1.72% of frames; two Mesens
  in a session said 1.68%.
- **What a stall must still do.** In a lag the game's work, when it goes
  on, makes the split itself; a stall has no work, so it splits the
  status bar itself, and the stalled NMIs after it clear the split's
  bytes as a tick's NMI does, or the split waits on nothing.
- **What differs between two consoles by design**: the split's budget
  and bytes, the bank the last switch came from (a stalled NMI's switch
  for the sound), the sound engine's memory: out of the digest and the
  tests' comparisons.
- **py65 with sprite 0.** The simulated console's sprite 0 flag stands
  from the hit until the next vblank ends, as on a console, and its waits
  on it are skipped rather than stepped (some 100 frames a second of play
  for two, where stepping them gave 57). With the main loop still in
  both, it had the same RAM as Mesen at every tick's read for 2,500
  ticks.
- **The sprite pass's place.** Its next tile's place is the last one's
  and $C4, past place 0, starting where the last frame's began and $4C:
  always a multiple of 4. A test that put any byte there found the faster
  pass differ; the game never does.
- **Where the waits were.** A probe of the work's waits for sprite 0
  (`wait`, `polls` in `nmi.csv`) found most of stages 2 and 6's frames
  that stood still were the budget running out and the CPU waiting for
  the hit, in the original as here: no faster routine would have helped
  them, and moving the split to an IRQ did.
- **The MMC3's counter and 8x16 sprites.** With the picture's tiles from
  $1000 and 8x16 sprites from $0000, the counter counts a line only if it
  has sprites on it: an 8x16 sprite's empty slots are fetched from $1FF0.
  Swapping the CHR RAM's halves with the MMC3 and turning over each
  tile's bit 0 gives the usual arrangement with the same picture. Sprites
  that were from $1000 still count their lines twice, so the IRQ has to
  allow for coming early.
- **The NMI writes tiles.** Stage 3's NMIs write to the pattern table
  ($1700, $1900, animated tiles): the halves have to be in order for
  them, and swapped after, some 115 cycles a tick.
- **Moving work within the tick saves nothing.** The music's step made
  after the work in place of before it (2026-12-08, tried and dropped)
  stood still more, not less: stage 2 in 10.94% of frames, stage 3 3.52%
  (8.49%, 3.27% before). A tick still has the NMI's work, the exchange,
  the work and the music before the next vblank, in whatever order; the
  reckoning (some 1,200 cycles a tick, stage 1 and 6 to some 1.3%) had
  given the step to the frame's spare time, which only a step made in the
  main loop gets, with the next NMI let in during it: a bank switch it
  breaks into to begin again, the sound bank back after it, and the
  sounds the work starts meanwhile held until the step ends. Not built.
- **Reckon with the deadline.** A saving pays only where it comes out of
  the cycles before the work's end of a tick that runs late; check the
  model against a build before trusting its figures.
- **A one-console probe is not a session.** The status bar split twice
  in a session between two Mesens in 3% of stage 2's frames, and hardly
  ever with `probes/frame.lua`'s buttons; check the picture in a session
  too (`probes/session.lua` counts the splits a frame).
- **The exchange moves the game's own timing.** What the game times from
  its work's start (the split's budget) comes 22 lines later with the
  exchange before the work.
- **A split late enough meets the next NMI.** Whatever writes the PPU's
  registers for this frame must not be left to finish after the NMI has
  begun the next: break into it at each instruction in a test.
- **Code the trace never ran can still run.** A search of the ROM's bytes
  for each call the patches replace (`JSR SPLIT_IF_HIT_2` and the rest)
  finds those the converted source has as bytes.
- **The counter on hardware, and in Mesen.** The scripted players die
  often and keep to a stage's start, where few objects from $1000 come;
  the late IRQs showed only on hardware, deep in stages 2 and 6, and in
  Mesen once the debug build's players lived to get there. Measure the
  split where the game is busiest.
- **And so does the work, between screens.** The game over's CONTINUE
  screen was garbled in the first build of the split's IRQ: its font is
  loaded by the work (`L7_F094`) once play ends, and the halves, swapped
  for the last frame of play, put it in the other half. `L7_E8C3`, which
  turns the picture and the NMI off before every such load, now puts them
  in order (`tests/test_split.py`, which the first build fails: the
  simulated console's PPUDATA goes by the MMC3's CHR mode bit). The
  stages' and the title's loads go the same way. After CONTINUE, play's
  picture is the `_slow` build's but for a few pixels at the left of line
  199, where the IRQ's write to PPUMASK comes a few dots sooner.
- **Compare builds by the tick, and over the whole run.** The sound
  engine runs by the frame, so two builds whose lags differ have the
  music in other places and their ticks cost differently by a thousand
  cycles or so; a tick's cost is the profile's over a range of ticks
  (`PROBE_PROFILE_FROM`/`TO`, by tick), and a few tenths of a point in
  the table of frames that stood still is within that.
- **Reckon a routine's saving before writing it.** The map's look was
  reckoned at some 110 cycles a tick from its instructions and its calls
  (`PROBE_CALLERS`), and gave that: a fifth of a point. The sprite pass,
  a third of the work, gave four times as much.

## Not done

- **In a session**: A taking a life from the other player, and whose
  press the CONTINUE screen waits for (it waited for one in a session
  between two Mesens).
- **A dump on hardware**, read back from the web site's log page.
- **More of the frame**, in stages 1 and 3 above all, where the frames
  that stand still are the work's own length (some 1,300 cycles past the
  frame, as a rule). The work is spread thin there: no routine past the
  sprite pass is more than some 5% of it (PLAN.md, "Where a tick's work
  goes, again"). Reckoned, before halving:
  - the sprite pass's lists as code of their own in the empty banks, as
    R.C. Pro-Am II's cars' pictures are (`apps/rcproam2/tools/fast_gen.py`):
    some 60 cycles a tile in place of some 97, 450 a tick;
  - the players' bullets against an enemy (`$D225`) written out, eight
    copies with the stage's direction looked at once, as Contra's
    `net/collide.inc`: some 200 a tick; the ships' loop (`$D2C9`), 70;
  - the budget's sums around each object, now spent for nothing, 150 to
    250;
  - `$E3F2`'s shifts from tables, as `net/playfield.inc`'s: some 45.

  At most a few tenths of a point a stage, all together (the frames that
  stand still overrun by much more than that: reckoned by taking the
  cycles off every tick's work).
- **The $1000 table's pairs moved into the $0000 table's**, for an exact
  IRQ in every frame with no check of the tiles (2026-12-08, looked into,
  not built). Each stage's load writes the whole sprites' table ($0000-
  $0FFF), and play writes few tiles (stage 3's background, 16 bytes of
  stage 6's at $0C60), none of the pairs to move. By the sprite numbers
  the debug build's players met, 23 to 59 of the $0000 table's pairs are
  free in a stage, for the 6 to 29 to move; but the ROM's tables of
  sprites (`tools/chr_layout.py`), read for every number up to the
  highest met, can draw all but 1 to 9 of them: the numbers no run met
  may be unused or may be a rare object's, which would then draw from a
  pair moved over. Safe only with a second sprites' table: 16 KB of CHR
  RAM, the table built at each stage's load with the pairs moved, and
  the game's own switched back in by the MMC3 for a frame with a sprite
  number not met (not known to work on the MiSTer's or a flash
  cartridge's MMC3). Reckoned: stage 2 from 8.5% to some 6%, stage 3 3.3%
  to 2.5%. Stopped there.
- **The exchange after the work** (a possible item, after the hardware
  trial of the split's IRQ): each tick's exchange made once the last
  tick's work is done, and left out of a tick that runs late, as
  R.C. Pro-Am II's race (its README, "The race's exchange comes after its
  work"; `docs/MULTIPLAYER.md`, "What it costs a frame"). Reckoned from
  the probes' runs (each frame that stood still given its 2,549 cycles
  back, but after another late tick, which makes its exchange first):
  stage 1 from 2.2% to some 1.1%, stage 3 2.3% to 1.7%, stage 6 2.3% to
  1.4%, stage 2 6.0% to 5.2% (its frames that stand still come in runs).
  It needs a mark for a late tick (the split's IRQ could set it), a
  catch-up exchange at the read, PEER's WIDE (and play as now with a
  nesp32 that answers NO_OP), the IRQs let in during the exchange, and a
  new hello version.

  Reckoned again on 2026-12-08 (`build/xafter.py`, not kept: the build
  of 1ea8976, powered up), with the model put right: a tick gets the
  exchange's cycles back only if the tick before it ended early enough
  to make the exchange in its frame's spare time (2,849 cycles before the
  vblank); else it makes its own first, as now. The frames that stand
  still come in runs of heavy ticks, whose ticks before them are late
  too: stage 1 from 2.43% to some 1.86%, stage 2 8.38% to 8.15%, stage 3
  3.27% to 3.04%, stage 4 no change, stage 5 0.67% to 0.44%, stage 6
  3.09% to 2.59%, before halving. The first reckoning gave each frame
  that stood still its cycles back whatever came before it. Not worth the
  work for that.
- **An iNES header** for a cartridge or an emulator that takes no NES 2.0
  (Contra's `make ines`).
- **`make bench`** (Jackal's `tools/bench.py`): the probes do its work in
  Mesen so far.
- **The end of the game** is not traced (`make trace`), and stages are
  traced only from their starts.
