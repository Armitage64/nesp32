# R.C. Pro-Am II for two consoles

Rare's R.C. Pro-Am II (NES, 1992) races up to four cars on one screen,
two of them the players'. This is the work on its netplay ROM for
nesp32: each player on a console of their own, each console with a
nesp32 on controller port 2.

**It is not finished.** What there is, and what was tried where:

- The game built from `baserom.nes` byte for byte (`make verify`), with no
  disassembly to start from ("Building").
- The netplay ROM on an MMC5 ("The cartridge"), which with no session
  plays the original game. On hardware (2026-11-30) it played a race on
  the MiSTer and on a real NES with an EverDrive N8 replica.
- The session ("The session"): two consoles, each with a nesp32, the same
  game at every tick, from the initials screen through races and the
  screens between them; and when the games differ, each console's RAM
  sent to its nesp32, which keeps it in its flash. Tried only in the
  simulation.
- The menu ("The menu"): drawn and LOCAL GAME tried in Mesen; HOST GAME
  and JOIN GAME, by a room's code and by an address, in the simulation.
- On hardware, two consoles in a session (2026-11-30, each build in
  turn, last `6bea100`): both join on the initials screen; races play,
  the status bar's split holds and the picture no longer jumps; the race's
  results screen draws right. Still wrong there: the race is slow and its
  delay can be felt, worse in places; the upgrades' screen jumps up and
  down when a button is pressed, though it works; and at a game over the
  screen flickered several times, then the games differed and both went
  back to the title. (In the simulation the upgrades' screen turns its
  picture on in time, with 29 cycles to spare: the simulation's timing is
  not the console's to the cycle.)
- On hardware again (2026-12-02 and 03, a real NES with a nesp32 against
  a second console, then against Mesen; WIDE in both nesp32s' firmware):
  the race plays slightly better with its exchange after its work, but
  still slower than it should; the race's status bar and the results'
  screen no longer flash; the upgrades' shop no longer desyncs, and
  player 1's pictures there are right. Its upper half changing tiles
  while idle, and its jumping on a press, have a fix (`d217469`) not yet
  tried. A delay held at 3 was tried and dropped. PLAN.md's "Next
  session" has the list, with each cause and commit.
- In Mesen with the bridge (`host/mesen`; run `make host` in the checkout
  the bridge is started from), against `host/peer_player.py`: Mesen
  joined by an address and by a room's code, and played races in step.

The plan, the measurements before any of this and what is left are in
[PLAN.md](PLAN.md).

## Building

```sh
make && make verify && make test
```

The game is not in the repository: put your own copy of the US release
in this directory as `baserom.nes` (262,160 bytes, SHA-512 in the
Makefile). There is no disassembly of the game to start from, so
`tools/convert.py` makes ca65 source from it, every byte from the ROM,
with the names and comments of `tools/game.map` and the runs of code that
`tools/trace.py` saw the game run (`tools/entries.txt`, `make trace`).
The source is copied to `build/src`, and `patches/` adds the netplay's
lines, all under `.ifdef NETPLAY`, each the length of what it replaces,
so that `build/rcproam2.nes` stays the original. `make` builds it and
`build/rcproam2_net.nes`, the netplay ROM.

Edit `build/src`, then `make patches`, and `make` straight after: until
`make` has run, `patches/` is newer than the copy, and the next `make`
copies the sources afresh from it.

The tests (`tests/`) run the ROMs on py65 (`tests/console.py`: AxROM and
the MMC5, the sprite-0 hit the race waits for, and the race's NMI turned
off while it runs). They need the repository's `.venv`: `make test
PYTHON=../../.venv/bin/python` from a checkout that has one.

## The cartridge

The original is an AxROM: eight 32 KB banks, each the whole of
`$8000`-`$FFFF`, no PRG RAM, 8 KB of CHR RAM. Every bank ends with the
same stub at `$FF80` (the reset, the NMI, and a call into another bank,
`FAR_CALL`), so that code can switch banks from under itself.

The netplay ROM is a 512 KB MMC5: the game's eight banks first, where
they were, and the netplay's eight after. Every write the game makes to
ROM space is in the stub, or one of four in bank 0 that pick the screen
for the status bar's split. So `net/cart.inc` puts the MMC5's stub in
each bank at the same addresses, and the four go to `$5105`; nothing
else of the game moves.

- **PRG mode 1**, a 32 KB bank as two 16 KB writes, `$5117` (the half
  the stub is in) and then `$5115`. Mode 0, all 32 KB in one write, stops
  an EverDrive N8 replica (`tools/mmc5test`).
- **CHR mode 1** for the 8 KB of CHR RAM; the N8 fails mode 0.
- **The N8's header**, `20 00 52 08 00 00 B0 0D` (512 KB, battery), and
  its set-up order, in the reset in bank 15, the last, which the MMC5 has
  at `$E000` at power-on.
- `FAR_CALL` is the stub's jump to the PRG RAM (`net_far_call`), where
  the code stays put as the banks switch, so both switches are in line.
  It keeps the carry, as the original's single write does, and takes
  some 35 cycles more than the original's (the stub's own, with a call
  for each switch, took some 60 more, and the continue screen shook).

## Ticks

Not all of the game goes by its frames. The race is all in its NMI, a
frame of it in each. Elsewhere the work is in the main code, a frame at a
time, but a screen's loading keeps it busy for many frames, and some
screens are shown for a delay that is a busy loop. Meanwhile the NMI
reads the controllers and counts `FRAME_COUNT`, which the random numbers
add in. So the number of frames a load or a delay takes, which depends on
the board, changes the game after it. Two consoles in a session would
part at the first load.

In a session (`net/ticks.inc`), a tick is an NMI that finds the main code
waiting for it: always in the race, and elsewhere in one of the game's
waits, a table of them found by where the main code was at every NMI
over the trace's games. Only a tick reads the controllers and counts
`FRAME_COUNT`. The delays count ticks. With no session every NMI is a
tick, as on the original's board, so Rare's screens and the title are as
they were.

## The menu

Start on the title opens it: HOST GAME, JOIN GAME and LOCAL GAME, as in
nesp32's other games (Rescue Rangers' `net/menu.inc`, with letters of
its own). The title is a picture with no letters in the CHR RAM, so the
menu loads a font (`tools/font.py`, from `tools/mmc5test`) and a palette;
every screen after the title loads all the CHR RAM again. LOCAL GAME goes
on to the initials screen as the original's Start does. Once two nesp32s
are joined, both consoles start the session.

The game's own controller read leaves OUT0 low, and a read that begins
low takes no buttons in (it shifts out ones: every button pressed), so
the menu puts OUT0 at mark as it begins.

## The session

After Rescue Rangers' (`net/session.inc`, in bank 8; the hooks in the
game are `net/ticks.inc`, in bank 0's free space). Both consoles run the
whole game; only buttons cross, a byte a tick each way, by PEER's TICKS.
A console takes a tick only with both players' buttons for it.

- **A tick is decided as the NMI begins.** The game's work is in its NMI,
  the race's before the split too (the cars' places, `EE1D`), but the
  exchange can only come once the NMI's writes to the PPU are done: after
  the split in the race, at the controllers' read elsewhere. So a tick is
  taken with buttons that earlier NMIs' exchanges brought, which costs a
  frame more of delay than Rescue Rangers' order.
- **A stall** (the main code waiting, the other's buttons not here): in
  the race the NMI draws, the status bar's split included, and plays the
  music; the cars' places, the queue of tiles for the PPU (`F17D`,
  `91FF`) and its flags (`$04DF`, `$04E0`) are a tick's only, or a console
  that stalled is a row of tiles ahead. Elsewhere the music alone.
- **The digest** (one tick in 256) is of the zero page and pages 4 to 6,
  less the sound's memory, the link's bytes, and the scratch the game's
  routines leave (`$83`-`$8F`, `$98`-`$A9`, `$D6`-`$FA`).
- **When the digests differ**, each console sends its 2 KB to its nesp32
  (PEER's DUMP, 32 pieces, the first tried for longer as the nesp32 goes
  back to the link's rate), which logs it and keeps the last in its
  flash, for the web site's log page; then the session is given up.
- **A session starts** from a console cleared, all 2 KB, with the warm
  boot's mark put back: the reset goes past Rare's screens, and the title
  (`net_title`) is passed by, to the initials screen. Player 1 is the
  host's console, player 2 the other's. Both players are in the race as
  the screen comes up, as if each one's Start had been held for 8 ticks:
  the session holds it in both players' buttons on both consoles, so that
  player 1 cannot start the race before player 2 has joined. (With no
  session the title's Start joins player 1; a session passes the title
  by.)
- The line runs at 14 cycles a bit once a session has begun (PEER's
  RATE, `NET_RATE`), as Rescue Rangers' does.

## The status bar's split

The race's status bar is the top 8 lines, the console's second nametable,
down to the line below sprite 0, where the race's NMI waits for sprite 0
to hit and switches to the first. The race turns its NMI off while it
runs, and a frame whose vblank comes while the NMI before is still at
work has no NMI: nothing switches back to the status bar's nametable at
its top, and it shows the playfield's. The original does this now and
then (in Mesen, 2 frames in 15 of a race). With a session's exchange in
the NMI many more frames are so: on hardware it looked like every other
frame.

So in a session's race the MMC5's scanline IRQ makes the split too
(`net_irq`, in the PRG RAM, where the stub's IRQ vector in every bank
goes): at line 239, the status bar's nametable for the next frame's top;
at the line below sprite 0, the playfield's. In a frame whose NMI runs
the NMI has split by the time its IRQ can come: the NMI holds the I flag
until the exchange is done (the serial routines count cycles), and the
main code runs with it clear in a session's race, from its wait for the
race to start to the race's end, and nowhere else: the original runs with
IRQs off all through, and the other screens were written for that (with
them on all through a session, the MiSTer's console spoiled a byte of the
results screen's sprite drawing, and the games parted). Every bank switch picks the
first nametable, as AxROM's write does, and the race's work makes many,
so the stub's switch picks `net_nt`, which the IRQ at line 239 makes the
status bar's until the split. The simulated console models the IRQ and
notes the nametable of each frame's first lines: no frame of a session's
race shows the playfield's there (`tests/test_lockstep.py`); in Mesen,
none of 15 frames sampled, where 10 did before.

## The race's NMI and the vblank

The race's NMI turns the picture off, writes its new row and column of
tiles, the status bar's nametable and the sprites' DMA, and turns the
picture on again. The PPU takes a frame's scroll as the picture begins,
some 2,370 cycles into the vblank, and only from a picture that is on:
one turned on later has no scroll of its own, and the whole picture
jumped up and down, every other frame. The original turns it on at most
2,303 cycles in (race 1, in the simulation): 65 to spare. So what the
netplay adds before that has to be small:

- the stub's NMI switches to bank 0 in line (no call), and sets `net_nt`,
  which is zero page (`$AD`) for the byte that leaves;
- the race's NMI does nothing of the session's before its writes to the
  PPU are done: `net_nmi` is at NMI_MODE's look up of the other modes'
  handlers, and the race decides at the controllers' read, after;
- the queue of tiles (`F17D`, `91FF`) is sent once after each tick's work
  by one flag (`net_display`), set when the race's main code waits
  (`net_race_wait`) and by each tick, which costs 9 cycles a call.

Some 32 cycles at most are left, in a session or not
(`tests/test_lockstep.py`, `picture_in_time`: the picture on in time and
the DMA done before line 0's sprites, in every frame of a race).
Turning the picture on before the sprites' DMA was tried: in Mesen the
DMA then ran past the vblank, with the picture on, the PPU took none of
it, sprite 0 never came, and the race's NMI waited for its hit for ever.
The simulated console does not model that, nor whether sprite 0 has
anything to hit: try such changes in Mesen too.

### The colours at the scroll's edges

The playfield's colours (its attributes, 64 bytes for the 8 by 8 squares
of 32 pixels) are kept whole in `$048F`-`$04CE`. Each time the scroll
crosses a 16-pixel line the race's work changes one row of them, or one
column, and the original queues all 64 bytes for the NMIs (`$04D0`):
`$F17D` sends 5 of the 8 rows a frame, 3 with a row or a column of tiles
due, none with both, at some 100 cycles a row. So the new tiles at the
top or the right edge had the old colours for a frame or two, three when
a row and a column came together: in Mesen (race 1, the original) the
colours on the screen were not the game's as the picture began in 816 of
2,876 frames.

The netplay ROM sends only what changed, in the NMI after: the builders
(bank 1's `$8302` and `$865C`, and their copies in banks 3 and 6) note the
row or the column (`net_attr_row_built`, `net_attr_col_built`), and
`net_attrs` writes that row (some 100 cycles) or column (some 130, two
bytes for each address with the PPU's +32 step) after the tiles. A second
change before the NMI, or one while the original's queue is still going,
queues the whole as the original did. The deadline is not the vblank's
end but the picture turned on after the sprites' DMA, before the
pre-render line's copy of the scroll (dot 280): the original's worst is
dot 142, and the netplay ROM before this reached 272 at the race's first
frame, sending the whole table that the track's drawing had queued
(though the drawing writes all 64 bytes itself). So:

- with a row and a column of tiles due (where `$F17D` sends nothing),
  the column's colours go too only if the NMI skipped its car's picture
  (below), else in the next NMI;
- `net_race_wait` clears the queue the drawing left.

The room came from the cars' pictures. The race's NMI writes one car's
picture (128 bytes, some 740 cycles) to that car's tiles each frame, the
four in turn (`$0440`), and a car's picture changes only as it turns: in
Mesen 83% of the race's NMIs wrote a picture the tiles already had.
`net_car_tiles` keeps which picture each car's tiles have (`net_car_in`)
and skips one already there; the record is forgotten at the reset, at a
race's start and end (other screens write the pattern tables, and each
race's set up its cars' tiles), and after an NMI whose six bytes
(`$06EE`) went to the cars' tiles, which the second race's first did. An
NMI that writes its picture spends 15 cycles more; and with a row and a
column of tiles due `net_f17d` does `$F17D`'s part itself (a return, and
its jump's address left in `$A4`), 16 cycles sooner.

The first build of this (2026-12-06) broke the status bar on a real NES:
its black lines flashed, the playfield's top in them (water, a blue bar
in the countdown). An NMI that skipped its picture came to the race's
wait for sprite 0 (`$83F5`) before the pre-render line had cleared the
last frame's hit, so the wait passed at once and the split came in the
vblank. Mesen showed it as well, in its screenshots; the probes had
looked only at the colours and the turn-on. Now `net_tiles_sent`, after
the picture is on, spends the cycles skipped (`NET_CAR_CYCLES`, 720)
before anything else: from the turn-on the NMI goes as when it wrote the
picture. Waiting for the hit to clear instead waited a whole frame when
a long NMI of a session came there past this frame's hit
(`test_the_status_bar_holds_in_frames_with_no_nmi`). In Mesen, race 1:
the split at line 8 or 9 in all but 1 frame (`probes/split.lua`; 6 with
the skip turned off), every screenshot's status bar the original's. On
a real NES after the fix the top and the foot were steady again.

What is left at the right edge is the original's own and stays: the
playfield wraps in one 256-pixel screen, so the column at the right edge
is the one at the left, and the NES blanks only the left 8 pixels. The
right edge shows a few pixels of the column the game keeps for the other
side, paused or not (water from the other side, a blue bar, in the
original's countdown of race 1 too, in Mesen).

Measured in Mesen with `probes/attrs.lua` (no session), 8 races (1, 5,
10, 15, 20, 25, 30, 35): colours late in 20 frames in all, 0 to 6 a race
(each with a row and a column of tiles, both colours and a car's picture
due), against 600 to 870 a race for the original; the picture on at dot
112 of the pre-render line at the latest (the original's 142; race 5's
first frame, whose NMI comes during the picture, is the original's own).
Before the cars' pictures were skipped: 2 to 22 a race, dot 124; on a
real NES and in Mesen the user saw the right edge's column still flash
(2026-12-06), which these were.
In a session of two Mesens through race 1 (`probes/session.lua`,
`race.csv`): late in 1 of some 3,200 race NMIs on each side (7 before),
the picture on at dot 49 at the latest. `make bench`, all 40 in a
session: 0.5 frames dropped in 100 as before (the original 0.4), race 20
3.5 (4.3 before).
`tests/test_cart.py` holds the colours on the screen to the game's at
each tick (`late_colours`): 3 ticks of 2,817 late (10 before the cars'
pictures were skipped), the original 826.
`tools/same_race.py` against the build before: 12 of the 40 races alike
for 3,000 ticks, the rest parting first in a new row's or column's tiles
(`$0451`-`$048E`), and in nothing else of the RAM (races 10, 13, 19, 20,
26 and 36 checked byte by byte, the queue left out). Those tiles are read
from past the track's map, at `$200F`, a mirror of `PPUDATA`: what the
PPU's read buffer holds, which the colours' writes change; now read
from RAM instead (To do, the game over desyncs).

The other screens are as tight. The upgrades' screen turns its picture
on at most 2,184 cycles in, and the race's results write their medals'
tiles near the vblank's end too: with the session's decision before
them (the scan of NET_WAITS and a call into bank 8, some 260 cycles)
their tiles went in while the PPU drew, as wrong tiles, and the upgrades'
screen jumped as its cursor moved. So on those screens the NMI's start
only looks at where the main code was, by a map of the pages that have a
wait (`NET_PAGE_MAP`), and at whether the next tick's buttons are here,
which the NMI before worked out after its exchange (`net_ready`); the
tick is taken at the controllers' read, after the writes to the PPU
(`net_take_tick`). Some 130 cycles: the upgrades' picture at most 2,341
cycles in. `tests/test_ticks.py` holds a session through a race, its
results and the upgrades to no write to the PPU while it draws and no
late picture.

That was still too much for the continue screen after a lost race (mode
5), whose NMI writes a block of text every other four frames before it
turns the picture on: at most 2,225 cycles in, in the original, and 2,454
in a session (simulation), past the scroll, so on hardware (2026-12-01,
the MiSTer and Mesen) it shook up and down. Now, when the next tick's
buttons are here and it is not the tick that carries the digests
(`net_fast`, worked out after the exchange before), the NMI's start
takes the tick at once and keeps `FRAME_COUNT`; whether it was a tick is
found out after the writes to the PPU, at `net_tail` or the controllers'
read, whichever comes first (`net_resolve`): a lag takes nothing and puts
`FRAME_COUNT` back. The screens count `FRAME_COUNT` as the original does.
With `FAR_CALL` in the PRG RAM, the continue screen's picture is on at
most some 2,340 cycles in, the screen's handler starting 126 cycles in
(the original's, 67). The tick that carries the digests goes the same
way when they are alike (`net_ready_now` compares them): it went the slow
way, and the continue screen's text flashed as wrong tiles every 4
seconds or so. An NMI that has to look first (the other's buttons late,
or digests that differ) still starts its handler some 220 cycles in, and
may jump that frame.

A tick taken in one place and this console's buttons read in another can
part: an NMI that took a tick and read none (the one that asks for the
line's rate) left the reading behind for good, and a session gave up
after 240 stalls at the next race's start. The read now catches up, with
the buttons as they were last read, one tick an NMI.

The split's IRQ for a line comes, in Mesen, as the line before it
begins; the race's own split is in the gap between the two, so the
handler waits some 55 cycles before it writes. Without the wait the
status bar's last line showed the playfield's from its middle.

**The race's exchange comes after its work** (2026-12-02, simulation
only). After the split it cost some 2,000 cycles of every frame, and the
frames whose work runs long ran past the next vblank and lost the frame
after. Now, in a tick, the exchange is made once the race's work is done
(`net_race_end`, from `net_tail`), where most frames have time to spare:
the split's IRQ has a third line, `NET_IRQ_MARK` (208), whose IRQ sets
`net_past`, and an NMI past it leaves its exchange out. At a delay of 2
it still sends its request (`net_exchange_send`), so that its buttons
reach the other console on time, but does not wait for the reply; at 3
or more it sends nothing. The ticks of the other's it missed come two at
a time in the replies after: the console asks the nesp32 for PEER's WIDE
(with the line's rate), after which a short TICKS reply has room for two
ticks (`docs/PROTOCOL.md`). At a delay of 2 the next tick is needed at the
next decision, so if it is not there the race's read makes an exchange
first (`net_decide`, `NET_CATCH`), where the race's exchange used to be.
The exchange at the work's end is tried once (`net_end`), and it and the
digest are made with the IRQs let in: either held with the I flag set past
line 239 would leave the next frame's top with the playfield's screen (the
mark's IRQ, if it comes in the vblank, switches to the status bar's at
once). The first version set the I flag for the exchange, and on a real
NES (2026-12-02) the top of the screen flashed now and then: a reply late
on the nesp32 held the IRQs with it. In the simulation, with one reply in
ten 3 ms late, 5 frames in 600 a side had the playfield's screen at the
top; with the IRQ for line 239 set before the exchange and let in during
it, none. An IRQ in the middle of a reply spoils it, which then counts as
not heard, and the next NMI catches up.

The race's NMI comes once more after the race is over, and turned the
split's IRQ on again (`net_race`): it came on the results' screen and in
the shop whenever the digest let IRQs in, and switched the screen to the
status bar's nametable. The results' screen flashed once on a real NES
(2026-12-02). Now the race over leaves it off (`NET_IRQ_OVER`) until the
next race's `net_race_wait`; in the simulation no IRQ comes between.

The shop between races (mode 2) is run from its NMI, as the race is:
bank 4's `$9F45`, by `FAR_CALL` from `$8E74`, takes each player's choice,
ends the shop, draws the players' pictures a part an NMI (`$BF`, `$FB`,
`$D0`-`$D5`) and counts `$04D0` down. A lag ran all of it, so a console
that lagged where the other did not went a step ahead: on hardware
(2026-12-02) a session went apart in the shop, one console's `$BF`,
`$D0`, `$D3` and `$04D0` a step ahead of the other's (both nesp32s'
kept dumps). Now the shop's NMI finds out whether it is a tick once its
writes to the PPU are done (`net_shop_work`, with `net_resolve`), and
does the shop's work in a tick only.

Player 1's picture in the shop never changed on a real NES or Mesen
(2026-12-02): whatever player 1 chose, the panel showed the car at the
start line, the computer players' picture. The cartridge's doing: the shop
has 8x16 sprites and its background's table at `$0000` above its split and
`$1000` below, and with 8x16 sprites the MMC5 fetches the background by its
second set of CHR registers, one 4 KB bank for both tables. `$512B` was
always 1, so the upper half showed the lower's tiles, and players 1 and 3
have the same tiles for their pictures, one in each table. Now the shop's
NMI makes `$512B` 0 at its start and 1 at its split (`net_shop_draw`,
`net_shop_tail`), writing `$5127` after each so that `$2007` still goes by
the first set. The simulated console keeps no CHR banks, so this was
tried only on hardware, where it worked (2026-12-02). A debug build,
`make debug`, dumps both consoles' RAM from the shop (Select and Start),
or the screen's nametable in place of `$0400`-`$07FF` (Select and B); its
dumps showed the game and the nametable right, which left the CHR.

With the tables right, the shop's upper half then changed its tiles now
and then with nobody pressing anything, and the screen jumped as buttons
were pressed (a real NES, 2026-12-02). A frame with none of the shop's
NMI keeps the lower half's table and the pattern table from its top. Two
made such frames: the digest, some 10,000 cycles at the end of the NMI
of the tick `CHECK_AT`, after the split, ran past the next vblank (in the
simulation a frame in 256 had no NMI); and a stall, which ran none of the
shop's NMI, only its music. Now the digest is taken in the shop's own
wait before its split (`net_shop_wait`, in place of its 5,000-cycle busy
loop; bank 4 has its own copy of the digest's code, `net/digest.inc`,
since `FAR_CALL` comes back to bank 0), and a stall in the shop runs its
NMI as a lag (`net_nmi_stall`). In the simulation, with replies late,
no shop frame went without its NMI. The jumps were not seen there; that
they were these frames is a guess.

The guess was wrong: the shop still jumped, once as it loaded and at each
button press (a real NES, 2026-12-04). Two Mesens in a session, a
screenshot a frame in the shop (`probes/shop.lua` has the original's),
showed it: for 3 or 4 frames at a time the whole picture some 8 lines
higher, the title cut off at the top, in 20 of some 164 shop frames on
each console, each time a part of a player's picture was being sent
(`$A09B`, as the shop loads and after each choice). The shop's NMI turns
its picture on at its end (`$9F6D`), after the part, and its vertical
scroll ($2005's `$E0`) reaches the PPU's address only by the pre-render
line's copy, at dots 280 to 304, with the picture on. The original turns
it on some 150 cycles before that in its longest frames; a session's NMI
comes to the part some 150 cycles later (the stub 15, `net_nmi` 38,
`net_far_call` 17, `net_shop_draw` 71, from a trace of both), and turned
it on up to 33 dots past the copy. The picture then began at `$2006`'s
`$2000`: row 0, fine Y 2, not row 28. Now, in a session, the shop puts the
place whole into the PPU's address by `$2006` (`$0380`, `NET_SHOP_V`),
after `$2005`, in the same 18 bytes and 28 cycles: the copy changes
nothing, and a picture turned on after it starts at the right place. In
Mesen the picture is still turned on late in 16 frames of the shop, and
none jumps; on a real NES (2026-12-05) the shop no longer jumps.

Chasing that, a Start left over into the shop was found and cleared
(`net_shop_begin`): the shop's work reads the buttons the last tick read,
and its load is all lags, which read none, so the Start that left the
results' screen was still newly pressed in the shop's first tick and
readied the player who pressed it (in the simulation, with Start pressed
through the results). The original reads the controllers through the
load, and the press is gone.

The catch-up exchange (`net_decide`) came before the split, with the I
flag set, and the split some 20 lines late: the status bar's screen over
the playfield's top for that frame, 88 frames in 1,413 of race 1 in the
simulation (the test of the status bar looks only at its 8 lines), and the
status bar seen flashing on a real NES (2026-12-02). Now `net_catch` lets
the split's IRQ in and waits for it first. Races 1 to 10 in the
simulation: 10.2 frames dropped in 100, against 9.6 without the wait.

That was not all: the pictures are sent a part an NMI, from a buffer the
work fills (`$0125`-`$0127`: where, and how many rows), and the sending
counts the rows down (`A09B`). A lag that sent them left the count at 0,
and the next tick sent 256 rows, 4 KB over the screen. On a real NES
(2026-12-02) player 1's choices were missing from the shop, which turned
out to be the cartridge's CHR (below).
Now the shop's NMI finds out whether it is a tick at its start
on step 0 (`net_shop_draw`), and in a lag draws nothing either. On the
other steps finding out first made the longest pictures run past the
vblank (a test saw the picture turned on late), so there it draws as the
original, and a lag puts back the two bytes the drawing changed. The simulation's shop has no lags, so
a test made one fast tick in four a lag on one console: with the drawing
in lags the two screens differed in 645 tiles; without, in none, and the
games stayed alike.

The tests (`tests/test_lockstep.py`, `tests/test_ticks.py`) run two
consoles, each with nesp32's firmware built for this computer, with a
network between: a race for two at 10 ms and 40 ms; a car moved under one
console, which the next digest finds, with both dumps checked against
each console's RAM at that tick; the line at its rate; a console's state
before the session not in it; and one console with NMIs up to 4,000
cycles longer at random, through a whole race, its results and into the
next race, the same game at every tick.

## The game's work made quicker

The original's race already ran within some 6,000 cycles of a frame; a
session's exchange took most of that. So some of the game's own work is
done more quickly in the netplay ROM (`net/fast.inc`), with the MMC5's
room: code in the PRG RAM at `$7300`, which every bank sees, and banks 9
and 10. Each does exactly what the original's does, the same bytes to
the same places; `tests/test_cart.py` holds race 1 to the original tick
for tick, with the tiles every sprite shows.

- **The cars' pictures as code.** Each frame the race copied one car's
  picture, 64 to 128 bytes, from the ROM to `$01`-`$80` (bank 2's
  `$8036`, some 1,370 cycles), and the next NMI wrote those to the car's
  tiles in the CHR RAM (896 cycles in the vblank). `tools/fast_gen.py`
  makes every picture a routine of its own, from the player's ROM at
  build time (`lda #byte` / `sta PPUDATA`, the `sta` alone for a byte
  repeated), into banks 9 and 10 as four 16 KB pages for `$C000`. The
  race's work only notes which (`net_car_pick`); the NMI runs it
  (`net_car_tiles`): at most some 780 cycles, sooner than the 128
  writes. A shorter picture leaves the rest of the car's tiles as they
  were, where the original wrote the rest of `$01`-`$80` from an earlier
  copy: no picture's sprites use those tiles (checked in the ROM's tables).
