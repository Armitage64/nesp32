# R.C. Pro-Am II for two consoles: the plan

What was found out about R.C. Pro-Am II (Rare, 1992) before any work on
its netplay ROM, the plan for that work, and where it stands. **Start a
new session from "Next session", below** (last brought up to date
2026-12-04). Steps 1 to 4 of "The work" are
done (2026-11-30): the build, the simulated console, the MMC5 cartridge,
and the session with its menu, which two consoles have played races in on
hardware. The measurements in "The ROM" to "Memory" were made in Mesen on
the original ROM before any of it, unless they say otherwise.

The short of it: the delay a session adds should not spoil the racing; the
frame time is where the work is; and the game moves from AxROM to an MMC5,
which every cartridge tried so far does well enough, for the PRG RAM.

## The ROM

| | |
|---|---|
| File | 262,160 bytes, iNES header `4E 45 53 1A 10 00 70 00 …` |
| Board | AxROM (mapper 7): 256 KB of PRG ROM in eight banks of 32 KB, 8 KB of CHR RAM, no PRG RAM |
| PRG CRC32 | `9EDD2159` (the whole file: `03DB5562`) |
| File SHA-512 | `d032c13d7162312033a76eb2015c1101ec3ba713976ae16d72cc611c40ca10c43c5032ba7584047539a907ec727d0dfe1db884a5d69e23d506c306aa55eed379` |

The game is not in the repository; `baserom.nes` is the player's own copy,
as for every port.

## The game, as far as it has been read

There is no disassembly. What is below was read off the ROM with py65's
disassembler and watched in Mesen.

- **Banks.** AxROM has no fixed bank: all 32 KB switch at once, by a write
  of the bank's number to a table of the numbers at `$FFC2` (`STA $FFC2,X`,
  which avoids a bus conflict). Every bank has the same stub at `$FF80`:
  the reset (`$FF80`), the NMI (`$FF89`) and a call into another bank,
  `$FFA7` (X the bank, Y an index into a table of addresses at `$8000` of
  that bank; it puts bank 0 back after). The NMI always comes back to
  bank 0. Bit 4 of the same write picks the nametable (AxROM's one
  screen).
- **The NMI** goes by a mode in `$0755` (`$8010`, a table at `$8024`).
  The race's is mode 0, `$8067` to `$849C`, and all of the race runs in it,
  as all of Contra's does in its own. In order: VRAM updates, sprite DMA,
  nametable B for the status bar (`$83D2`, `STA $FFD2` of `$10`), the
  controllers (`JSR $CF20` at `$83E8`), a wait for the sprite-0 hit at
  the status bar's foot (`$83F5`, some 300 cycles idle), nametable A for
  the playfield (`$840C`), then the game (`$B6F8`, the four cars at
  `$B492`, the sprites at bank 5 `$A40E`, the sound at bank 2 `$8036`).
  The main loop meanwhile only waits, at `$B6F0`, for `$044B` = 1, the
  end of the race.
- **The controllers.** `$CF20` reads all four (a Four Score's too):
  buttons held in `$06E5`-`$06E8`, newly pressed in `$06E9`-`$06EC`.
  `$CED5` looks for a Four Score's signature and sets `$076C`. It is
  called from each NMI mode: return addresses `$8052`, `$8E95`, `$D363`,
  `$D383`, `$D3A0`, `$D414`, `$D46F` and bank 4's `$D5EA`. The race reads
  them once a frame and uses them in the same frame. B is the gas.
- **Steering** turns the car a step of heading every 4 frames while Left
  or Right is held, the first step 3 frames after the press. A steering
  value moves every frame from the press.
- **Two players.** Player 2 joins by holding Start on the initials screen
  (bank 6 `$8ED1`, a state in `$90`-`$93` for each player); a new Start
  press there confirms the initials. The race is one screen for all the
  cars: two players and two cars of the computer's.
- **Races** are `$0750`, 0 to 39; the game stops at `$28`, and checks
  `$1B` at `$88FD`. Poking it during the initials screen (frame 600 of
  `probes/common.lua`'s buttons) starts that race.
- **The scroll** builds a new column of tiles (`$8185`, 30 tiles, some
  1,500 cycles), a new row (`$80AF`, some 1,000) and their attributes
  (`$82E0`, `$8647`) when it crosses 8 or 16 pixels. They are in bank 1,
  3 or 6 by the track's theme (`$D305`, by `$FD`), into `$044E`-`$048E`,
  which the next NMI sends to the PPU.
- **Track objects** (posts, flags): `$E17A` finds those near the car in a
  grid and `$E229` places each, drawn through `$FFA7` in bank 5.
- **No drum samples.** `$4015` is only ever written `$0F`; `$4011` is
  written directly. No DMC fetch can spoil a controller read
  (`docs/PHANTOM-RIGHT.md`).
- **The reset** clears pages 0 and 2 to 6 (`$CE6B`) and 7 (`$CE83`), not
  page 1. It keeps a warm boot by "SIMON" at `$01D4`-`$01D8` (Mesen's one
  uninitialised read, `$01D4`, is that check).
- **The frame count** `$043C` goes up in the NMI.

## The delay

The game adds no delay of its own: the pads are read in the NMI and used
by that frame's work, so the exchange can go in the same NMI and a session
costs only its input delay. SMBX's figures (`docs/MULTIPLAYER.md`, and the
SMBX evaluation) put that at about 1.35 frames more from press to game on
one network (delay 1), and some 3.3 more at 40 ms. Steering moves in steps
of 4 frames, so one network's delay is less than a step; a continent's
(3 ticks) is most of one, a constant lag that steering corrects for as
RCR's fighting did. A stall stops the picture a frame or two, which in a
racing game will be seen more than in a brawler. Only playing on two
consoles across the Internet will say how much.

## The frame time

The race's NMI, profiled in Mesen (`probes/run.sh profile`), two players
and two computer cars, about 2,400 frames a race:

| Race | NMI, mean | Over a frame already | Over with +2,500 | With +3,100 |
|---|---|---|---|---|
| 1 | 23,654 | 2 | 3.4 in 100 | 6.8 in 100 |
| 16 | 23,657 | 0 | 3.8 in 100 | 7.7 in 100 |
| 32 | 24,090 | 13 | 7.0 in 100 | 11.2 in 100 |

(A frame is 29,780 cycles. 2,500 is about what the exchange costs at
`NET_RATE` 14, 3,100 at the link's own rate.)

Where it goes, race 1, cycles a frame: the four cars 8,330 (some 25
routines of 100-600 each); the sprite pass 5,000 (its drawing, bank 5
`$C28E`, is already unrolled, some 45 cycles a sprite); the NMI's own
2,100 (VRAM, sprite DMA, the sprite-0 wait); the scroll 1,520 on average
but up to 5,850; the sound 1,370; the controllers 680; the `$FFA7` stub's
own 550 (13 calls a frame).

The frames that would overrun are the scroll's: 3,900 cycles of it in
them on average, against 1,520 in all, as the screen crosses a column and
a row in one frame going diagonally. On race 32 the track objects
(`$E17A`) are the other part: 2,040 in those frames, against 540 on race 1.

What could give cycles back, with each estimate halved (estimates of
savings have come out high by as much as half), modelled frame by frame
on the profiles, at +2,500:

| Change | Halved | Race 1 | Race 16 | Race 32 |
|---|---|---|---|---|
| none | | 3.4 | 3.8 | 7.0 |
| A. the session's read for `$CF20`'s four, in the sprite-0 wait's idle time (or the MMC5's scanline IRQ for the split) | ~400 a frame | 2.3 | 2.2 | 4.9 |
| B. a quicker bank switch at the busiest calls | ~130 | 1.9 | 2.0 | 4.5 |
| C. the scroll's builders, tighter loops | 15% of them | 0.4 | 0.7 | 2.9 |
| D, E. the cars, the sprite pass | 5% each | 0.1 | 0.1 | 1.5 |
| G. the track objects | 15% | 0.1 | 0.0 | 0.8 |

Each row includes the ones above it. Bubble Bobble ships at 0.2 in 100
overall (5 on its round 66), TMNT II's level 7 at 3. With the MMC5's PRG
RAM, routines can run from RAM, as Contra's and Bubble Bobble's faster
ones do. Building the scroll's row a frame later when a column is built
in the same frame would take more off the worst frames, but could show a
row late on screen: try it in Mesen before trusting it.

**Measured in a session (2026-12-01), `make bench`** (`tools/bench.py`:
each race poked in, 1,500 frames of `probes/common.lua`'s driving from 240
frames after the race's NMI begins, the original on one console against a
session on two, simulation): over the 40 races the original drops 0.4
frames in 100 and the session 19.5, so the race runs at 80.6% of its
speed. Worst: race 20 (37.8 dropped), 38 (32.6), 35 (31.3), 3 (29.1);
races 9, 18, 27 and 34, which keep `$0443` at 1 and have no split, under
1. The table above, from the Mesen profiles at +2,500, said 3 to 7: the
exchange costs more than that. In race 1 the race's NMI is 23,600 cycles
in the original and 26,480 in a session; one exchange, from
`net_exchange_once` to the race's work, is some 3,285:

| Part | Cycles |
|---|---|
| the reply on the wire, and the wait for it (`nesp_fast_rx_bytes`) | 827 |
| the request on the wire (`nesp_fast_tx_byte`) | 782 |
| the short frame and its CRC (`nesp_short`, `_sum`, `_new`) | 610 |
| the session's own (`net_exchange`, `net_exchange_nmi`, `net_ready_now`, `net_store`, ...) | ~480 |
| this console's controller, read twice alike (`net_read_port`, `net_read_pad`) | 386 |
| the split's IRQ, let in after the exchange though the NMI split already (`net_irq`) | 107 |
| into bank 8 (`net_far_call`) | 69 |

At 14 cycles a bit (both consoles in the simulation switch to it at once).
Half of it is the console's own work, which can go before the split, into
the sprite-0 wait (some 600 cycles idle there), or go altogether. In
order, each measured with `make bench`:

1. the request's half (the controller's read, the request's bytes and
   their CRC) in the sprite-0 wait: up to 600 to 800. Done (`2003efa`,
   after 2 and 3): 16.1 to 13.8. It runs past the sprite-0 line in some
   60% of race 1's NMIs, and then the split's IRQ makes the split, as in
   a frame with no NMI: to be watched on hardware at the status bar's
   foot. With 1 to 3, all 40 races: 14.2 dropped in 100 against 19.5
   (worst race 20, 32.5; race 25, 25.0);