- **The race's far calls straight.** `FAR_CALL` through the PRG RAM
  (`net_far_call`) is some 85 cycles; the race's work makes 14 a frame.
  Those 14 call sites go to routines made for each (`NET_FAR`), which
  switch the two halves and call the routine itself, some 45 cycles. They
  leave out the screen's writes, which in the race's work change nothing
  (`$5105` was `net_nt` at each in a session's race, results, shop and
  next race), and `FAR_TARGET`, which only the stub reads.
- **The scroll's row and column unrolled.** The new row of 32 tiles and
  column of 30 (bank 1's `$80AF` and `$8185`, the same code in banks 3
  and 6) were loops of 36 and 37 cycles a tile; unrolled over a chunk of
  the map at a time, 19 and 23 (`net_row`, `net_column`).
- **The cars' and the objects' sprites as code.** Bank 5 draws a layout's
  sprites from its tables at `$B527` and `$B60E`: the cars' with `$C28E`,
  some 58 cycles a sprite, and the track's objects (the pick-ups among
  them), the cars' smoke and the like with `$C10A`, some 85, each reading
  the layout's bytes through `($8A),y`. `tools/fast_gen.py` makes every
  layout, plain and mirrored, a routine with its bytes in its code: some
  42 and 61 a sprite. The cars' are in banks 11 and 12, the objects' (from
  layout 100 up, which take in all the race was seen to draw; the rest
  would not fit) in banks 13 and 14, each page for `$8000` while bank 5's
  second half stays in (`net_car_sprites`, `net_obj_sprites`). They leave
  the RAM as the original's do, and X and Y, but not A or the flags, which
  none of their callers reads: `tools/same_race.py` holds all 40 races to
  the build before, tick for tick for 2,000 ticks (races 9 and 27 but for
  a delay loop's counters, `$D491`'s `$9D`-`$9E`, caught at a different
  place once the race is over).

`make bench`, the 40 races, frames dropped in 100 in a session
(simulation; the original drops 0.4):

| | All 40 | Worst: race 20 | Race 3 | Race 35 |
|---|---|---|---|---|
| Before | 11.1 | 32.9 | 20.1 | 17.2 |
| The cars' pictures as code | 2.5 | 14.3 | 4.3 | 5.2 |
| And the far calls straight | 1.7 | 13.2 | 4.3 | 3.4 |
| And the row and column unrolled | 1.4 | 11.2 | 1.7 | 3.4 |
| And the cars' and the objects' sprites as code | 0.9 | 6.4 | 1.4 | 1.1 |
| And the digest in parts | 0.6 | 7.1 | 1.7 | 1.0 |

(A single race moves by up to 5 in 100 from one build to the next, since a
frame dropped anywhere makes it another race: only the 40 together say
much.) Measured in play (below, "Measuring the frame time"), Mesen against
a real NES, races 1 to 4: frames dropped by the game's work 1.29 in 100
before the sprites as code, 0.57 after; with 56 sprites or more on the
screen, NMIs that ran long 15.1 in 100 before, 2.8 after.

What is left of the game's work is spread over some 60 routines of 150 to
500 cycles a frame each.

The digest (`net/digest.inc`), which both consoles send one tick in 256,
was some 10,000 cycles in one tick's NMI, which dropped a frame each time
(0.27 in 100 in play). It is taken in 33 parts now, some 500 cycles each,
one a tick over the 33 ticks before the last 8, each where both consoles
come to in that tick: the race's sprite-0 wait, the shop's wait before its
split, or else the exchange. The longest NMIs of race 1's profile, 38,181
cycles before, are 31,886.