2. the split's IRQ re-armed for the picture's foot when the NMI has made
   the split: 107. Done (`e1a1905`): races 1 to 10, 19.3 dropped in 100
   to 18.8;
3. one read of the controller, if the game's DMC never plays a sample:
   170. It never starts the DMC. Done (`3be1d22`): 18.8 to 16.1;
4. the exchange where no bank switch is needed: 69;
5. the session's own work tightened: 100 to 200;

then the table's C and G. A full-duplex exchange, both wires at once, is
in `docs/TODO.md`, for all the games that use short frames.

On hardware (2026-12-02, two nesp32s) the race still felt slow, worse in
places, with 1 to 3 in. The cuts left would come to some 900 to 1,200
cycles, and the full-duplex link to some 500: not enough. So the
exchange moved instead, out of the frames that run long (README, "The
race's exchange comes after its work"), with PEER's WIDE in the
firmware. First a prototype in the simulation; on hardware since
(below). `make bench`, the
same frames:

| | Delay 2 (the session's own) | Delay 3 (held: `--delay 3`) |
|---|---|---|
| races 1 to 10, before (`c322570`) | 13.8 | 13.7 |
| races 1 to 10, the exchange after the work | 9.8 | 5.6 |
| all 40, before | 14.2 | |
| all 40, the exchange after the work | 9.7 | 5.2 |

Worst at delay 2: race 20 (32.9), 3 (22.8), 29 (21.6); at 3: race 20
(17.8), 3 (14.0), 35 (10.2).

At delay 2 a frame whose reply is not waited for needs the tick it would
have brought at the next decision, and the exchange made there for it
often makes that frame late too. At 3 there is a tick to spare. What is
left: the frames whose work alone ends past line 220 or so, where the
music still has to come before the vblank. Some of that is the session's
too: in race 1 the split comes some 4.5 lines later than the original's,
and `net_far_call` costs some 30 cycles a call more than the original's
stub, 13 calls a frame. (The session's race also draws more sprites than
the original's in the same frames: a different race, not the netplay's
cost.)

Before hardware: the firmware with WIDE on both nesp32s (without it the
ROM asks, gets NO_OP, and makes every exchange at the work's end, never
leaving one out).

**On hardware (2026-12-02, WIDE on both nesp32s, a real NES and an N8
replica on each; later Mesen as player 2):** the race played slightly
better than before but still needs work. What was tried after, and what
it came to:

| What | Where | Result |
|---|---|---|
| The delay held at 3 (`make delay3`, `4de506a`) | simulation: race 1, 6.4 frames without a tick in 100 to 4.7; hardware | Rejected on hardware: the input delay plainly worse, the frame rate felt little better. Taken out (`e1c4c28`) |
| `NET_IRQ_MARK` at 200, 216, 224 against 208 | simulation, race 1 only: 13.0, 13.4, 17.8 against 9.6 | Kept at 208. One race is too noisy to rank them by (the numbers do not even rise with the line); races 1 to 10 would have to say |
| The catch-up exchange after the split (`net_catch`, `3a4170a`): a fix, not a cut | simulation, races 1 to 10: 10.2 dropped in 100 against 9.6 | Kept: before it the split came some 20 lines late in 6% of race 1's frames, the status bar seen flashing on hardware |

Where the race stands: races 1 to 10, 10.2 frames dropped in 100 at the
session's own delay of 2, against 13.8 before the exchange moved and 0.4
for the original (simulation). The worst races are still 20 and 3. What
could still come off is the list above, items 4 and 5 and the table's C
and G, some 900 to 1,200 cycles a frame, and the full-duplex link
(`docs/TODO.md`), some 500; the frames that still drop are mostly those
whose work alone ends past line 220, so most of that would have to come
out of the game's own work, not the session's.

**The game's own work made quicker (2026-12-03)**, README.md, "The
game's work made quicker": the cars' pictures written from code (bank 2's
`$8036` copy and the NMI's 128 writes), the race's 14 far calls a frame
straight to their routines, and the scroll's row and column unrolled.
`make bench`, all 40 races: 11.1 dropped in 100 to 1.4 (simulation); race
20 32.9 to 11.2, the worst left. Not yet on hardware. The track objects
(`$E17A`, bank 5's `$C10A`) are where race 20's long frames are now; the
rest of the game's work is spread thin.

## The cartridge: MMC5

AxROM has no PRG RAM. The session's state would fit in the 2 KB (below),
but the faster routines want RAM to run from, as Contra's and Bubble
Bobble's do, and an MMC5 also gives the split a scanline IRQ, which keeps
the status bar right in a stall. AxROM stays the fallback. An MMC3 cannot
take the game: its last 8 KB is fixed, and it has no one-screen
mirroring, which the status bar's split needs (the playfield scrolls both
ways inside one screen). Of the mappers the original EverDrive N8 lists
(nesdev wiki, OS v1.26), MMC1 (SNROM) and MMC5 do all the game needs;
MMC1's five-write switches would cost some 750 cycles a frame at the
game's 30 switches. So MMC5.

`tools/mmc5test` checked an MMC5 on the cartridges (its README). On the
MiSTer everything passed. On the EverDrive N8 replica (with firmware that
supports MMC5, by its owner's account), everything but two modes:

- **32 KB PRG mode (mode 0) stops it.** 16 KB mode (mode 1) works: a
  32 KB bank is `$5115` = bank x 4 | `$80`, then `$5117` = bank x 4 + 2.
  The second write swaps `$C000`-`$FFFF` under the stub, which is the same
  in every bank, as it is on AxROM; the check does exactly that.
- **8 KB CHR mode (mode 0) fails.** 4 KB mode (mode 1) works: `$5123` = 0,
  `$5127` = 1 for the 8 KB of CHR RAM.
- **The header** has to be the N8's: 512 KB, `20 00 52 08 00 00 B0 0D`
  (battery, PRG NVRAM). A 256 KB NES 2.0 header gives a gray screen, as
  does a reset that goes straight to PRG mode 0. Set the MMC5 up as
  `tools/mmc5test` does: PCM and its IRQ off (`$5010`, `$5015`), PRG mode
  3 with `$5117` = `$FF`, then the modes the game needs. The battery means
  the N8 keeps the PRG RAM on its card: a session clears its own.
- **The split** is `$5105`: `$55` (all from CIRAM's second page) for the
  status bar, `$00` for the playfield. The scanline IRQ (`$5203`, `$5204`)
  switching it mid-frame passed on both.
- **8x16 sprites.** The game writes `$B8` to `$2000` at `$8E9A` (8x16
  sprites, the upgrades' shop, mode 2). With 8x16 sprites the MMC5 fetches
  the background by its second set of CHR registers (`$5128`-`$512B`),
  one 4 KB bank for both pattern tables, whatever `$2000` says; and
  `$2007` goes by whichever set was written last. The shop's background
  is at `$0000` above its split and at `$1000` below (`$20`, then `$38`
  at `$9FB0`), so `$512B` has to follow: 0 from the shop's NMI to the
  split, 1 after, with `$5127` written after each so that `$2007` goes by
  the first set (`net_shop_draw`, `net_shop_tail`, `0372aa4`). With
  `$512B` always 1, as first set up, the upper half showed the lower's
  tiles: player 1's picture was player 3's (hardware and Mesen,
  2026-12-02). The simulated console keeps no CHR banks, so it never
  showed this; Mesen does.

What it gives: 8 KB of PRG RAM at `$6000` (and the 1 KB of ExRAM), a
256 KB more of PRG ROM for the netplay's code, a scanline IRQ, and an 8x8
multiplier. Not yet tried: a PowerPak or an EverDrive N8 Pro, and the
N8 replica on a real NES against the MiSTer (they differ electrically).

## Memory

With the MMC5, the session's memory is the PRG RAM, as in Rescue Rangers.
What the 2 KB looks like matters still for the zero page and the stack,
and is what `probes/run.sh ram` measures (title, initials, a race for two,
the shop, two more races; screens not reached, such as the high scores,
a game over or the season's end, may use more):

- **Never read after the reset: 503 bytes.** `$0100`-`$0124` (page 1,
  which the reset does not clear) and `$01D3`-`$01DE` (the warm-boot mark
  and 6 bytes nothing touches) are not written either. Others are written
  and never read in that run: zero page `$D6`-`$FA` (37), `$0408`-`$0423`,
  `$0636`-`$0659`, `$065E`-`$0679`, `$0728`-`$0743`, `$0777`-`$078C`,
  `$07AB`-`$07EF` (69), and smaller pieces. Those are most likely for the
  screens not reached. Zero page also has `$89`, `$9A`, `$9B`, `$AC`,
  `$AD`, `$FE`, `$FF` never read: the link's serial routines need 6 bytes
  of zero page.
- **Dead at every exchange point** (the next access after it is a write):
  650 bytes, among them zero page `$83`-`$8F`, `$98`-`$A9`, `$D6`-`$FA`,
  and the scroll's buffers `$044E`-`$048E`.
- **The stack** is `$01E0`-`$01FF`, and the game uses all of it once. The
  byte below, `$01DF`, is a table's that the game reads (track objects,
  `$01BD`,Y). At the exchange points the stack pointer is never below
  `$ED`: 13 bytes for the session's calls. Give the session a stack of its
  own, or keep it within that.
- **Mesen gotcha:** its read callbacks count the dummy read of an indexed
  store (`STA abs,X` and the like), which made the reset's clear look like
  a read of every byte. `probes/ram.lua` leaves them out by the opcode.

## The work, in order

1. **The build.** `apps/rcproam2` after Rescue Rangers: `tools/trace.py`,
   `tools/convert.py` and `tools/game.map` to make ca65 source from
   `baserom.nes` that rebuilds it byte for byte (`make verify` against the
   SHA-512 above), for eight 32 KB banks with no fixed one and the stub at
   `$FF80` in each. Patches under `.ifdef NETPLAY`, each the length of
   what it replaces.
2. **The simulated console.** `tests/console.py` on py65 with AxROM, then
   the MMC5 the netplay ROM uses (PRG modes 1 and 3, CHR mode 1, `$5105`,
   PRG RAM, the scanline IRQ), a sprite-0 hit for the wait at `$83F5`, and
   controller 2. The two-console tests (`tests/netplay.py`) as the other
   ports have them.
3. **The cartridge** (`net/cart.inc`): the game's eight banks as the
   MMC5's first 256 KB, the netplay's after; the stub's switch as the two
   writes; CHR mode 1; the split by `$5105`, and by the scanline IRQ, so
   that the status bar stays right in a stall, when the game's NMI does
   not run; the N8's set-up order and header. With no session it must play
   the same game as the original, tick for tick (a `test_cart.py`), where
   the game goes by its ticks ("Where it stands").
4. **The session.** The exchange after the split in the race (`$840F`)
   and after `$CF20` in the other NMI modes; player 3's and 4's buttons
   left 0 and `$076C` kept to no Four Score; the sound in every NMI (tick,
   stall or lag); the RAM cleared at a session's start, the warm-boot mark
   too, so both consoles start alike; the digest (leave out the sound's
   memory, the scroll's buffers and the scratch above); the dump when they
   differ; the menu ("The menu", above): the title's Start to HOST, JOIN
   or LOCAL GAME, and a session's start at the initials screen.
5. **The frame time.** `make bench` over all 40 races (the race poked at
   `$0750`), then A, C and G above first, B, D and E after, with
   `NET_RATE` 14 tried.
6. **Hardware.** Two consoles, two nesp32s, the N8 replica and the MiSTer.
   Then what every new game needs listed (the nes-netplay-port skill's
   "Shipping a change").

## Where it stands

Steps 1 to 3, in the simulation and in Mesen. On hardware (2026-11-30),
the netplay ROM with no session (`build/rcproam2_net.nes`) played a race
on the MiSTer and on a real NES with the EverDrive N8 replica.

- **The build.** `make verify` rebuilds the original byte for byte from
  `baserom.nes`. `tools/trace.py` drives the game through the title, the
  initials, races poked in and the screens after them, with buttons at
  random and with `probes/common.lua`'s driving, which finishes races (a
  race of random driving never ends): 19,263 instructions seen, some
  48 KB of the 256 KB found to be code.
- **The simulated console** (`tests/console.py`): AxROM and the MMC5,
  the sprite-0 hit, and the race's NMI turned off while it runs, so that a
  frame that runs long is a lag. Race 1 for two is some 22,000 to 25,000
  cycles busy a frame there, near Mesen's 23,654.
- **The cartridge.** Every write the game makes to ROM space is in the
  stub each bank ends with, or one of four in bank 0 that pick the screen
  (`$83D2`, `$840C`, `$CDF8`, `$CE18`). So the netplay ROM changes those
  four to `$5105` writes and puts the MMC5's stub in each bank
  (`net/cart.inc`), at the original's addresses; nothing else of the game
  moves. A bank switch is a call to a routine in the stub, `$5117` first
  (the stub's half) then `$5115`, which keeps the carry, as the
  original's single write does. The reset is in bank 15, the last, which
  the MMC5 has at `$E000` at power-on, in the N8's order. In Mesen the
  title and a race show right, the status bar's split too.
- **Not done in step 3:** the split by the MMC5's scanline IRQ. It is
  only needed once a stall leaves the race's NMI out, so it comes with the
  session.

What `tests/test_cart.py` found, which the session has to answer: not
all of the game goes by its frames.

- **Delays counted in CPU time.** Rare's screens before the title wait in
  a busy loop (bank 2 `$EE60`), and between some screens the main code
  waits in two more (`$8E9E`, which also ends at any button newly
  pressed, and `$8EC1`). They last longer on a slower board, or with a
  session's exchanges in the NMI, and a stall would make them longer on
  one console than on the other.
- **Loads.** Outside the race the game's work is in the main code, a frame
  at a time, and its NMI (mode 1 and others) only shows, plays the sound
  and reads the controllers. While a screen loads, the main code is busy
  for many frames, and those NMIs read the controllers for nothing. How
  many there are depends on the board.
- **The random numbers** (`$F636`) add in `FRAME_COUNT` (`$043C`), which
  every NMI counts, loads and delays included. So the MMC5 ROM with no
  session gets other random numbers after a load than the original, as a
  slower console would: the same game, not the same race. The tests hold
  the two ROMs alike from the title to the first load, and through a race
  from the same RAM, tick for tick.

So in a session: a tick is an NMI that finds the main code waiting for it
(`$89EC`, `RACE_WAIT`, the title's `$89B5`, and the like; the race is all
NMI, with the main code at `RACE_WAIT`); an NMI in a load or a delay makes
no exchange and does not read the controllers, so the game sees no
buttons change there; `FRAME_COUNT` counts ticks; and the three delays
count ticks too. The session starts at the initials screen, after Rare's
screens.

**Done (2026-11-30), the first part of step 4:** `net/ticks.inc` does all
of that, while `net_session` is set (with none, every NMI is a tick, as on
AxROM). The NMI's first instruction (`$8010`) decides whether the NMI is a
tick, from where the main code was (on the stack) against a table of the
game's waits; `READ_PADS` reads the controllers only in a tick, and
outside one leaves them held with nothing newly pressed; each of the eight
`inc FRAME_COUNT` counts only in a tick; the delays at `$8E9E`, `$8EC1`
(3 ticks for each 2 units) and bank 4's `$EA30` (12 ticks a unit, after
mode 5's screen) count ticks. `tests/test_ticks.py`: two consoles, one with
NMIs up to 4,000 cycles longer at random (it takes some 250 frames more
in 6,000 ticks), play the same game at every tick through a race, its
results, mode 5's screen and the next race; and through race 40, the
season's end (modes 8 and 7) and back to the title.

The table of waits came from where the main code was at every NMI over
the trace's games: `$89EC`, `RACE_WAIT`, the title's `$89B5` and `$89CA`,
bank 2 `$E68E` after a race, bank 4 `$841A` (mode 5), `$88DD` (mode 7),
and the netplay's own. A wait not in it would leave its screen with no
ticks, so no buttons, in a session. Screens the trace never reached (a
game over, the high scores, if they have their own) are to be checked.

**Done (2026-11-30), the session but for the menu:** `net/session.inc`
and the hooks in `net/ticks.inc`, as README.md's "The session" has them,
with the dump to the nesp32's flash when the digests differ. In the
simulation only, the tests starting it as the menu will. Learned on the
way: a stall in the race must leave out the tile queue (`F17D`, `91FF`)
and its flags, not only the race's work; the race's NMI comes while the
track is drawn, so the race's NMIs check the waits as every other; and a
lag must not clear what was newly pressed. Left of step 4: the menu.

**Done (2026-11-30), the menu:** Rescue Rangers', with its own font
loaded into the CHR RAM (README.md, "The menu"), tried in Mesen (drawn,
LOCAL GAME to a race) and in the simulation (HOST and JOIN, by code and
by address, to one game). In a session player 2 is in the race as the
initials screen comes up (its Start held for 8 ticks, on both consoles),
so that player 1 cannot start without it. Step 4 is done but for a
session on hardware.

## Next session

**Start here (2026-12-06, branch `rcproam2`, pushed; the first release's
pull request opened: `dist/rcproam2_net.bps`, the web site's card, every
list of the games).** Where the race stands, what is next, and how to go about it.
The dated entries below have the details (each says its date); README.md
has the tools ("Measuring the frame time"), the lessons ("What has been
learned") and the full "To do".

Where it stands. In play (Mesen against a real NES, `make measure`): a
frame dropped now and then (1 in 2,675 in a race), the stalls most of
what is lost (the network); the black bar at the top steady in play (the
user saw no jitter; a pixel now and then while paused). In the
simulation (`make bench`, 40 races): 0.6 frames dropped in 100, the
original 0.4. The user: "playable at this speed". The figures from Mesen
are with the line at 21 cycles a bit, not 14: Mesen's bridge could not
keep a session's own rate until #118 (below).

Done on 2026-12-03 to 05, each in its entry below or in README.md:

- The tools: `make profile` (`--each`, `--sprites N`), `make measure`
  (Mesen in play: each NMI's cycles, drops, stalls, catch-ups, its start
  line, the black rows at the top, the split's line, dot and maker, the
  IRQs, the picture's turning on, and pictures of the odd frames),
  `tools/same_race.py`, `tools/desync_hunt.py`, `tools/split_lines.py`,
  `tools/picture_on.py`.
- The cars' and the objects' sprites as code (`d84b400`); the digest in
  33 parts (`7d5cd81`); the catch-up's request made in its wait
  (`1b71114`).
- A desync after a long network outage at a delay of 5: the ring of the
  other's buttons keeps one place back (`6c8c593`, with a test); the nine
  other netplay games fixed the same on branch `ring-keep-one-back`
  (agent2).
- The black bar at the top: the digest's part with IRQs let in
  (`cf8a919`); the NMI's split where the IRQ's comes (`21d7769`); the
  IRQ let in through the sprite-0 wait (`a40e2dc`) and the request reached
  without FAR_CALL (`8bf1fe0`, `net_far_early`). 4,329 of 4,360 splits at
  the IRQ's line and dot; the rest paused (README.md, "To do").
- Tried and dropped: a stall in place of the catch-up; a row and a column
  built in different ticks (F).
- The initials screen's first seconds: Mesen's bridge, not the game
  (#118, merged into this branch; below and README.md, "What has been
  learned").
- The shop's jumps: its picture turned on past the pre-render line's
  copy of the vertical scroll; now the place whole by `$2006`
  (`NET_SHOP_V`), fixed on a real NES (below and README.md, the shop).
  `probes/shop.lua`, `tools/shop_frames.py`.
- The colours a frame late at the scroll's edges: only the row or column
  of attributes that changed, in the NMI after (below and README.md, "The
  colours at the scroll's edges"). On a real NES and in Mesen
  (2026-12-06) the flashes much fewer; then the cars' pictures not
  written again when the tiles have them (with the cycles spent after the
  picture is on, as a first try broke the status bar), the top and foot
  steady on a real NES. The bar at the right edge left is the original's
  own seam (README.md, the colours). `probes/attrs.lua`, `probes/chr.lua`,
  `probes/split.lua`.

The cuts A to H ("The frame time", below): A and C done (the sprites); B,
D, E not done (small); F dropped; G as far as it goes; H (the full-duplex
link) is the firmware's, for every game.

Next, in order (README.md, "To do", has each with what to try first):

1. ~~**`make measure` again at 14**~~ done 2026-12-06 (below).
2. ~~**The network**~~ dropped 2026-12-06: the user moved the router's
   channel, which did not help for long, the networks around changing
   theirs with their traffic. The stalls stay what is lost in play.
3. **The split while paused**, if worth it: 30 light NMIs in a race whose
   status bar's screen was gone at the top (`$0443`'s path, perhaps).
4. README.md's "To do", the rest: the game over (a desync seen once), the
   season's end in a session, screens the trace never reached, then the
   patch for players (step 6) and the pull request (`CHANGELOG.md`).

How to: build with `make PYTHON=<the venv's python>` (the worktree has no
`.venv` of its own: `/Users/armitage/git/nesp32/.venv/bin/python`); after
each build `make measure` again (the script carries the ROM's addresses),
and give the user both `build/rcproam2_net.nes` (both consoles, the
EverDrive too) and `build/rcproam2_measure.lua` (one Script Window, beside
`nesp32.lua`). Its files are in Mesen's `LuaScriptData/rcproam2_measure/`;
the bridge's log in `LuaScriptData/nesp32/bridge.log`. Before a pull
request: `make test` (28 tests), and `tools/same_race.py` against the
build before for any change to the race's work.

**The game over, and the reads past the map (2026-12-06).** Near a
track's edge a map byte of `$FF` makes the row and column builders read
a chunk `$7F80` past the table: for the table at `$A02C`, `$1FAC`, whose
last 44 bytes are the PPU's registers, read in the main code while the
picture is drawn (`$2007` moves the PPU's address, `$2002` clears the
vblank's flag), the tiles going into the digest. The simulation with
the bench's driving found it in races 9 to 23; Mesen with the probes'
driving never (`probes/ppuread.lua`, `probes/chunks.lua`). The netplay
ROM now reads such a chunk from the RAM below (`and #$07` on its page,
some 10 cycles a chunk): 0 such reads in the 40 races after, `make
test` 28 passed. Then the user played a whole game, Mesen against a real
NES at line 14: three races, both players out, the game over and the
high scores, in step (58 digests alike, no dump), and the title, where
the session ended as the console stopped asking. The 11-30 desync not
seen again.

**`make measure` at line 14 (2026-12-06).** Mesen against a real NES,
`e23a8a1`, the bridge at line 14 (its log), race 1 twice: 0 frames
dropped in 2,507 and in 2,761 race frames (at 21: 1 in 2,675); 79 and 68
stalls (3.2 and 2.5 in 100; the delay 4 to 5 in the first, 2 to 3 in
the second, the network needing 3 to 5 frames now and then); 0 and 1
catch-ups. The split at line 8 in every race frame but 2 (the race's
first at 12); the picture on by dot 91 of the pre-render line at the
latest; NMIs 23,850 cycles on average, 29,323 at most (457 short of the
frame). The frames with fewer than 9 black rows at the top are cars'
sprites over the status bar, the original's own. What is left in play
is the network.

**The right edge's column, and the cars' pictures (2026-12-06).** The
user tried the build above on a real NES and in Mesen: the colours'
flashes much fewer, the top's gone, but a column at the right edge still
flashed now and then, a blue bar for a frame; play as good, nothing new
wrong. `probes/attrs.lua`, now with where each NMI reaches `$83B2` and
which colours were due (and `LATE_SHOTS=1`, a screenshot of each frame
late): every late frame left was one with a row and a column of tiles
and both colours due, the column's held back. From `$83B2` to the
picture on, each case costs the same to 3 dots; what varies is the
arrival, 1,860 to 2,900 dots into the vblank, most of it the car's
picture (some 740 cycles, every NMI). Sending both colours in those
frames would have passed dot 280 in most. So the NMI now skips a car's
picture its tiles already have (`net_car_in`, 83% of the race's NMIs),
forgotten at the reset, a race's start and end and after an NMI whose
six bytes (`$06EE`) went to the cars' tiles, which a probe of every PPU
write below `$0200` found once (the second race's first NMI); and with
both tiles due, the column's colours go too when the picture was
skipped. `net_f17d` returns for `$F17D` with both tiles due (writing
`$A4`, which `test_the_same_race` caught it leaving). For the room,
`NET_PAGE_MAP` moved to `$6E00` and NETFAST starts at `$7300` (3,328
bytes, 110 free); `net_race_wait`, `net_race_over` and `net_f17d` are in
it now. In Mesen, 8 races, no session: 16 frames late in all (0 to 6 a
race; 85 before), the picture on by dot 112 (124 before; the original
142). `test_the_same_race`: 3 ticks late of 2,817 (10 before). Two Mesens in a session,
race 1: 1 late of some 3,200 a side, dot 49, no desync. `make bench`:
0.5 dropped in 100 as before (race 20 3.5, was 4.3). `make test` 28
passed. On a real NES that build broke the status bar (its lines
flashing, the playfield's top in them, a blue bar in the countdown, once
one at the foot): the lighter NMI reached the sprite-0 wait before the
pre-render line cleared the last hit, and split in the vblank (Mesen's
screenshots showed it too; I had read only the probes' numbers). Fixed
by spending the skipped cycles after `$2001` (`NET_CAR_CYCLES`); a wait
for the hit to clear failed `test_the_status_bar_holds_in_frames_with_no_nmi`
(a long NMI past the hit waited a frame). After: split at line 8 or 9 in
all but 1 frame of race 1 (6 with no skip), status bars as the
original's in every screenshot of 8 races, colours late in 20 frames of
the 8, two Mesens in a session 1 late a side, `make test` 28 passed.
On a real NES (2026-12-06): the top and the foot steady again. The bar
left at the right edge, there while paused at the finish too, is the
original's: its playfield wraps in one 256-pixel screen, and the NES
blanks only the left 8 pixels, so the right edge shows the column kept
for the other side (the original's countdown in Mesen, frame 1500: a
block of water at the right edge). Left as it is, by the user's choice.

**The colours at the scroll's edges (2026-12-05).** In Mesen, the
original: the race's NMI sends the colours (`$048F`, 8 rows of 8) as
`$F17D` allows, 5 rows a frame, 3 with a row or a column of tiles, none
with both, 101 cycles a row; and the builders queue all 8 rows for each
row or column that changed. The colours on the screen were not the
game's as the picture began in 816 of 2,876 race frames (race 1); the
netplay ROM the same (838). Sending the whole at once does not fit (808
cycles, some 525 left after the last write); sending what changed does:
the builders' ends (`lda #$08 / sta $04D0`, six of them in banks 1, 3
and 6) jump to `net_attr_row_built` / `net_attr_col_built` in the PRG
RAM, and `net_91ff` to `net_attrs`, after `$91FF`. A first version sent
a row and a column whenever both were noted: Mesen's `$2007` log said
the vblank had room, but `tests/test_ticks.py` failed: the picture on
past the scroll's copy in 12 frames of a simulated session. The race's
NMI turns it on after the sprites' DMA, 513 cycles after its last write,
so the deadline is `$2001` before dot 280 of the pre-render line; the
netplay ROM before this already reached dot 272 there (the race's first
frame), the original 142. Now: the column by +32, two bytes an address
(some 130 cycles); with both tiles due, the row's colours only and the
column's next NMI; and the queue the track's drawing leaves cleared at
`net_race_wait` (the drawing writes all 64 bytes itself). After, in
Mesen, 8 races, no session: colours late in 2 to 22 frames a race (the
original 600 to 870), the picture on by dot 124 at the latest (the
original's 142). Two Mesens in a session through race 1: 7 of 3,258,
dot 60. `make bench`, all 40 in a session: 0.5 dropped in 100 (0.6
before; race 20 4.3). `make test` 28 passed (`test_the_same_race` leaves the queue,
`$04CF`-`$04D1`, out, and holds the late colours under a twentieth of
the original's). `tools/same_race.py` against the build before:
12 of 40 alike for 3,000 ticks; the rest part only in a new row's tiles,
read from `$200F` (`PPUDATA`) past the map's end, whose value the
colours' writes change (README.md, "To do", the tiles read from the PPU).

**The shop's jumps, found and fixed (2026-12-05).** The shop jumped once
as it loaded and at each button press (a real NES, 2026-12-04, after
`d217469`). Two Mesens in a session, driven by `probes/common.lua`'s
script from the initials screen, a screenshot a frame in the shop:
the whole picture some 8 lines higher for 3 or 4 frames at a time, 20 of
some 164 shop frames on each console, each run while a player's picture
was being sent a part an NMI. The original's shop never did. The log of
the PPU writes with their line and dot: in those frames the shop's NMI
turned its picture on (`$2001`=`$18`) on the pre-render line, at dots 302
to 313, up to 33 dots past dot 280, where the PPU copies the vertical
scroll in (and only with the picture on); the original's latest was 441
dots before it. A trace of both NMIs to the part's first `$2006`: 692
cycles in the original, 838 in a session (the stub 15 more, `net_nmi`
38, `net_far_call` 17, `net_shop_draw` 71). The part's copy (`$A09B`) is
already 8 cycles a byte, from page 1. Rather than cut 150 cycles, the
shop's scroll (`$9F6D`) now puts the place whole into the PPU's address
by `$2006` (`NET_SHOP_V`, `$0380`), after `$2005`, in the same bytes and
cycles: then the copy changes nothing. In Mesen after it: the picture on
late in 16 frames still, none jumped. On a real NES (the user,
2026-12-05): the shop no longer jumps. `make test` 28 passed; `make
verify` holds.

**The initials screen's first seconds, found and fixed (2026-12-05).**
The user saw, in a session of Mesen against a real NES, the buttons do
nothing for 2 or 3 seconds as the initials screen came up, its letters not
flashing, and the two screens' letters in different colours. The
simulation started every session cleanly (ticks from frame 19, the game
the same on both, a press answered 3 or 4 frames on, as at a delay of 2),
also at a delay of 1 on a slow network. Two headless Mesens with one
bridge, their Lua paced to the console's frame rate, showed it: the
session asked for the line at 14 cycles a bit, the nesp32 agreed, and then
every exchange at 14 went unanswered; after 30 the console went back to 21
and asked again, three times, some 3.8 s of stalls in all, and the session
stayed at 21. The bridge's line model (the top-level `tests/wire.py`)
sent replies at the link's rate whatever the line's was; the apps' copies
of it were right, so the simulation never saw it. Jackal did the same in
Mesen. Fixed in #118 (merged; this branch has it from `origin/main`):
the line at 14 from the first ask, 1 stall in 400 frames, the letter moving
at each press; the user tried it, Mesen against a real NES. Two real
NESes were not seen to do it (a nesp32's log of 2026-12-04 has 14 from the
first ask), but that session's first seconds were mostly late at a delay
of 1, with round trips of 3 to 70 ms: worth a look at the nesp32s' logs
if two real NESes start slowly.

**A desync on hardware, found and fixed (2026-12-04).** Two real NESes
with a nesp32 each, on the build with the digest in parts: a stall at the
start of lap 2 of race 2 (both Sticks' logs: round trips up to 2.8 s, the
other's buttons more than 5 ticks late for some 2 seconds, the delay at 5),
then the digests differed at tick 6143. The two kept dumps: the cars and
the scroll apart by about a frame's movement, the buttons and FRAME_COUNT
alike, so a tick taken with other buttons, not a tick more.
`tools/desync_hunt.py` (new) found it in the simulation only once the
network went down for 1.5 to 2.9 s (bursts to 400 ms, slow replies and the
clocks apart were not enough, 96 sessions): race 3, seed 5, apart at tick
1024, player 1's buttons $41 and $40. The tick that carries the digests
(CHECK_TICK) takes the buttons of the tick before it, from the ring, and
`net_heard_one` let the other's buttons fill it to 7 ticks past the next to
take: the 7th took that place. Now 6 (`cmp #RING - 1`); at a delay of 5 no
more are wanted. 48 sessions with outages after, none apart; `make test`
passes, and `test_the_buttons_before_the_digests_tick_are_kept` (new)
fails without the fix. An older fault than the digest in parts: Rescue
Rangers' ring, which this one came from, and all nine other netplay games'
had it; fixed on branch `ring-keep-one-back` (agent2, 2026-12-04).

**Where it stood on 2026-12-03 (branch `rcproam2`, last commit `0fb7d77`,
nothing pushed).** With the game's work made quicker (README.md, "The
game's work made quicker": the cars' pictures as code, the race's far
calls straight, the scroll's row and column unrolled), the race plays
much better on hardware (user, a session on two consoles), but still
lags noticeably in some parts of the track. In the simulation the 40
races drop 1.4 frames in 100 (the original 0.4); race 20 is the worst at
11.2. The frames that still drop are those where several costly jobs fall
together: new tiles scrolling in on a diagonal, a cluster of track
objects, and the catch-up exchange after a late frame.

What could still come off, each estimate already halved (estimates have
run high by up to half), in cycles on the frames concerned:

| | What | Where | Estimate | Risk |
|---|---|---|---|---|
| A | The track objects in the PRG RAM: placing (`$E17A`, `$E1BA`, `$E229`) and their sprites' loop (bank 5's `$C10A`, a case for objects wholly on the screen) | the frames with many objects: some +1,400 in race 20's long frames | 300 to 500 | low: tick for tick against the original |
| B | The scroll's attributes unrolled (bank 1's `$82E0` and `$8647`, the same in banks 3 and 6), as net_row and net_column were | the frames with a new row or column, often both on a diagonal: 1,150 to 1,400 a call | 300 to 500 | low |
| C | The cars' sprite drawer (bank 5's `$C28E`/`$C442`) a copy for each car with its tiles' numbers in the code, in bank 5's free space (`$F865`, 1,819 bytes) | every frame | some 150 | low |
| D | `$B994` (a direction and a speed into x and y, 4 calls a frame) tighter, or from a table | every frame | 100 to 150 | low |
| E | The far calls left (some 15% of them: sound, menus, rarer race paths) straight, as NET_FAR | every frame | 50 to 100 | low |
| F | A row and a column never built in the same frame: one now, the other the next | the worst frames, on a diagonal | 1,000 to 1,500 | a column a frame late at the screen's edge: look in Mesen first |
| G | The catch-up exchange (`net_catch`) after a late frame smaller, or left out when the frame is busy already; one late frame now often makes the next late too | after each late frame: some +2,100 | unknown | the session's timing: the simulation's lockstep tests, then hardware |
| H | The full-duplex link (`docs/TODO.md`) | every frame | some 250 | firmware and link: all the games |

Recommended for the next session, in order:

1. **Measure where the drops are first.** In the simulation (the
   session profiler used for the work above: a py65 call profile of
   player 1's console in a session's race, by JSR and RTS, with the NMI
   keyed by its frame), note for each frame that runs long the track's
   place (`$04D2`-`$04D5`), whether a row, a column or the attributes
   were built, how many objects were drawn, and whether a catch-up
   exchange came first. Run it on the worst races (20, 35, 3, 11) and on
   whatever stretches felt worst on hardware (ask the user which). That
   says which of the rows above matters where the user feels the lag.
   `make profile PROFILE_OPTIONS="--race 20 --frames 600 --each"`
   (`tools/profile.py`) does it. Its first run, race 20 (70 long NMIs
   in 536): about half the long NMIs had a catch-up exchange of some
   4,000 cycles (G, more than the 2,100 thought); those with a new row
   or column spent 2,500 to 4,000 on the scroll with the attributes (B,
   F); and on the stretch around across 1,900-2,070, down 1,000-1,100,
   the track objects took up to 3,100 (A). So G may come before A.
2. **B, then A**: safe, and checked the way the last three were
   (`tests/test_cart.py` tick for tick on race 1; the comparison from the
   same RAM on races of all three themes, which the old build parts on
   only at races 20, 25 and 35, at the same ticks); then `make bench`.
3. **F in Mesen**, if the measurement shows the diagonal frames: a race
   driven along a diagonal, screenshots of the screen's edges each frame,
   against the original.
4. **C, D, E** if the measurements leave every frame close to the line.
5. **G** if the measurements show late frames coming in runs.

**Step 1 done, and G tried (2026-12-03, later).** `make profile --each`
on races 35, 3 and 11 (600 frames each; 35, 35 and 19 long NMIs): 50 of
the 89 long NMIs had a catch-up exchange, of 3,600 to 4,600 cycles, and
most of those ran 30,000 to 32,500, 300 to 2,700 past the frame. The late
frames come in runs, one every 3 frames (race 35: 1109, 1112, 1115, ...):
a late frame's reply is not heard, the NMI that catches up is long with
it, and so on (why each third frame, not each second, is not yet looked
at). The NMIs that start a run, long with no
catch-up, are those with a new row, column and attributes and many track
objects together (race 35's 1003, 1118, 1151). Two cuts to the catch-up,
`make bench` on all 40 (speed: ticks in 100 frames; the last commit's
98.6, 1.4 dropped):

| What | Dropped | Speed | |
|---|---|---|---|
| The catch-up's request made in its wait for the split, only the sending and the reply after it (`net_catch`) | 1.5 | 98.5 | Kept. The profile: the catch-up 4,159 cycles to 3,741 on race 35, 3,624 on race 20; but the same NMIs long, and the same frames dropped: the frames it is in are over by more |
| No catch-up: a stall in its place | 0.8 | 98.3 | Dropped: fewer frames dropped, more stalls, slower |

Single races move by up to 5 in 100 either way between builds (25: 99.0
to 94.3 in both), since a frame dropped elsewhere makes a different race;
only the 40 together say much. So the catch-up itself can come down only
some 1,000 more (the sending and the reply, some 2,000, have to come after
the split), not enough for its frames; what ends a run is a frame light
enough to take it. The cuts that count are those in the frames that start
the runs, the scroll's and the objects': F (some 1,000 to 1,500 there),
then B and A. A frame taken off a run's start takes the run's catch-ups
with it, so they are worth more than their cycles alone.

**F tried, and dropped (2026-12-03).** In a session, when the row's side
(its tiles or attributes) and the column's were both due in a tick, one
was built and the other left for the next tick, by FRAME_COUNT's lowest
bit (bank 1's `$804F`, bank 3's, bank 6's `$848D` jumping to a copy in
the PRG RAM). `make bench`, all 40: 1.5 dropped in 100, speed 98.5, the
same as without it (race 20: 10.7 to 9.8; others as much the other way).
And as made it was not safe: comparing the playfield's tiles in sight
with the original's tick by tick (the same race from the same RAM, with
the side left for later with no session too), on race 1 a column left
three ticks running at some 6 pixels a tick let X cross three of the
columns' lines, and the builder, which looks only at bit 3 of the place
against its mark ($04D6-$04D9), built one: wrong tiles in sight for some
90 ticks (from tick 657), until they scrolled off. A safe one would leave
a side only when the next tick cannot cross another line (its place past
the line and a tick's movement under 8 pixels, 16 for the attributes),
so fewer: it cannot do better than the unsafe one did, which was nothing.

So taking up to some 1,500 cycles off the frames with a row and a column
did not change the 40 races, and B and A, 300 to 500 each in fewer
frames, will not either, measured this way. What is left is the
exchange's own place in the frame (the catch-up, H) or the measurement:
whether `make bench`'s dropped frames and stalls are what the user feels
on hardware.

**Measured in play (2026-12-04, `make measure`, `38f22ec`).** Mesen as
player 1 with `build/rcproam2_measure.lua` beside `nesp32.lua`, a real
NES with a nesp32 as player 2, 5 races, 20,773 race frames on Mesen's
side. The user: it slows down most where there are pick-up items on the
track.

- Lost: 315 frames dropped (1.5 in 100) and 590 stalls (2.8 in 100). The
  bench's 1.5 dropped matches; its stalls (near none) do not.
- The dropped ones go with the sprites on the screen (the track's
  objects, the pick-ups among them, and the cars): long NMIs 0.1 to 0.5
  in 100 with under 40 sprites, 1.8 with 40-47, 6.3 with 48-55, 9.9 with
  56 or more. The worst seconds (race 3, 8 to 10 dropped in 60 frames) had
  43 to 50 sprites and NMIs of 28,000 to 29,000 cycles on average. So A
  (the objects' placing and their sprites' loop, bank 5's `$C10A`) and C
  (the cars' sprite drawer) are aimed at the right frames after all; the
  bench's driving meets fewer of them.
- Each 256 ticks or so the digest's NMI (some 37,000 to 42,000 cycles)
  drops a frame: a hitch every 4.3 seconds, some 0.4 in 100.
- The stalls are mostly single (336 runs of 1, 101 of 2, 41 longer), in
  seconds whose NMIs were light (20,000 to 23,000 cycles, few sprites):
  not the game's work, which is the same on both consoles, but the
  buttons from the NES late, by the link or the network. To be looked at
  with the NES's nesp32 log (its every-2-seconds line has the late
  requests and what the network needs).

**The sprites as code (2026-12-04, A and C).** `make profile --sprites 44`
(the routines over the NMIs with 44 sprites or more on the screen) put the
sprites' drawing at some 3,700 cycles of such a frame: the cars' (bank 5's
`$C28E`) the most, then the objects' (`$C10A`). Both now run from code made
for each layout (README.md, "The game's work made quicker"). The objects'
first version saved almost nothing: most objects have a sprite or two, and
the bank switch and the dispatch, some 110 cycles a call, ate the 24 a
sprite; with the routines setting `$8A`-`$8B` themselves and going back by
one jump (`net_spr_back`), not keeping A and the flags, it does. Race 20's
crowded NMIs, cycles of the sprites: the cars' 4,189 to 3,630, the
objects' 1,064 to 909. Dropped in 100, 1,500 frames of a session (make
profile; simulation):

| Race | Before | Now |
|---|---|---|
| 1 | 0.9 | 0.9 |
| 3 | 2.6 | 1.1 |
| 20 | 12.0 | 6.9 |
| 35 | 2.6 | 1.0 |

`make bench`, all 40: 1.5 dropped in 100 to 0.9, speed 98.5 to 99.1 (race
20 10.7 to 6.4, 25 5.7 to 2.9, 35 3.4 to 1.1). Checked: `make test` (27),
`tests/test_cart.py` (race 1 tick for tick with the original) and
`tools/same_race.py` (all 40 races, 2,000 ticks, with the build before).

**In play again (2026-12-04, `d84b400`, `make measure`)**, Mesen as player 1,
a real NES as player 2, races 1 to 4 against the same races of the first
session:

| In 100 frames | Before | Now |
|---|---|---|
| Dropped, the game's work | 1.29 | 0.57 |
| Dropped, the digest | 0.25 | 0.27 |
| Stalls | 3.86 | 4.03 |
| Long NMIs with 48-55 sprites | 5.6 | 2.0 |
| Long NMIs with 56 or more | 15.1 | 2.8 |

Catch-ups 174 to 87. The stalls are now five times the frames dropped.
Mesen's bridge's log (`LuaScriptData/nesp32/bridge.log`, its line every
2 seconds) says why: of the NES's buttons in the session, 51.6% came in
time for a delay of 1, 43.9% for 2, and 4.5% needed 3 or more (2.8% 3,
0.9% 4, 0.8% 5 or more), at the session's delay of 2. Each of those is
a stall. Whether that is the network (the Stick's Wi-Fi) or the NES's
side being late to send, the NES's own nesp32 log would say: its line
has the same for Mesen's buttons.

The NES's StickS3's log for the next session (`firmware/deploy.sh watch`,
two races, the NES's nesp32 the host this time): it is the network, both
ways. Mesen's buttons at the NES needed a delay of 3 or more 5.5% of the
time (the NES's at Mesen 3.5%), late in 60 of 75 windows of 2 seconds,
and each side's nesp32 raised its delay for much of the game (the NES's to
4, then 3; Mesen's to 3), so the input delay was longer too. The two met
on the home network ("the other end is 192.168.1.200, on this network"),
the Mac on Wi-Fi, the Stick's power saving off (`firmware/main/radio.c`):
the round trip between them, least 2.5 ms, was over 14 ms for about half
the exchanges and over 40 ms for some 5% (one window's mean 388 ms), where
the Mac's own pings to the router, 600 in 30 seconds after, were all
under 9 ms. So the Stick's leg, or the Mac's Wi-Fi while Mesen and the
bridge run. A session with the Mac on Ethernet would tell them apart.

Then two real NESes, each with a nesp32 (StickS3, StickC Plus2), both
logged at once (`firmware/deploy.sh watch`): worse, each leg a Stick's.
The other's buttons needed a delay of 3 or more 19.5% and 16.8% of the
time, round trips over 40 ms 21% and 19%, and both nesp32s held the delay
at 4 or 5 all game. Idle after, 300 pings from the Mac to each Stick:
means of 14 and 22 ms, 5% and 13% over 40 ms, the slowest 156 ms, in
bursts of 100-220 ms that drain over a few packets, at no steady interval
(not a job of the firmware's: Wi-Fi power saving is off, Bluetooth off).
The Sticks are on 2.4 GHz, the Mac on 5 GHz (channel 149), and around
here 2.4 GHz has four other networks on channels 5 and 6. So the Sticks'
radio: the router's 2.4 GHz channel, or where the Sticks are. Not the
game's, nor this ROM's: every netplay game would have the same.

Each on hardware once it passes; the frame rate is what decides, and the
simulation's timing is near, not exact.

**2026-12-02 and 03 (branch `rcproam2`, last commit `d217469`, nothing
pushed):** on hardware, a real NES with a nesp32 as player 1 and two
Sticks, then Mesen as player 2. Fixed, each found on hardware:

| Seen on hardware | Cause | Fix | On hardware since |
|---|---|---|---|
| A desync in the upgrades' shop | the shop's NMI ran its work in lags (`$BF`, `$D0`, `$D3`, `$04D0` a step apart in the kept dumps) | its work in a tick only (`a17d79f`); its drawing too, which used up `$0127`'s row count in a lag (`54bc5a6`, `3a4170a`) | no desync since |
| The race's status bar flashing | the end exchange holding the I flag over line 239 when a reply was late; then the catch-up exchange before the split, the split 20 lines late | IRQs let in during the end exchange (`54bc5a6`); `net_catch` waits for the split (`3a4170a`) | fixed |
| The race results' screen flashing once | the race's last NMI turned the split's IRQ on again after the race | `NET_IRQ_OVER` (`54bc5a6`) | fixed |
| Player 1's picture in the shop never changing | MMC5, 8x16 sprites: `$512B` always 1 ("The cartridge: MMC5") | `$512B` per half (`0372aa4`) | fixed |
| The shop's upper half changing its tiles while idle; the shop jumping on a button press | frames with none of the shop's NMI: the digest at the NMI's end ran past the next vblank; a stall ran none of it | the digest in the shop's wait before its split, a stall run as a lag (`d217469`) | the tiles not seen changing since; the jumps went on, another cause: the picture turned on past the vertical scroll's copy, fixed by `NET_SHOP_V` (2026-12-05) |

On the way, a Start left over into the shop was cleared (`a03f449`: the
shop's first tick saw the press that left the results, since a load is
all lags and reads no buttons). It was not what hid player 1's picture.

`make debug` builds `build/rcproam2_net_debug.nes`: in the shop, Select
and Start on either controller send both consoles' RAM to their nesp32s
as for a desync, and Select and B send the screen's nametable in place of
`$0400`-`$07FF` (its first and second 512 bytes interleaved: even bytes
in pages 4 and 6, odd in 5 and 7). `firmware/deploy.sh watch` reads the
kept dump off the Stick's log within a minute, without restarting it.
That is how the shop's picture was found: the game and the nametable were
right, which left the CHR.

Still open, in order: whether `d217469` stops the shop's tiles changing
and its jumping (with the debug ROM if not); the frame time ("The frame
time", above: 10.2 dropped in 100); the game over and the season's end
(items 1 and 6 below); then shipping (item 7).

Where the work stood at the end of 2026-11-30 (branch `rcproam2`, last
commit `6bea100`, nothing pushed, no pull request yet), and what to do
next, in order. Hardware results are the user's, on two consoles each
with a nesp32 and an EverDrive N8 replica; everything else is the
simulation (`make test PYTHON=../../.venv/bin/python`, 27 tests) and
Mesen.

**Since (2026-12-01, the MiSTer as player 1 and Mesen as player 2):**
items 1 and 2 are done. The desync on the continue screen was the
MiSTer's sprite drawing spoiled on the results screen, in a busy loop
with the NMI off, by the IRQs the session left on everywhere: now only
in the race (`d2787b7`). The continue screen shook, and the upgrades'
jumped, for the session's work before their NMI's writes to the PPU:
the screens' NMIs now take the tick at once and settle tick or lag after
them, and FAR_CALL runs in the PRG RAM (`ffe382a`, `8c3265f`; README.md,
"The race's NMI and the vblank"). On hardware the upgrades' screen and the continue
screen were steady, and 4 or 5 races stayed in step; the continue
screen's flash every 4 seconds (the digests' tick, the slow way) is
fixed in `8c3265f`, not yet tried on hardware. Items 3 to 7 below are
still to do.

**Working on hardware:** a session made from the menu; both players in
as the initials screen comes up; races in step, with the status bar's
split held by the MMC5's IRQ and no picture jumping; the race results'
screen; the upgrades' screen works (but see 2).

1. **The game over desyncs.** On hardware the game over screen flickered
   several times, then the games differed and both consoles went back to
   the title. Each nesp32 keeps the last dump in its flash (PEER's DUMP,
   `docs/PROTOCOL.md`, "A kept dump") and says it in its log when the
   console is next switched on: get it from the web site's log page
   (`web/log/`) or `firmware/deploy.sh watch`. In that game the second
   player was Mesen (`host/mesen`), and the bridge keeps a dump only in
   its memory, and writes it neither to its log nor to `bridge-data`: only
   the real console's was kept. One dump still says where that console
   was (the NMI's mode at `$0755`, the race at `$0750`, the tick); for two,
   play the next game over with two consoles, or first make the bridge log
   a DUMP and keep the last in `bridge-data` as the firmware keeps it in
   its flash (`host/nesp.py` has `kept_dump`).

   **The real console's dump** (read 2026-11-30 off its StickC Plus2's
   serial port, by restarting it: the log page's way; kept dump 5,
   firmware 0.4.0-dev): tick 12287, a check tick, so the digests differed
   at the one before (at most 255 ticks earlier). The game was on NMI mode
   5 (`$0755`), the screen after some races' results (the game over's, or
   its continue), in race 1 (`$0750`), the main code in the post-race
   routine (`$B925`, by the stack), with no button held. Mode 5's NMI
   handler (`$D44B`) has the game's logic in it, not only drawing: it
   writes `$90`, `$91` and `$9C`, and calls bank 3's `#8` and bank 4's
   `#6`. A lag runs the handler whole (`net/ticks.inc`: a lag is meant to
   change nothing), so if the main code is at work in mode 5 (a lag),
   its NMIs run that logic as many times as each console takes frames:
   that would part the games, and explain the flicker. The first thing to
   check: where the main code is in mode 5's NMIs (`console.waiting()`,
   or a mark on `net_scan`'s lag), and whether mode 5's handler is to be
   left out of a lag, as the race's work is of a stall. Then reach a game over in the
   simulation, which the trace never has: lose a race on purpose (a
   session that holds no buttons; or poke the race's result), and see
   which of these it is:
   - a wait of the game over's screens missing from `NET_WAITS`
     (`net/ticks.inc`): its NMIs are lags, no ticks, and the main code's
     view of the buttons stands;
   - a delay there still counted in CPU time, like `$8E9E`, `$8EC1` and
     bank 4's `$EA30` were (`probes/run.sh profile` or the console's
     `waiting()` show where the main code spends its frames);
   - a mode's NMI whose handler has logic that a stall or a lag must leave
     out, as the race's tile queue had (`F17D`, `91FF`);
   - its screens' writes to the PPU running past the vblank (the
     flicker): `frame.late_writes` and `frame.scrolled` in
     `tests/console.py`, as `tests/test_ticks.py` checks after a race.
   Add the game over to `tests/test_ticks.py`'s course once it is reached.

   **What the simulation said (2026-11-30, second session):** mode 5 is
   the continue screen, not the game over. Race 1 (`RACE` 0) can never be
   lost (`$B925` returns at once), so it comes after race 2 at the
   earliest; with `RACE` poked to 1 on the initials screen and the gas
   held half the time, both consoles came to it in step, with one console's
   NMIs slower (`test_ticks.slow`): with no button there, player 1 was
   out (`$0763` 2 to 1) and the game went on to race 3; with Start, A and B
   pressed, player 1 continued. In step both ways. Every one of mode 5's
   NMIs was a tick (none a lag): the screen is set up with the NMI off,
   which `$841A`'s wait turns on, so its handler's logic (bank 4 `$80DD`:
   the timer `$0430`/`$0431`, the continues `$8295`, the players put out
   at `$816A`) runs only in ticks. The real console's dump fits: it was 41
   ticks into that wait (`$04CF` $17 of $40), the timer just set
   (`$0430`/`$0431` $FF $0A), player 1 at state 1 (`$05EA`) with 2
   continues (`$0771`). So the games parted in the 255 ticks before: the
   race's end, the results, or this screen; and the flicker was probably
   the screen's own blinking (`$81AB`, `$823D`, on `FRAME_COUNT` bit 2).
   The game over itself (both players out: `$88CE`, the high scores,
   mode 7's wait at `$88DD`, then the title at `$8813`) was not reached:
   the one player left never finished race 3 with the probe's driving.
   With Mesen as the other player the bridge now keeps its dump too
   (`bridge-data/kept-dump.bin`, and the lines in `bridge.log`): the next
   desync with Mesen gives both halves. Mesen and a real console are two
   machines; a difference between them (not the session) may be the cause.
2. **The upgrades' screen jumps on a button press** (2026-12-02: maybe
   the frames with none of the shop's NMI, fixed in `d217469`, untried)
   on hardware, though
   in the simulation its picture is on by 2,341 cycles (29 to spare) and
   no frame is late. The console's timing is near, not exact; measure in
   Mesen: a Lua probe (`probes/`) noting the cycle of each PPUMASK write
   that turns the picture on, in mode 2, with a session against
   `host/peer_player.py`, pressing Up and Down. Then make it fit:
   - the netplay's work at the NMI's start for these screens (`net_nmi`,
     some 130 cycles: the stub's in-line switch, `net_scan`, the
     `net_ready` check) can go: decide the tick at the NMI's end for the
     next NMI, where nothing is pressed for time, and leave the start
     only `bit` a flag. The main code's place is the hard part: ask
     whether it waits from the main code itself (each wait in
     NET_WAITS setting a flag as it loops, clearing it as it leaves),
     not from the stack;
   - the screen's own handler (bank 4's `FAR_CALL 4,#0` at `$8E7B`) runs
     its bank switches through the stub, each some 40 cycles more than
     AxROM's single write: a quicker switch there (the plan's item B).
   Check LOCAL GAME's upgrades' screen too: if it jumps as well, the stub
   is the cause, not the session.
3. **The line's rate with Mesen** (answered 2026-12-05: the bridge's
   replies were at 21 whatever the line's rate, #118). In a session with Mesen as the second
   player, the bridge's log (2026-11-30) has the line at the session's
   own rate (14 cycles a bit) fail and fall back to the link's (21) three
   times in three seconds, after which the console asks no more
   (`NET_RATE_TRIES`): each fall back is half a second of exchanges with
   no reply, so stalls. See whether two consoles do it too (the nesp32's
   log), and whether Mesen's bridge hears 14 at all; `NET_RATE` 21 is the
   way to tell whether it costs the frame rate or the delay.
4. **The frame time** (2026-12-02: now "The frame time", above, has the
   numbers: the exchange moved after the work, 10.2 dropped in 100 on
   races 1 to 10). Before: in a session the race's NMI runs
   past the next vblank in some 18% of frames on race 1 (simulation): each
   is a frame with no tick, and the race runs at some 82% of its speed,
   which on hardware felt slow. `make bench` over the 40 races first, then
   the cuts the plan lists (A, C, G, then B, D, E), each measured.
5. **The delay** (2026-12-02: 3 tried and rejected on hardware). A tick
   is decided as the NMI begins, before its exchange, from the buttons earlier exchanges brought: a frame more than
   Rescue Rangers'. In the race the decision is already after the PPU's
   writes (`net_read_pads`): the exchange could move before it too, at the
   controllers' read, if the frame time leaves room, which takes the frame
   back. On hardware the delay felt worse in places: probably where frames
   run long (4), or where the line fell back (3).
6. **The season's end in a session** goes to the title, which a session
   does not pass by (`net_title` passes it only for a session just
   begun): decide what a session does there (back to the initials, or the
   menu), and test it (`tests/test_ticks.py` reaches the season's end).
7. Then the plan's step 6: hardware for all of it, `make bps`, and every
   document that lists the programs (the nes-netplay-port skill's
   "Shipping a change"), the CHANGELOG line, and a pull request.

**Lessons for the work (2026-11-30):**

- The race's NMI, and the other screens', have to write to the PPU and
  turn the picture on within the vblank, and the original leaves little
  room: about 65 cycles in the race, 185 on the upgrades' screen. Anything
  the netplay adds before those writes is paid for there. The simulated
  console checks it now (`frame.scrolled`, `frame.late_writes`,
  `frame.dma_end`, `frame.top_pages`), but it does not model what happens
  when the timing is missed: an OAM DMA past the vblank with the picture
  on, which the PPU drops, or sprite 0 with nothing to hit, on which the
  race's NMI waits for ever. Try every change to the NMI's timing in
  Mesen too (`tools/mesen_run.py --bridge`, against `host/peer_player.py
  HOST --by-address --port 6505` with the bridge's `--peer-port 6505`).
- Every bank switch picks AxROM's first screen; in a session the stub's
  switch picks `net_nt`, and whatever sets it (the split's IRQ, the race's
  controllers' read) has to put it back before the NMI writes tiles.
- A tick taken in one place and the buttons read in another can part:
  the read now catches up, but anything else counted per NMI and per
  tick is to be checked the same way.
- In a session, NMI modes whose handler has the game's logic (the race,
  the initials, the results) must leave it out of a stall and a lag, and
  so must anything that queues work for the PPU (the race's tiles).

## The menu

Decided (2026-11-30): Start on the title goes straight to the netplay's
setup screen, with HOST, JOIN and LOCAL GAME, in place of the game's own
next screen. The title has no menu of its own: in the original, Start
goes to the initials screen.

- **LOCAL GAME** goes on to the initials screen as the original does, and
  the game is the original's from there, for one to four players.
- **HOST** and **JOIN** make a session as the other ports' menus do (by
  room code, or by address), and once it is made both consoles go to the
  initials screen, the session's first tick, from a console cleared as at
  power-on.
- **On the initials screen in a session** player 1 is the host's
  controller and player 2 the joining console's. Player 2 joins as the
  game has it, by holding Start, on its own console: its buttons reach
  both games through the session. If that proves confusing in play, the
  session could join player 2 itself.

The hook is the title's Start (where the title hands over to the
initials screen); the menu is the netplay's own code and screen, as in
Rescue Rangers (`net/menu.inc`).

## Open questions

- **The camera for two.** The race is one screen that follows the cars;
  what it does with a car left behind has not been watched. Both consoles
  show the same, so it is the game's own play for two, not the session's.
- **The worst race.** Three of the 40 were profiled; `make bench` will
  find whether any is worse than race 32.
- **Four players** (two on each console) would need PEER to carry two
  pads a console; not for now.

## Tools from the evaluation

- `probes/run.sh profile [RACE] [FROM TO]`: the call-stack profile
  above (`probes/profile.lua`).
- `probes/run.sh ram [RACE]`: what the game reads, writes and leaves dead
  at the exchange points (`probes/ram.lua`).
- `../../tools/mmc5test`: the MMC5 check, for any cartridge.

Both probes drive two players (controller 2 answered at `$4017`, since a
Mesen set up for `nesp32.lua` has port 2 = None) and need `baserom.nes`
here.