## Measuring the frame time

- `make bench`: the 40 races, the original on one console against a
  session on two, each driven by the same script (`tests/drive.py`'s
  `probe_driving`), dropped frames and the session's speed. In the
  simulation, whose timing is near the hardware's, not exact.
- `make profile PROFILE_OPTIONS="--race 20 --frames 1500 --each"`: a call
  profile of player 1's console in a session's race, routine by routine,
  over all NMIs and the long ones (`--each`: each long NMI with the track's
  place and its costly jobs), or with `--sprites 44` over the NMIs with that
  many sprites on the screen.
- `make measure`: `build/rcproam2_measure.lua`, for Mesen, in a Script
  Window of its own beside `host/mesen/nesp32.lua`, as one plays a session
  against a real NES. For each race NMI on Mesen's console: its cycles,
  whether it ran into the next frame, a catch-up, a stall or an exchange
  left out, the track's place and the sprites on the screen; to
  `measure-<time>.csv` in Mesen's `LuaScriptData/rcproam2_measure/`, each
  race's sums to the log and a `.txt` beside it. Mesen runs the game's
  code at the console's speed, so its frames are a real console's; its
  link is the bridge's, not a nesp32's. Until #118 (2026-12-05) the
  bridge's sessions ran at 21 cycles a bit, not the session's 14, so the
  figures taken before it are at the slower line ("What has been
  learned").
- `probes/run.sh attrs [RACE]` (the original), and `NETROM=1
  ROM=build/rcproam2_net.nes probes/run.sh attrs [RACE]` (the netplay ROM
  with no session, its menu's LOCAL GAME first): each race NMI's tiles
  due, the colours sent, how many of the 64 bytes of colours on the screen
  are not the game's as the picture begins, and where the last write to
  the PPU, the scroll and the picture's turning on came (line and dot),
  where the NMI reached the tiles (`$83B2`) and the netplay ROM's colours
  due, in `build/probe-attrs-RACE[-ROM]/attrs.csv`. From `$83B2` each case
  costs the same; the arrival is what varies. `LATE_SHOTS=1` saves each
  frame drawn with colours late, and the one after (`late-F.png`,
  `next-F.png`).
- `probes/run.sh chr [RACE]` (`NETROM=1 ROM=...` as for attrs): every
  write to the pattern tables, by the code that made it, in `chr.csv`;
  what besides the race's NMI writes the cars' tiles (`$0000`-`$01FF`),
  which the netplay ROM has to forget its record of them for.
- `probes/run.sh split [RACE]` (`NETROM=1 ROM=build/rcproam2_net.nes`):
  where `net_split` runs after the picture is turned on, in `split.csv`:
  line 8 or 9 is under the status bar, in the vblank is the status bar
  gone.
- `probes/run.sh ppuread [RACE]`: every read of the PPU's registers at a
  mirror (`$2008`-`$3FFF`), which no code means; `probes/run.sh chunks
  [RACE]` (`ENTRIES`, the builders' `net_row_tileN`/`net_col_tileN`
  addresses from the `.dbg`): each chunk the row and column builders read
  from past the track's table. Both `NETROM=1 ROM=...`.
- `probes/run.sh shop`, then `tools/shop_frames.py build/probe-shop-0`:
  the original's upgrades' shop in Mesen, a screenshot a frame and the
  writes that place its picture with their line and dot; the tool lists
  the frames whose whole picture changed (a jump) and how near the
  pre-render line's copy of the vertical scroll the picture was turned
  on.
- `tools/mesen_pair.py build/rcproam2_net.nes probes/session.lua` (from
  the top, with `apps/rcproam2/` before each): a session between two
  headless Mesens, one bridge between them, each at the console's frame
  rate. `SESSION_PLAY=initials` (the default, `--frames 1200`): player 1
  taps Right on the initials screen, to see how soon it takes buttons;
  `SESSION_PLAY=race` (`--frames 5000`): `probes/common.lua`'s driving,
  through race 1 to the shop, at about the session's frame 4,000. Each
  side's folder has `frames.csv` (each frame's mode, tick, stalls, lags,
  delay and the line's rate), `race.csv` (each race NMI's late colours and
  where its picture is turned on), the shop's `shop.txt` and shots for
  `tools/shop_frames.py`, and with `SESSION_TRACE=1` the shop's NMI traced
  instruction by instruction to its picture's part. Both of 2026-12-05's
  faults were found with it (the initials screen's first seconds, the
  shop's jumps).
- `tools/same_race.py BEFORE_ROM BEFORE_DBG AFTER_ROM AFTER_DBG --races
  1-40`: whether a change to the race leaves the game as it was, two
  builds with no session from the same RAM, tick for tick; with
  `--layouts`, the object layouts the race draws.
- `tools/desync_hunt.py NET_ROM NET_DBG --races 2-3 --seeds 1-12 --delay 5
  --outage-every 12000`: sessions on a bad network (datagrams late in
  bursts, the nesp32s' replies now and then slow, the consoles' clocks
  apart, outages of 1.5 to 2.9 s), the delay held, and the two games
  compared before each tick: the first tick they part at, and the bytes.
- The link, not the game: each nesp32's log (`firmware/deploy.sh watch`,
  both boards at once if both are on this computer's USB; Mesen's bridge
  in `LuaScriptData/nesp32/bridge.log`) has a line every 2 seconds with
  the delay it chose and how late the other console's buttons came
  ("network needs 1:... 2:... 3:..."), and the network's round trips.

## What has been learned

- **The trace has to finish races.** Random driving never ends one; the
  Mesen probe's steering (`tests/drive.py`, `probe_driving`) does, in some
  2,400 frames.
- **Every screen after the title loads all of the CHR RAM again**, all
  8 KB of it, before the race. So the netplay's menu, between the title
  and the initials, can load its own letters.
- **The game's RAM is all cleared at `$8813`**, but for the stack's page,
  just before the title: a session can start there from any console's
  state.
- **A delay of 3 is not worth it.** A build held at 3 (commit 4de506a,
  taken out again) dropped fewer frames in the simulation (race 1: 4.7 in
  100 against 6.4), but on a real NES (2026-12-02) its input delay was
  plainly worse and its frame rate felt little better. The session stays
  at the nesp32's advice.
- **The game's logic is in its NMI handlers**, in the race and on the
  initials screen at least, so a stall has to leave them out, not only the
  main code.
- **The race's NMI comes before the race is under way**, while the main
  code draws the track, and the original runs the race's work in each:
  as many times as the drawing takes frames. In a session those are lags.
- **A lag must not touch the buttons**, not even to clear what was newly
  pressed: one console may lag where the other does not. The main code
  waits for a tick, which reads them afresh, before it looks at them.
  But a screen's NMI that reads them before its own read (the shop's)
  sees, in its first tick after a load, the press the last tick before
  read: clear it where the screen sets up, in the main code.
- **A screen's NMI may not run in a frame**: a stall left it out, and an
  NMI that ran past the next vblank had none after it. Whatever that NMI
  sets for its frame (the shop's pattern tables and split, the race's
  status bar) is then left as the frame before ended it. The race's IRQ
  keeps its status bar; the shop now runs its NMI in a stall as a lag,
  and takes its digest before its split.
- **Nothing may hold the I flag across the race's IRQ lines** (the split,
  239): a reply late on the nesp32 (up to `NESP_TIMEOUT`, 4.15 ms) or a
  digest (10,000 cycles). The simulation's check of the status bar looks
  at its 8 lines only; a split late by 20 lines needed the split's own
  line measured.
- **The simulated console keeps no CHR banks.** The MMC5's 8x16-sprite
  rule (the background by `$512B`, one 4 KB bank for both tables) hid
  player 1's pictures on hardware and in Mesen, never in the simulation.
  When the simulation cannot see a fault, the debug ROM's dumps of the RAM
  and the nametable from hardware (`make debug`) can.
- **The status bar's IRQ must be off once the race is over**, until the
  next race's `RACE_WAIT`: the race's NMI comes once more after it, and
  turned it back on, and it came on the results' screen and in the shop
  whenever the digest let IRQs in.
- **Measure in play before cutting cycles.** The bench's scripted driving
  meets few of the crowded stretches a player does: cuts to the scroll
  (a row and a column built in different ticks, 1,000 to 1,500 cycles in
  the frames with both) moved the bench by nothing, and were dropped;
  `make measure` in a session played then showed the frames dropped go
  with the sprites on the screen (the pick-ups, the objects, the cars),
  long NMIs 0.1 to 0.5 in 100 under 40 sprites and 15 in 100 over 56, and
  the sprites as code aimed there halved the dropped frames.
- **One late frame makes the next late.** A late NMI's reply is not
  heard; the next NMI catches up first, some 3,700 cycles, which makes it
  long too: runs of late frames, one every third frame, in the crowded
  stretches. A cut that takes the frame that starts a run off takes the
  run's catch-ups with it, so it is worth more than its cycles. A stall in
  place of the catch-up lost more ticks than it saved.
- **A row or a column left for the next tick is lost** at some speeds:
  the builders look only at whether the place crossed a line since their
  mark (bit 3), so at 6 pixels a tick a second line crossed meanwhile is
  never built, and wrong tiles stay in sight until they scroll off.
- **A bank switch costs more than a few sprites save.** The objects'
  routines first saved almost nothing: most objects have a sprite or two,
  and the switch to their page and the dispatch, some 110 cycles a call,
  ate the 24 a sprite. With the routines setting what the original leaves
  in the RAM themselves and going back by one jump, they did.
- **The stalls are the Wi-Fi, not the game.** In play they were 4 in 100
  frames, five times the frames dropped: both ways, the other console's
  buttons too late for the session's delay of 2 some 4 to 6 in 100 with
  Mesen on one end, 17 to 20 with a nesp32 on each, the nesp32s then
  raising the delay to 4 or 5 all game. The Sticks' round trips burst to
  100-220 ms even idle, at no steady interval; they are on 2.4 GHz, and
  the Mac (5 GHz) was not. `docs/TODO.md`, the access point.
- **Cycle estimates run high**, by up to a half: plan on half, then
  measure.
- **The ring of the other's buttons keeps one place back.** The tick
  that carries the digests takes the buttons of the tick before it; with
  the other console 7 ticks ahead (a delay of 4 or 5, after a long stall)
  its 7th tick on came in over them, and the two consoles took that tick
  with different buttons: a desync on hardware (two Sticks at a delay of
  5, after an outage of nearly 3 s, 2026-12-04), found again with
  `tools/desync_hunt.py` (1 session in 24 with outages) and fixed in
  `net_heard_one`; `tests/test_lockstep.py` holds the ring as it was.
  The other netplay games had the same ring: fixed on branch
  `ring-keep-one-back`.
- **The simulation leaves out the sprites' DMA**, 513 cycles in each
  NMI: its NMI reaches the sprite-0 wait some 4 lines sooner than a
  console's. A digest's part there with the I flag set looked safe in it
  and on a console held the split's IRQ 2 or 3 lines: a black bar at the
  top that grew in runs 256 frames apart (2026-12-04, fixed in `cf8a919`:
  IRQs let in during the part). What runs before the split is to be
  looked at in Mesen, which `make measure`'s line and pictures do. The
  colours over the status bar's black are the original's own: sprites near
  the top, which no split hides.
- **Two ways to split must split alike.** In a session the split is made
  by the NMI after sprite 0's hit (the original's way) or by the MMC5's
  IRQ, whichever comes first: the IRQ at the end of the line 2 below
  sprite 0, the NMI 0 to 80 dots into the line after. So that line was the
  status bar's screen in some frames and the playfield's in others, even
  paused: the bar at the top flickered by a line, and the status bar's
  screen showed its colours there (the user's screenshots, `make measure`'s
  split line and dot, 2026-12-04). The NMI's split now comes 5 rounds of
  its wait sooner, where the IRQ's does (`$8407`'s count, `$0E`). And
  the IRQ must be let in wherever its line can come: held by the I flag
  after the sprite-0 wait's request (`a40e2dc`) or in FAR_CALL's return,
  which writes the screen and so cannot let it in (`8bf1fe0`:
  `net_far_early`, no screen write), it came late or was cleared by the
  NMI's split. With both, 4,329 of 4,360 splits at the IRQ's line and dot.
- **A digest can be taken in parts**, each in its own tick: the game
  differs between them, but both consoles take each at the same place in
  the same tick, so a difference still shows. The place has to be one that
  every NMI of that screen comes to: in the race not the exchange at its
  end, which a late NMI leaves out.
- **A screen whose NMI ends near the vblank's end can let the PPU's
  copy of the vertical scroll go by.** It comes at dots 280 to 304 of the
  pre-render line, and only with the picture on; turned on after, the
  picture starts where `$2006` last left the PPU's address. A session's
  work before a screen's writes (the shop's some 150 cycles) is enough.
  Writing the place whole by `$2006`, after `$2005`, costs nothing and
  makes the copy not matter (the shop, `NET_SHOP_V`). A screen that jumps
  for a frame or a few, the whole picture a few lines off, is worth this
  look first: `probes/shop.lua`'s log of the writes with their line and
  dot, and `tools/shop_frames.py`.
- **The race's NMI's deadline is its picture turned on, after the
  sprites' DMA**, not the vblank's end: the DMA's 513 cycles come between
  the last write to the PPU and `$2001`, which has to be before dot 280
  of the pre-render line. A first try at the colours sent a row and a
  column at once with both tiles due, still within the vblank by Mesen's
  log of `$2007`, and the simulated session (`tests/test_ticks.py`)
  caught the picture on past the copy in 12 frames. Log where `$2001`
  lands (`probes/attrs.lua`), and compare with the original's. The room
  for both colours came from not writing a car's picture its tiles
  already have, most of the NMI's arrival time (2026-12-06).
- **The race's NMI must not get shorter after its picture is on.** The
  sprite-0 wait after it counts on the pre-render line having cleared the
  last frame's hit; an NMI some 740 cycles lighter got there first and
  split the screen in the vblank (2026-12-06). Time saved before `$2001`
  is spent again after it. Look at the screenshots, not only a probe's
  numbers: `probes/split.lua` (where `net_split` runs).
- **Mesen's bridge ran sessions at 21 cycles a bit until #118**
  (2026-12-05). Its line model sent every reply at the link's rate, so a
  session that asked for 14 heard no reply at it, went back to 21 after
  half a second and asked again, three times: some 4 s of stalls as the
  initials screen came up, on both consoles (a real NES against Mesen too,
  in step), the buttons doing nothing, the letters not flashing, and the
  two screens a few ticks apart in the letters' colours. The rest of the
  session was at 21. Jackal did the same in Mesen; neither does with #118
  (two headless Mesens, and the user's Mesen against a real NES). Two real
  NESes were not seen to do it: a nesp32's log of such a session
  (2026-12-04) has the line at 14 from the first ask. Found by two
  headless Mesens with one bridge, paced to the console's frame rate
  (`tools/mesen_pair.py`, `probes/session.lua`), which showed what the
  simulation could not (its own `tests/wire.py` was right).

## To do

PLAN.md, "Next session", has these in order, with what to try first.

- **The split, paused** (hardware, 2026-12-05): the black bar at the top
  is steady in play now (the user: no jitter seen), and moves a pixel now
  and then while paused. `make measure` (Mesen against a real NES, `8bf1fe0`):
  in 4,329 of 4,360 frames the IRQ made the split at its line and dot;
  every IRQ came on time. The 30 others are all paused, light NMIs (some
  5,700 cycles, against 9,400 for the paused race's), whose status bar's
  screen was gone at the top (the playfield's put in by a bank switch at
  line 0, or at line 25): the original's own path, perhaps, when `$0443`
  is 1 (no status bar, no sprite-0 wait), which `net_read_pads` follows
  for the bank switches' screen (`RACE_STARTING`). To look at, if worth
  it: what the NMI is in those frames, and the original paused in Mesen.
  How it was fixed: README.md, "What has been learned" (two ways to split
  must split alike), `cf8a919`, `21d7769`, `a40e2dc`, `8bf1fe0`.
- **The game over desyncs** (hardware, once, 2026-11-30, a real NES
  against Mesen): the real console's dump puts the parting in the 255
  ticks before the continue screen of race 2. One cause found since and
  removed (2026-12-06): near a track's edge the builders of a new row or
  column read a chunk past the track's table of chunks (a map byte of
  `$FF`), at `$1FAC`, running into the PPU's registers (`$2000`-`$202B`)
  in the main code while the picture is drawn: what a console reads there
  goes by its PPU's place in the frame, a real NES and Mesen differently,
  and the tiles are in the digest. In the simulation with the bench's
  driving it happened in races 9 to 23 (some 40 to 140 ticks a race); in
  Mesen with the probes' driving never (40 races, `probes/ppuread.lua`,
  `probes/chunks.lua`), so whether players drive there is not known. The
  netplay ROM now reads such a chunk from the RAM it would mirror
  (`net/fast.inc`, the scroll's tiles). Then (2026-12-06, Mesen against
  a real NES, line 14) a whole game in a session, three races until both
  players were out, the game over and the high scores: in step all
  through (the bridge: 58 digests alike, no dump), and back to the title,
  where the session ended (the console stops asking, "session over, the
  console stopped"). Whether the stray reads were the 11-30 desync is
  not known; it has not been seen again.
- **The frame time**, what is left: in play none dropped at line 14
  (2026-12-06, `e23a8a1`, Mesen against a real NES, two runs of race 1:
  0 in 2,507 and 0 in 2,761 race frames; at 21 it was 1 in 2,675). The
  longest NMI 29,323 cycles, 457 short of a frame: the margin to keep if
  anything is added to the race. The split at its line in all race
  frames but 2; the picture on by dot 91 of the pre-render line. In the
  simulation 0.5 in 100 over the 40 races (the original 0.4), race 20 the
  worst at 3.5.
  Smaller cuts are in PLAN.md (the attributes unrolled, `$B994`, the far
  calls left), and the full-duplex link in `docs/TODO.md`.
- **The delay.** A delay held at 3 is not the answer (tried, dropped);
  what the nesp32s choose follows the Wi-Fi.

Not on the list: **the stalls**, which are all of what is lost in play
(at line 14, 2026-12-06: 79 in 2,507 race frames and 68 in 2,761, the
delay 2 to 5; at 21, 45 in 2,675). They come from the Sticks' 2.4 GHz
round trips ("What has been learned"), and the user's Wi-Fi is not one
to tune: moving the router's channel did not help for long, as the
networks around it keep changing theirs with their traffic (2026-12-06).
Dropped from this list; what the firmware could do about the access point
for every game is in `docs/TODO.md`.
- **The season's end in a session** goes back to the title, which in a
  session is not passed by: what it should do there.
- Screens the trace never reached (a game over, the high scores) for waits
  missing from `NET_WAITS`, which would leave them with no ticks, and for
  delays still counted in CPU time: played through on hardware in step
  (2026-12-06, above), not yet looked at for waits or timing.
- The patch for players (step 6), and the pull request.
