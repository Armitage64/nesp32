# NESterm: a telnet BBS terminal on a NES

A plan for NESterm, a terminal for the bulletin board systems that are
still reached by telnet, on a NES with a nesp32 on controller port 2. The
screen is 40 columns by 25 rows, as a Commodore 64's is, drawn in CHR RAM
with a font of its own, and the first BBSes it is for are the Commodore
ones, which speak PETSCII. ANSI comes later.

**Status (2026-12-11): phases 1 to 3 and colour (phase 6) built, used
with PETSCII BBSes over telnet on the MiSTer with SNAC and a StickS3,
and good there; and on a real NES with the N8 clone (2026-12-14).** On the MiSTer
(2026-12-10 and 11): C64 BBSes (RapidFire among them) called from the
settings screen, their PETSCII art right in colour, little of it
changing colour as it is drawn, at a good speed at Speed's Maximum;
"everything worked perfectly" once the board's time was cut (below).
Since 2026-12-14 an MMC5 ROM, for complex art whose last rows showed
wrong: works well on the MiSTer with SNAC and a StickS3.
80 columns (ASCII/80 and ANSI/80, in one colour) built 2026-12-14: on
the MiSTer with SNAC and a StickS3 every terminal mode worked, all four,
in everything tried (Armitage64, 2026-12-14). SSH built 2026-12-15, on
the S3 boards: a login to a server worked on a StickS3 the same day
("SSH as well as telnet"). Not yet: VT100 and the cartridge (phase 8).

### Where it stands, and next (2026-12-14)

Branch `nesterm`, pushed; no pull request yet (it needs a line in
`CHANGELOG.md` under Unreleased, and `make test` and `make test-apps
APPS=nesterm` run first). The firmware and the ROM go together: a ROM
from before the colour sprites (`2423f50`) does not read the batches of
a firmware after it.

- **Built and good on the MiSTer**: colour proper (each tile a picture
  in both planes, four held background palettes) with colour sprites
  (6 a row, 62 in all: 95.5% of lit pixels in their own colour without
  them, 99.8% with, simulated); a clear, and the settings opened or
  closed, blank the screen at once; a page after a clear held until its
  text stops coming, on a fast line only; white text on black; the
  board's work a batch cut so that replies are in time (0 to 5
  exchanges in 120 lost, from 17 to 37%).
- **The settings screen**: no demo (it is the tests' alone), no help
  line; Speed is Maximum, 300, 1200 or 2400 baud; opened while
  connected it starts on Back to the terminal; a setting Left and Right
  change shows between `<` and `>`; hints at the bottom on Connect and on
  a phone book entry (Delete takes one out). Tested on the computer and
  seen in Mesen; flashed and tried on the MiSTer only in part.
- **The board's long ticks, measured** (2026-12-11, StickS3 on the
  MiSTer with SNAC, colour art from a BBS): the copies of the console's
  state, first suspected, took about 1 ms. The time was the palettes'
  searches (background up to some 10 ms, sprites up to 15) and each
  changed line's pixels counted a tile by drawing it (up to 5). The
  searches made faster, choosing exactly as before (the old kept beside
  the new through the tests and random colour PETSCII), and the counts
  read from a table made with the fonts (`term_font_counts`): the
  slowest tick from 27 ms to some 12, exchanges lost from 0.5 in 100 to
  1 in some 4,800. Judged fast enough; what is left is in `README.md`.
- **Connect starts on a clean screen** (2026-12-13): the last call's
  screen, and its text still waiting, are no longer drawn before the new
  BBS's. Tested on the computer.
- **Colours at a Speed setting chosen from the page ahead** (2026-12-13):
  at 1200 and 2400 baud the colours changed far more than at Maximum
  (seen in Mesen); now the palettes and the sprites are chosen from the
  page the text held back will leave ("Colour proper", "A page held back
  by the Speed setting"). In Mesen it looked much better. On the board
  (StickS3 on the MiSTer with SNAC, the test BBS's pictures at Speed 2400
  and 1200, 2026-12-14): the look-ahead made again when a picture comes 2.7 to 4.9 ms,
  otherwise some 60 us; the slowest tick 17.0 ms at 2400 and 18.6 at
  1200 (16.3 at Maximum: the look-ahead and the search in one batch);
  no exchange lost or batch sent again in some 7,800 requests. Seen
  there by Armitage64: at both, the colours stayed put as each picture
  was drawn, and it all looked good. Not tried: a BBS that is itself
  slow (the test BBS sends a picture at once).
- **Complex art over the tiles, and MMC5** (2026-12-13 and 14): 12 of a
  test BBS's 16 pictures need more tiles than the two tables have, and
  their last rows showed scrambled. NESterm is now an MMC5 ROM, which ran
  32 KB of CHR RAM and its extended attributes on the N8 clone and the
  MiSTer: a tile for every place and a palette for every tile ("MMC5",
  under "Colour"). Built, and tested on the computer and py65; in Mesen
  through the bridge, calling the test BBS itself, every one of its
  pictures drawn to the bottom of the screen right; then on the MiSTer
  with SNAC and a StickS3, where it works well (Armitage64, 2026-12-14).
  On the board, its copies of the console's state (four times the size)
  lost up to 15 exchanges in 120, until only the pages of tiles a batch
  changed were copied: 1 in some 1,200 after. On the N8 clone in a real
  NES it works correctly (2026-12-14). The test ROMs are `nes/chr_test.s`.
- **Colour reproduction and the palettes' search** (2026-12-14, "Colour
  reproduction and the palettes' search", under "Colour"): a tool
  measures NESterm's colours against a C64's in VICE
  (`tools/colour_check.py`); the search made faster, choosing as before
  (on this computer 215 to some 50 us); the C64's colours mapped to the
  NES's as the eye sees them, and palettes from every colour: on the
  test BBS's 15 pictures the mean distance from the C64's colours from
  10.71 to 6.81 (Mesen's NES palette), pixels in their own colour 97.50%
  to 98.11%. Tested on the computer, and timed on the board (StickS3 on
  the MiSTer with SNAC, 2026-12-14): the search at most 11.6 ms (was
  37), the slowest tick 16.3 ms, no exchange lost in some 6,900. The
  pictures not yet looked at on the MiSTer for their colours.
- **Messages before the nesp32 answers** (2026-12-14): the ROM's own,
  drawn as TERM's batches are (groups from its font, two a frame), in
  the middle of a blank screen: `NO ANSWER FROM THE NESP32` after two
  hellos with none, `THE NESP32 NEEDS AN UPDATE` when TERM is missing or
  the hello refused, and `NESTERM NEEDS A BLUETOOTH KEYBOARD` with `PRESS
  START TO GO ON WITHOUT ONE` when KBD is missing or KBD STATE says the
  board cannot have one or none is paired (Bluetooth starting is asked
  again; one paired and asleep is no message). Start passes over the
  last, since the settings screen and art need no keyboard. Tested on
  py65 (`apps/nesterm/tests/test_rom.py`), seen in Mesen with no
  nesp32; not on a console.
- **On a real NES** (Armitage64, 2026-12-14): the MMC5 ROM on the N8
  clone (its firmware with a third-party update for MMC5), with a
  StickS3, works correctly; and NO ANSWER FROM THE NESP32
  seen on the MiSTer.
- **80 columns** (2026-12-14, "80 columns: tried, and how they are
  built", under "Stretch goals"): a test ROM of still screens showed 80
  columns of 3 pixels legible but cramped on a real NES and the MiSTer,
  the art good, and a narrower font no better; so the Terminal line is
  PETSCII/40, ASCII/40, ASCII/80 and ANSI/80, the last two in the wide
  font (CP437 in 3 by 8) in one colour. Built, tested on the computer
  and py65, and on the MiSTer with SNAC and a StickS3 (Armitage64,
  2026-12-14): all four terminal modes worked in everything tried. Not
  yet on a real NES, nor in Mesen.
- **To do**, in `README.md`, "Not done": what is left of the long
  ticks; colours that change while art scrolls, and with a BBS that is
  itself slow; 80 columns on a real NES and in Mesen; what ANSI does not
  draw yet; SSH on a board; VT100, the cartridge.
- **Speed-ups weighed and not done**: rendering off in the top border's
  lines, for a longer vblank (the most, and the most risk); the row
  crossing the split given the same tile numbers in both tables (up to
  14% of the bytes of scrolling text); a shorter sprite run (3 to 4%).
  The speed at Maximum was judged good enough.
- **For looking at the board**: `firmware/deploy.sh watch` (safe, no
  restart). TERM's line every 2 s says batches, bytes, WRITES asked,
  sent again, asked again smaller, made when asked (0 on a board now),
  lines behind and bytes waiting; `term held` says what holds text or
  keys when any wait; the link's slowest tick and reply come from the
  main loop when over 2 ms. Three lines more time TERM's own work, each
  figure the slowest since the last: `term time` its tick and its reply
  to WRITES, and their parts (keys, connection, settings screen, the
  copies of the console's state, a batch's making); `term make` what a
  batch spent most on of its making (the text put on the terminal, the
  head, the sprites planned, the sprite rows, the lines, the steps on,
  the cursor); `term head` the head's parts (setup, clears, font, and
  the colours: pixels counted, tallied, palettes searched, squares
  picked). Beside the link's slowest tick they say whether the time was
  TERM's. The MiSTer's Bluetooth keyboard sometimes fails to come back
  (`NimBLE ... status=13`), apart from NESterm. Wi-Fi short of the
  chip's own RAM logs `wifi:m f null`, up to every 100 ms. On
  2026-12-11, in one session with 1,186 of them, every BBS connected
  but sent next to nothing (theoldnet.com sent this computer 1.4 KB in
  8 s at the time); later sessions were fine, one of them with 235 and
  another with none. Not understood; the chip's own RAM free was 7.9 KB
  at the worst, 10 KB otherwise.

| Phase | What | Where it has run |
|---|---|---|
| 1 | The nesp32 drew every tile | the computer, py65, Mesen, a real NES (too slow, out of order) |
| 1b | The console draws the characters, four at a time | the computer, py65, Mesen, the MiSTer |
| 2 | The terminal in PETSCII, telnet and raw TCP, the settings screen and phone book | the computer, Mesen (the bridge has a real socket), the MiSTer with a real BBS |
| 3 | PETSCII's two character sets, drawn for 6 by 8 | py65 (every code of each font), Mesen, the MiSTer with a BBS's art |
| 6 | Colour, version 1: a colour a square of 16 by 16 | the computer, Mesen, the MiSTer (not good enough) |
| 6 | Colour proper, steps 1 and 2: up to 3 colours a square and 12 a screen | the computer, py65, Mesen, the MiSTer (good) |
| 6 | Colour sprites: the colours a square's palette lacks | the computer, py65, Mesen, the MiSTer (good) |
| 6 | Colour proper, step 3: the fallback for a screen over a table's tiles | not built: the MMC5 in its place |
| 6 | The MMC5: a page of tiles for each 4 ring rows, a palette for each place | the computer, py65, Mesen, the MiSTer, a real NES (N8 clone) |
| 7 | 80 columns: ASCII/80 and ANSI/80, the wide font in one colour | the computer, py65, the MiSTer with a StickS3 (the font alone, a test ROM, on a real NES too) |

## What has been learned

What the building and the trying showed, that the plan did not foresee or
had wrong. Each is in its place below too.

- **Try the font on a television before building the terminal**
  (2026-12-14): a test ROM of still screens (`make wide-test`, drawn on
  the computer from the fonts) answered in one sitting, on a real NES by
  composite and the MiSTer by RGB, what the plan said only a television
  could: 80 columns of 3 pixels can be read, cramped; 60 of 4 are
  comfortable; the art is good at 80. It cost an afternoon, and no
  firmware.
- **At 3 pixels a character, letters touch, and a narrower font does not
  help.** Only about a third of the letters (C, E, F, i, l, r, s, t and
  the like) can be drawn in 2 pixels with a gap; the rest need all 3 for
  a hole or two stems, so a narrow font gave gaps here and there, and
  read no better on the television. Line drawing and blocks are another
  matter: they are meant to touch, and look right at 3 pixels.
- **80 or nothing**: a width the BBSes do not have (60 or 64, panned over
  80) was comfortable to read and not wanted. So 80 columns is the
  Terminal line's choice, with the emulation (ASCII/80, ANSI/80), and the
  settings screen stays at 40, where it is easy to read.
- **One colour at 80 columns costs the board little**: no palettes to
  choose and no colour sprites, which were most of its time with
  PETSCII's colour. The screen's layout did not change at all (the same
  ring, pages and 3 tiles a group); only the group grew, to 8 characters.
- **ANSI's colours on one colour: light the brighter of the two.** A
  cell's text is lit if its foreground is the brighter, reversed if its
  background is, so text is never lost on its own background (a status
  bar of black on cyan comes out reversed), and a cell of one colour is
  solid or blank by how bright it is. The colours are kept in the cells,
  for colour later.
- **A character in the last column waits for the next to wrap** (as
  VT100's does): art exactly 80 wide with CR LF after each line would
  otherwise have a blank line after each.

- **What is copied whole grows with what it copies** (2026-12-14): the
  board copies the console's state in every tick and every reply, to
  take a lost batch back. At 39 KB with the MMC5's 8 pages, the copies
  took 4 to 6 ms and the console's replies came late: up to 15
  exchanges in 120 lost. Each page now has a stamp, new when any of its
  tiles changes, and a copy takes only the pages whose stamps differ.
- **A speed-up is checked against the code it replaces, byte for byte**:
  the page copies were run beside whole copies on the same scenario
  (3,400 exchanges, a quarter of the replies lost, every page touched),
  and every reply was the same. No test before had the board's ticks
  making batches ahead; one has now.

- **Complex art needs more tiles than NROM has** (2026-12-13): 12 of a
  test BBS's 16 C64 pictures needed more than the two pattern tables'
  504 tiles for the text, at any split (the Christmas picture 506, Fly
  Agaric 550), and their last 5 to 10 rows showed scrambled on the
  MiSTer. The plan's fallback would have cost them colour. An MMC5's
  extended attributes give each place its own page of tiles and its
  own palette: every picture fits, and more of it is in its own colour
  (94.5% of lit pixels against 88.2% by square, the 16 pictures, no
  sprites, the computer only).
- **Tell the terminal from the drawing with a real C64.** The same
  pictures printed by VICE's C64 left its screen memory byte for byte
  what TERM's terminal had, so the fault was the tiles, not PETSCII:
  found in an hour where reading the art by eye would not have.
- **Flash cartridges do not run every mapper as the header asks; try
  them first.** A test ROM for each (`nes/chr_test.s`: 32 banks of 1 KB
  written, all of them, then each read back, a square each, green or
  red) on the Everdrive N8 clone: MMC3 only 8 KB of CHR RAM, whatever
  the NES 2.0 header asks, and writes to its CHR ROM stopped; MMC1 4 KB,
  RAMBO-1 and TxSROM worse; UNROM 512 not run; MMC5 (and its extended
  attributes), FME-7 (and its IRQ) and Action 53 all 32 KB. The MiSTer
  gave MMC3, MMC5 and FME-7 their 32 KB. Mesen gives every one what the
  header asks, so it cannot say.
- **ExRAM takes no writes in the vblank** in its extended attributes'
  mode (a write there writes 0), on the N8 clone, the MiSTer and Mesen
  alike; while the frame is drawn it does. So the palettes are written
  in the top border's lines, after the vblank that draws the tiles, and
  show with them.
- **A page fixed to each ring row** keeps ExRAM's pages from ever
  changing: only palettes do, and no place shows another page's tile for
  a frame. A row keeps its page as the text scrolls, so nothing crosses
  anything, and the split, sprite 0's mark and the crossing row all went.

- **The board's time is the console's** (2026-12-11): the nesp32's link
  task answers the console and runs the services' ticks too, and the
  console waits a few milliseconds for a reply. Work that took 85 us a
  tick on the computer took 10 to 28 ms on a StickS3 (its state in
  PSRAM), and a third of the busy screens' exchanges were lost. What
  fixed it: no batch made while the console waits (made ahead in the
  tick; "nothing new" otherwise); each line's pixels counted once and
  kept; nothing looked at again that has not changed. Measure on the
  board (the watch line's counts) before believing the computer's
  times; and log from another task, never the link's.
- **Whatever a lost batch changed must go back with it.** When the
  line being typed was last drawn was kept outside the console's state;
  a lost batch left it as drawn, and the line waited, again and again,
  for up to 50 s on the MiSTer.
- **Colours chosen as a page comes change as it comes.** A BBS sends a
  page in pieces; palettes chosen from its first lines were chosen again
  as the rest came, and the drawn text changed colour. Holding the page
  until its text stops coming helps only on a line faster than the
  console draws; on a slow one (2400 baud) it held to its limit and
  drew a third of the page anyway. Sprites lessen how often palettes
  must change, but most of what is left is the art scrolling.
- **A model is not the firmware.** A Python model of the colours said
  sprites would change fewer pixels; the firmware's own code, measured,
  changed about as many. Fixed palettes looked better than adaptive
  until chosen from one BBS and measured on another. Measure the real
  code, on data it was not tuned on.
- **No Speed above what the console draws**: it draws some 120 to 370
  characters a second, 1200 to 3600 baud's worth; 9600 could only slow
  it (its pages trickled in and their colours were chosen again), and is
  gone.

- **The link cannot carry tiles** (phase 1, on a real NES): about 11
  bytes a character kept up with 1200 baud and no more. The console
  drawing the characters from codes, 1 byte each, is what makes it fast
  (phase 1b, "How fast").
- **Draw in the text's order, or not at all.** A batch that put the
  cursor's line first starved the lines above it: on hardware they were
  cut to their first characters. One that jumped to the newest screen
  when the console was a screen behind showed, on the MiSTer, a blank
  screen at each page's bottom. Now the console draws its lines top to
  bottom and scrolls only once they are drawn, and what it cannot yet
  show waits on the nesp32 (8 KB), and past that at the BBS, held back by
  TCP's own window, as a slow modem would hold it: nothing is skipped.
- **Full lines cost twice** (NROM, before the MMC5): a line that scrolls
  past the split is drawn again in the top pattern table, so text full to the 40th column tops out
  at some 450 characters a second. Short lines cost less. That is plenty:
  480 a second looked good on the MiSTer.
- **My cycle estimates are wrong, the optimistic way**: a group drawn
  took 990 cycles where I said 450; a wide group of 8 (2026-12-14) some
  2,700 where I said 1,000 to 1,300. Measured on py65 and in Mesen before
  trusting any.
- **Rows n and n + 15 share tile numbers, in crossed planes** (version 1
  of colour, NROM): the
  nesp32's copy of the console must follow each tile and plane, not each
  group, or a character comes out wrong (the ROM's tests found it).
- **The sprites' DMA goes first in the NMI**, then the batch's writes: 4
  groups end some 350 cycles before the vblank does; 5 end too near it.
- **Reading controller 1 pulses the line to the nesp32**, which its UART
  takes for a noise byte, as Weather's ROM already does: harmless, done at
  the NMI's end, long before the exchange.
- **PETSCII's character set is the BBS's to choose.** A C64 starts in
  upper case and graphics, and the BBS sends `$0E` or `$8E`; `$08` locks
  only the keyboard's own change of set, not those codes. Taken as a lock
  of both, with a setting to start in lower case, it put a BBS's art in
  the wrong set on the MiSTer: letters where its graphics should be. A
  C64 terminal has no such setting, and NESterm now has none either.
- **The positioning that looked wrong** on the MiSTer before the PETSCII
  fonts looked right once they were in: art read with one sign for every
  graphic, and in the wrong set, is hard to read for where things are.
  Its cause was not otherwise found; the bridge keeps what a BBS sends
  (`term-in.bin`) for if it comes back.
- **The C64's graphics fit 6 pixels**, at a cost: halves are 3, quarters
  and three eighths 2, and two pairs of its thin lines are the same column
  here. A BBS's art drawn with them looked right on the MiSTer.
- **Colours must be the whole screen's, and held**: two palettes for
  each plane's squares, each plane choosing its own two colours, made a
  chessboard of one colour; chosen afresh as each line came, they made
  the lines already drawn flash. One pair for the screen, kept until a
  colour has more than twice the pixels of one in it, shows two colours
  steadily, a third as the nearer.
- **A change of font redraws the screen**, about a second, where a C64
  changes at once: the tiles hold the characters drawn, not their codes.
- **lwIP has its own `tcp_close` and `tcp_recv`**: the board's TCP code is
  `client.c`, its functions `client_*`, or the firmware does not link.

## What it needs

- **A Bluetooth keyboard, paired with a StickS3** (or another ESP32-S3
  board whose KBD can have one). There is no on-screen keyboard, and the
  StickC Plus2, which has no KBD, is not supported: the ROM says so and
  goes no further.
- **A flash cartridge or emulator that runs an MMC5 with 32 KB of CHR
  RAM** (mapper 5, as the NES 2.0 header asks) and its extended
  attributes: the Everdrive N8 clone and the MiSTer do ("MMC5", under
  "Colour"). Until 2026-12-14, mapper 0 with 8 KB of CHR RAM. NESterm is
  a ROM of its own; whether it goes on nesp32's cartridge is not decided
  (below, "The cartridge, later").
- **Wi-Fi**, set up as for every other program, with nesp32's Setup.

## Context

### Why 40 columns needs CHR RAM

40 characters across 256 pixels leaves 6.4 pixels each, so the characters
are 6 by 8. 40 by 25 of them is 240 by 200 pixels, 30 by 25 tiles. Four
characters share three tiles, so no tile holds one character, and the
tiles have to be drawn as the text changes: they cannot come from CHR ROM.

The screen needs 750 different tiles, and the background has 256 at a
time. Two things together make room for them in 8 KB of CHR RAM:

- **Two pictures in a tile.** A tile has two bit planes. Each holds a
  picture of its own, of one bit a pixel, and the palette chooses which is
  seen: a palette with colours 1 and 3 the text's and 2 the background's
  shows plane 0, and one with 2 and 3 the text's shows plane 1. A
  palette goes with a square of 16 by 16 pixels (two tiles by two), so
  each such square shows one plane. That is 512 one-colour tiles in a
  pattern table.
- **A split.** The top 10 rows of text are drawn from the first pattern
  table and the bottom 15 from the second, changed at a fixed line by a
  write to PPUCTRL after sprite 0's hit. This is Gallery's split
  (`apps/gallery/nes/viewer.inc` on the `image-viewer` branch), which ran
  on a real NES, with the nesp32 working out the delay from the hit to the
  write so that it lands in the hblank on an NTSC console and a PAL one.

Two pattern tables of 512 such tiles each hold 1024, more than the 750
needed, with room for the blank tile, the marks sprite 0 hits, and the
sprites' tiles.

The split is needed whatever the mapper: the PPU fetches background tiles
from one 4 KB table at a time. A mapper's scanline IRQ would not help,
because the link's routines count cycles and cannot be interrupted, so the
split is at a fixed line that the frame's work is planned around.

(Since 2026-12-14 NESterm is an MMC5 ROM, whose extended attributes give
each place its own 4 KB page: no split, and no two pictures in a tile.
"MMC5", under "Colour".)

### Who does what

The nesp32 does everything that takes memory or thought; the console draws
the characters, which the link is too slow to carry as tiles.

- **The nesp32**: the TCP connection and telnet, the terminal (PETSCII,
  later ANSI), the 40 by 25 screen of characters and colours, the screen's
  layout (the scroll, the palettes, the attributes), the lines that have
  left the screen, a screen's worth, and a copy of what the console shows:
  which group of four characters each of its tiles holds, in each plane.
- **The console**: it asks, once a frame, for the next batch. A batch is
  groups of four characters' codes, which the console draws into three
  tiles each from its own fonts, and writes to the PPU; and the screen's
  other writes (the palette, the attributes, the scroll, the cursor),
  which it writes as they come. It does the split.
- **The keyboard's keys go straight from KBD to the connection**, on the
  nesp32. They never cross the link, so typing costs the link nothing.

In phase 1 the nesp32 drew the tiles too, and sent them: about 11 bytes
for a character, where its code is about one.

**The console's screen follows the nesp32's; it is never told what
happened.** The nesp32 compares the screen it has with its copy of what
the console shows, and sends what closes the gap. When text comes faster
than the console can draw it, the console shows it in its order, as a
slower terminal would, every line of it, never skipping ahead: the text
waits on the nesp32 until the console is ready for it (below, "How
fast"). A lost reply is
asked for again and changes nothing. A console that drops out and comes
back is sent the whole screen. This is how NESpedia's lines already work.

## The screen

As it is now (2026-12-14, the MMC5; "MMC5", under "Colour"):

```text
 nametable rows (a ring of 30, scrolled by the hardware)
   2 rows    border, blank (overscan)
  25 rows    text, each ring row's tiles from its own page: its row over 4
   3 rows    border, blank (overscan)
 columns: 1 border tile, 30 tiles of text (240 pixels), 1 border tile
 ExRAM: each place's page (fixed) and palette (the nesp32's)
```

Scrolling and groups are as below; the tiles are the nesp32's to hand
out, from the row's page, and there is no split, no mark and no
chessboard. What follows is phase 1b's screen, on NROM, kept for how it
came to be.

```text
 nametable rows (a ring of 30, scrolled by the hardware, as NESpedia's)
   2 rows    border, blank (overscan)
  10 rows    text rows 1-10, tiles from pattern table 0
   ── split: PPUCTRL changes to pattern table 1 after sprite 0's hit
  15 rows    text rows 11-25, tiles from pattern table 1
   3 rows    border, blank (overscan)
 columns: 1 border tile, 30 tiles of text (240 pixels), 1 border tile
```

- **Scrolling is the hardware's.** The nametable is a ring of 30 rows, 25
  of text and 5 of border. Line n of the terminal is always in ring row
  (n + 2) % 30, and a line scrolled is one more row of scroll: the row
  that leaves the top has its names cleared (it is a border row now), and
  a border row, already blank, becomes the new bottom line.
- **A row of text is 10 groups of four characters**, and a group is
  three tiles, 24 pixels: four characters of 6 share them exactly, and no
  tile is shared between two groups. A group is the console's unit of
  drawing: given its four codes it draws all three tiles and writes their
  three names, in one vblank, so a group's characters appear together and
  whole.
- **Every ring row has 15 tile numbers of its own, the same in both
  pattern tables**, and each of its 30 tiles is always the same number and
  plane. So there is no choosing of tiles: a row's names are its own
  numbers, or 0 (the blank tile) for a group never drawn, and they never
  change when the screen scrolls. The console works out a tile's number
  and plane from the ring row and the column, from two small tables. Rows n and n + 15 share numbers, so no table
  may show more than 15 rows, nor the top one the row crossing into it
  beside its own: the split may be after text row 10 to 14.
- **The split stays at the same line on the screen.** So when the screen
  scrolls, the row that crosses it, from the bottom table into the top
  one, has its groups drawn first in the top table, where its numbers are
  free; then one batch clears the names of the row leaving the top and
  moves the scroll, in one vblank. Its names do not change. The nesp32
  sends only the groups the row has drawn, marked for the top table: a
  group with its names still 0 would show the bottom table's old tiles if
  its names were written while the row is still below the split. That is
  some 44 bytes for a full row, a frame or two of the link, where phase 1
  sent up to 240 bytes of tiles.
- **The split is after text row 10**, the earliest it can be: the
  exchange is made after it, and the earlier it is, the longer the
  exchange may be (below).
- **Sprite 0 hits a mark in the border column**, in every row, at the
  bottom left of its tile: only the row at the split has it on sprite 0's
  line. The mark is lit in the plane its square's palette does not show,
  so it is the background's colour, and nothing moves when the screen
  scrolls.
- **The attributes are a chessboard**: squares of 16 by 16 show plane 0
  and plane 1 by turns, and never change.
- **The cursor** is a sprite, blinked by the console, placed where the
  nesp32 says. A sprite at 6 pixels' steps costs nothing in tiles.

### What a frame does

| When | What |
|---|---|
| vblank | the sprites' DMA; then the last batch's writes, from the console's page: the groups' tiles (each row's page's banks set at `$0000` first) and names, and the other writes; then the scroll and PPUCTRL |
| the top border | that batch's places' palettes into ExRAM, once the MMC5 says the frame has begun |
| then | the batch before is drawn: each group's tiles made from the font into the buffer, the other writes copied there, its ExRAM bytes kept |
| after it | one exchange: the request, and a batch of up to 36 bytes |

(Until 2026-12-14, on NROM, the drawing was before the split, PPUCTRL
changed at sprite 0's hit, and the exchange came after it.)

So a batch is drawn a frame after it comes, and written in the vblank
after that: one frame later than in phase 1, 16 ms. It has to be: the
next exchange, after the next split, uses the reply's buffer again, and
the vblank has no time to draw in.

**The exchange is after the split**, so that one that runs late is cut
off by the next NMI, as the link's library does, and costs only itself:
before it, a late reply would make the split late, and the screen wrong
for a frame. A batch that did not come is asked for again smaller (20
bytes), and the nesp32 remakes it to fit (`docs/PROTOCOL.md`, TERM).

### How fast

**Phase 1, the nesp32 drawing.** Measured on the simulated console against
the firmware's code over the simulated line, with the nesp32 answering in
0.2 ms, and with 36 bytes a batch:

- **A whole screen drawn afresh**: 124 frames, about 2 seconds.
- **Text as it comes**: 120 characters a second (1200 baud) keeps up. 240
  (2400 baud) does not: after ten seconds of it the screen was 70 frames
  behind, and caught up once the text stopped. A character costs about 11
  bytes of tiles (four characters in three tiles), and a frame carries 36.
- **The batch's size**: 36 bytes keeps one batch a frame with the nesp32
  answering in up to 1 ms; 40 only up to 0.2 ms (frames to a whole
  screen, by bytes a batch and the nesp32's time to answer):

| Bytes | 0.2 ms | 0.5 ms | 1 ms | 2 ms |
|---|---|---|---|---|
| 30 | 191 | 191 | 191 | 211 |
| 36 | 141 | 141 | 141 | 281 |
| 40 | 131 | 251 | 251 | never |
| 44 | 211 | 211 | 211 | never |

  (Before batches lost were remade smaller: "never" is a batch too long
  for the frame asked for again and again. These figures are from before
  a batch's tiles were sent as runs of a row's block, which made them
  shorter.)

**On a real NES** (a StickS3, 2026-12-09) the demo ran, with two faults,
both of the nesp32 drawing:

- **A row's characters came out of order**, some later ones before earlier
  ones. A character is in two tiles, and each tile shows only once its
  name is written; batches end part way through a row, so a character
  showed when the last of its tiles and names had come.
- **At the demo's faster speeds the lines were cut short**, to their first
  5 to 7 characters. Behind the text, the nesp32 moves the scroll first
  and fills the rows in after, and each line scrolled costs up to 240
  bytes; with the text still coming the scroll took all the link, and a
  row went up the screen with what it had when it was the bottom one.

How long a real nesp32 takes to answer is still to be measured.

**Phase 1b, the console drawing**, measured on the simulated console
against the firmware's code over the simulated line, the nesp32 answering
in 0.2 ms, 36 bytes and 4 groups a batch (`WORK`, below); not yet on a
real NES:

- **The vblank**: a group's writes, three tiles of 8 bytes at three
  addresses and their three names, unrolled, are some 310 cycles; so is a
  row's names cleared (a fill of 30). With the sprites' DMA first, a batch
  of 4 had its last write 1920 cycles into the vblank's 2273, and in
  Mesen on the vblank's line 17 of 20. 5 a batch ended at 2186, 87 cycles
  short of the end: too near to try first on hardware (`make WORK=5`
  builds it).
- **Drawing**: some 990 cycles a group (my estimate was 450), with tables
  for the shifts and a font with the reversed characters in it; 4 groups
  and the rest of a batch in at most 3953 cycles, well inside the
  13,000 between the NMI and the split.
- **The link**: a group is 4 bytes, and a run of them 4 more: a batch of
  36 bytes holds 8, so the vblank, not the link, is what limits it.
- **Text as it comes**: 360 characters a second (3600 baud) keeps up,
  within 2 frames after ten seconds of it; 480 does not. Lines full to
  the 40th column are the costly ones: a line is 10 groups to draw, then
  10 again when it crosses the split into the top table (the plan had this
  as some 44 bytes, which it is, and forgot that it is 10 groups of the
  vblank), and 1 to clear it as it leaves: 21 of the vblank's 4 a frame,
  or some 450 characters a second. Short lines and spaces cost less: a
  group of four spaces with no names costs nothing.
- **A whole screen drawn afresh**: 66 frames, about a second (phase 1:
  124).
- **Behind the text**, the console showed in Mesen what phase 1 did on a
  real NES: lines cut short. The cursor's line went first in each batch,
  and at 16 characters a frame it took all of it, so the lines above it
  were never finished while the text came. Now the console shows the text
  in its order: its screen's lines top to bottom, and one line on only
  once all are drawn; the nesp32 keeps a screen's worth of lines that
  have left its own screen for it. At first, further behind than that,
  the console cleared its screen and jumped to the newest; on the MiSTer
  with SNAC at 960 a second that was the screen going blank at the
  bottom of each page and starting again at the top. Now it never skips:
  text goes into the terminal only as far as the lines kept for the
  console reach, and waits on the nesp32 before it (8 KB; a connection
  will read no more than there is room for, and leave the rest to TCP).
  In Mesen at 960 a second, a minute of it, the console stayed some 25
  lines behind with some 260 bytes waiting (the demo types no further
  ahead), and scrolled a line at a time, every line whole but the one
  being drawn.
- **Faster still, if wanted**, in the order I would try them: the
  sprites' DMA only when a sprite changes (some 500 cycles, a group and a
  half, in a frame where the cursor has not moved); the bottom border's
  24 lines with rendering off, timed by sprite overflow, for the NMI's
  writes (some 2700 cycles, 8 groups, and a change to how the frame is
  laid out); a second exchange before the split.

## The console draws the characters (phase 1b)

- **A group run**: `$C2`, the ring row with the table in its top bit,
  the first group, how many, then four codes for each. A code is a
  character of the font, with bit 7 for reversed: a C64's screen codes.
  The console says in its request how many groups its vblank takes
  (`WORK`: 4), and other writes count against it too, a copy 1 for each 16
  bytes and a fill 1 for each 32.
- **The console draws a group** into three tiles, a byte at a time for
  each of 8 rows, from the four characters' rows of 6 pixels (in bits 7
  to 2): the first tile is the first character and the second's first 2
  pixels, the second tile the rest of the second and the third's first
  4, the third the rest of the third and the fourth. Shifts by 2, 4 and
  6 come from tables of 256 bytes. The font has each character twice,
  the second reversed, so a code's bit 7 is only which of them.
- **Each tile goes to its number and plane** in the table the run names;
  the other plane is not touched. The group's three names are written
  too: its tiles' numbers.
- **The fonts are the console's**, in its ROM: the two PETSCII sets of 128
  characters of 6 by 8, and an ASCII one for the settings screen and the
  ASCII terminal, 2 KB each with their reversed (6 KB: the ROM has 9 KB
  left of 16). `tools/font.py` makes them into the ROM's binary from the
  text in `fonts/`, and draws them to a PNG (`make fonts`). A change of
  font is a run of its own, `$C3` and the font (`TERM_FONT_*`), before the
  groups it is for: a change of PETSCII's set (`$0E`, `$8E`), or the
  settings screen opened or closed. Every tile drawn is then stale in the
  nesp32's copy, and drawn again as its line comes: about a second for a
  full screen. The firmware keeps no font.
- **The other runs stay as they are**: copies, copies down a column and
  fills to the PPU (the palette, the attributes, the marks, a row's names
  cleared as it leaves), the scroll and the cursor. The console copies
  them into its buffer as it draws, in the batch's order, so that a
  line's scroll still goes in the same vblank as the row it clears.
- **RAM**: a page for the batch drawn, a group 36 bytes of it. The
  console keeps no copy of the text.
- **The nesp32's copy** of the console is, for each tile of the text in
  each table and plane, which group's codes it has drawn and which of the
  group's three tiles it is (4.5 KB), and which groups have their names;
  with a whole one from before each batch, in place of phase 1's log of
  what a batch changed, for remaking a batch smaller. Not by group: rows n
  and n + 15 share tile numbers, but for an even n in crossed planes, so a
  group drawn in one changes parts of two groups of the other. (Kept by
  group at first, it left a wrong character on the screen in the ROM's
  tests.)
- **What stays**: the screen's layout, the split, the ring and its fixed
  tile numbers, WRITES and its batch numbers, the tests' model of the PPU
  and their check of the picture against the text drawn straight from the
  font. The model draws groups as the console does.
- **What it gives up**: a font changed is a new ROM, not new firmware; and
  80 columns needs a second way of drawing, eight characters of 3 in three
  tiles (below).

## The firmware: the TERM service

`firmware/components/nesp_services/term.c`, service `$18` (`$17` is
Gallery's COMMONS, on its unmerged branch). WRITES and its runs are in
`docs/PROTOCOL.md`; a STATE op, for what went wrong, comes with phase 2,
and the controller's buttons come in WRITES's request with the settings
screen (below).

- **WRITES** carries the number of the last batch the console made, the
  room it has, and (from phase 1b) the most groups its vblank takes, and
  is answered with the next. One the console did not hear is asked for
  again, and sent again, or made again smaller if less room is asked for,
  so a batch is never applied twice or skipped. A batch is runs: groups
  of four characters' codes (phase 1b), copies to the PPU's address space
  (the palette, the attributes, the nametable), copies down a nametable
  column, fills, the scroll, the cursor and the character set.
- **The order of a batch is the nesp32's care**: the console's lines top
  to bottom, the row crossing the split drawn in the top table before the
  scroll moves, and the scroll with the clearing of the row that leaves.
- **The console never skips ahead.** What comes waits on the nesp32 (8
  KB) and goes into the terminal only while the console is no more than
  the screen's worth of lines kept for it behind. The connection reads
  from its socket only as much as there is room for, so a BBS faster than
  the console is held back by TCP, as by a slow modem.
- **The settings screen and its phone book are drawn by the nesp32
  too** (below, "The settings screen"). The ROM does not know which
  screen it shows.
- **Telnet**: a socket from lwIP, IAC read and answered. The nesp32 asks
  for binary mode both ways (PETSCII uses all 256 bytes, and a `$FF` it
  sends is doubled), says WILL NAWS with 40 by 25, and takes the server's
  ECHO and SUPPRESS-GO-AHEAD. An entry can be a raw TCP connection
  instead, for BBSes that run on one and are confused by telnet's
  questions.
- **PETSCII**: the codes a C64's screen editor obeys: the 16 colours,
  cursor up, down, left and right, HOME, CLR, DEL, INST, RVS ON and OFF,
  the change between the two character sets (`$0E`, `$8E`), and `$0D`/
  `$8D`. Characters wrap at the 40th column and the screen scrolls at the
  25th row, as on a C64. A connection starts in upper case and graphics,
  as a C64 does, and the BBS changes the set when it wants: there is no
  setting for it. The lock (`$08`, `$09`) is of the keyboard's change of
  set alone (Shift and Commodore), as on a C64: `$0E` and `$8E` change it
  all the same. (Taken at first as a lock of both, with lower case to
  start in, it left a BBS's art in the wrong set on the MiSTer: letters in
  place of its graphics, 2026-12-10.)
- **The fonts are the console's** (from phase 1b; in phase 1 they were
  the nesp32's): two sets of 128 glyphs of 6 by 8, upper case with
  graphics and lower case with upper case, and their reverse made from
  them. They are drawn for nesp32, not copied from the
  C64's character ROM, which is Commodore's. The graphics characters
  (blocks, eighths, lines, checkers) are made for 8 pixels, and each
  needs a choice of how it looks in 6. A tool draws the fonts to a PNG to
  look at, and keeps them in the repository as text.
- **Memory**: the screen of characters (1000 cells of a character and a
  colour), a screen's worth of lines before it, the copy of what the
  console shows (some 4.5 KB and two of it from phase 1b; 8 KB of tiles
  and 1 KB of nametable in phase 1), the settings and the phone book, and
  the socket's buffers: a few KB, in PSRAM on a StickS3.

### The keyboard

KBD's characters, with Ctrl and Alt (as KEYS_ALL has them for Family
BASIC), are made into what a C64's keyboard would send. Alt stands for the
Commodore key.

| Keyboard | PETSCII |
|---|---|
| a letter | its capital code, `$41`-`$5A` (a small letter on the screen in the lower-case set) |
| Shift and a letter | `$C1`-`$DA` (a capital, or a graphic in the other set) |
| Alt and a letter | the graphic on the front left of a C64's key, as the Commodore key gives it (a table: they are not in the letters' order) |
| Enter | RETURN, `$0D` |
| Backspace | DEL, `$14`; Insert is INST, `$94` |
| the arrows | cursor up `$91`, down `$11`, left `$9D`, right `$1D` |
| Home; Shift and Home | HOME `$13`; CLR `$93` |
| Escape | RUN/STOP, `$03` |
| F1, F3, F5, F7 | `$85`, `$86`, `$87`, `$88` |
| F2, F4, F6, F8 | `$89`, `$8A`, `$8B`, `$8C` |
| Ctrl and 1 to 8 | the colours, as on a C64 (`$90`, `$05`, `$1C`, `$9F`, `$9C`, `$1E`, `$1F`, `$9E`) |
| Alt and 1 to 8 | the other eight (`$81`, `$95`-`$9B`) |
| Ctrl and 9; Ctrl and 0 | RVS ON `$12`; RVS OFF `$92` |
| Ctrl and Escape | the settings screen (not sent); Select on the controller too |

ASCII and PETSCII swap the case of letters; the table is what a C64
sends, which is what a C64 BBS expects. The table is the nesp32's own,
made from KBD's codes inside the firmware (KEYS_ALL's: F1 to F7 are
`$01`-`$07` there and F8 `$0E`), not from characters sent to the console.

In ASCII and ANSI, Backspace sends DEL (`$7F`), as xterm and Linux's
console do: it is Linux's erase character, and BBSes take it as they
take BS, which Ctrl and H sends. Delete sends DEL in ASCII and VT220's
`ESC [3~` in ANSI. Echoed on the screen, DEL is a step back. A setting
for Backspace's code was planned and dropped (2026-12-15). Backspace
sent BS at first, and over telnet to Linux it showed as `^H`.

## The settings screen (phase 2, and growing)

Before NESterm enters the terminal it shows its settings, and they can be
changed during a connection without ending it: from 40 columns to 80
while connected to a BBS, say, and back to the BBS's screen. Built in
phase 2: host, port, protocol (telnet, raw TCP), terminal (PETSCII, and
plain ASCII until VT100), the display speed, echo, what Enter sends, the
phone book, and Select or Ctrl and Escape to it and back. The rest of the
lines below come with their phases. There is no character set line: a
BBS chooses PETSCII's set ("What has been learned").

- **How it is reached**: it is the first screen after the hello; and from
  the terminal, Select on the controller or Ctrl and Escape on the
  keyboard. Neither is sent to the server. The ROM reads controller 1 and
  sends its buttons with each WRITES (a fourth byte in the request); KBD's
  keys are already the nesp32's.
- **How it is used**: the keyboard, or the controller for what needs no
  typing: up and down choose a line, left and right change its value, A
  does a line's action, B or Select leave without connecting. Host names
  and the like need the keyboard (there is no on-screen keyboard).
- **What it is**: one 40 by 25 screen drawn by the nesp32, in groups as
  the terminal is, always at 40 columns (readable on composite whatever
  the terminal's width). Its lines:

| Setting | Values | Changed while connected |
|---|---|---|
| Host | a name or an address, typed | for the next connection |
| Port | 1 to 65535; 23 for telnet, 22 for SSH unless changed | for the next connection |
| Protocol | telnet, SSH, or raw TCP (for BBSes confused by telnet's questions) | for the next connection |
| Terminal | PETSCII/40, ASCII/40, ASCII/80, ANSI/80: the emulation and the width together | at once |
| Display speed | as fast as the console draws, or 300, 1200, 2400, 9600 baud | at once |
| Local echo | on or off (for servers that do not echo) | at once |
| Enter sends | CR, or CR and LF | at once |

  Its actions: **Connect** (or **Hang up** and **Back to the terminal**
  during a connection), **Save to the phone book**, and the phone book
  itself, a list of saved entries below the settings. Choosing an entry
  fills in its settings. A line whose phase is not built yet (SSH, ANSI,
  VT100, 80 columns) is not shown until it is.
- **The phone book** keeps, for each BBS, a name and its connection's
  settings (host, port, protocol, user name, emulation, columns, and an
  SSH server's key once trusted). The display speed, colours
  and keys are NESterm's own, for every connection. All of it is kept
  over power-off, through the hal, as Bluesky's favorites are.
- **A connection goes on while the screen is up.** The text that comes
  waits on the nesp32 and TCP holds the rest, as for a console behind; the
  session's keepalives (telnet's NOP, SSH's) go on, so only a BBS that
  hangs up on a caller who types nothing for minutes would notice. On
  leaving, the console is drawn the terminal's screen afresh (about a
  second) and the text goes on from where it stopped: nothing is skipped.
- **Changing the columns while connected**: the terminal's screen keeps
  its text at the new width (from 40 to 80, its lines with 40 blank
  columns after them; from 80 to 40, the first 40 of each), and the
  server is told the new size (telnet's NAWS, SSH's window-change), so
  that one that redraws on it does. One that does not looks right from
  its next screen.
- **Changing the emulation while connected**: the interpreter changes
  from the next byte, with its font; the screen stays as it was drawn.
  The server is told the terminal type again where it asks (telnet's
  TTYPE).
- **The display speed** is a cap on how fast received text goes into the
  terminal, for art and animations made for a modem's pace. The fastest
  is what the console draws: some 450 characters a second of lines full
  to the edge, more of short ones (above, "How fast").
- **What it needs of the ROM**: the controller's buttons in WRITES, and
  for 80 columns its second way of drawing (below). The fonts of every
  emulation are in the ROM (PETSCII's two sets, CP437 for ANSI, ASCII
  with DEC's line drawing for VT100, each 2 KB at 40 columns and their 80
  column ones), which is more than NROM-128's 16 KB holds: NROM-256's 32
  KB, still mapper 0.
- **It grows with the phases**: it comes with phase 2 for host, port,
  telnet, PETSCII and the display speed, and each later phase adds its
  line (below, "Phases").

## The ROM (`apps/nesterm`, `build/nesterm.nes`)

Mapper 0, NROM-128 (16 KB: the fonts and the tables for drawing are some
4 KB), with 8 KB of CHR RAM and vertical mirroring, as Gallery's is. Its
parts:

- the link's library (`nes/lib`), and a hello that asks for TERM and KBD;
- the fonts, and the drawing of groups (phase 1b);
- what it shows before the nesp32 takes over: `NO ANSWER FROM THE NESP32`,
  `THE NESP32 NEEDS AN UPDATE`, `NESTERM NEEDS A BLUETOOTH KEYBOARD` (KBD
  says this board cannot have one, or none is paired), drawn from its own
  font as groups are;
- the frame above: the vblank's writes from the buffer, the drawing of
  the batch before, Gallery's split, the exchange, the cursor sprite.

Every screen past those is the nesp32's.

## Phases

1. **The screen, with nothing behind it.** Built as TERM's drawing half
   in the firmware, not a stub, with a demo text it types and the
   Bluetooth keyboard's keys, and the ROM. Tested on the computer
   (`tests/test_term.py`: the batches applied to a model of the PPU, its
   picture checked pixel by pixel against the text drawn straight from
   the font, with batches lost and remade), on py65 (`apps/nesterm/tests`:
   the same, and every write in the vblank, the split in the hblank), and
   in Mesen through the bridge, and on a real NES. Too slow (above, "How
   fast").
   - **Phase 1b: the console draws the characters** (above). Built, and
     tested on the computer and py65 (the ROM's drawing byte for byte
     against the model, for every code, in both tables and both layouts
     of planes; a line's characters only ever its start; text faster than
     the console, whole and in order, never skipping) and in Mesen at
     240 to 960 a second. Tried on the MiSTer with SNAC and a StickS3
     (2026-12-10): it drew and scrolled smoothly, 480 a second plenty
     fast; at 960 the screen went blank at each page's bottom and started
     at the top. With the jump taken out, 960 showed right on the MiSTer
     the same day. Not yet tried on a real NES. Left from phase 1 for it too: the nesp32's real time to answer, the messages before the
     nesp32 answers, and the screen at 80 columns, for the stretch goal
     below.
2. **TERM's terminal**: telnet and the PETSCII interpreter, tested on
   the computer against a stand-in BBS (`tests/term_bbs.py`), with the
   settings screen (above) and its phone book. Built, in three steps:
   - **The terminal in PETSCII**: built. What a C64's screen editor does
     with each byte (the two sets and their lock, RVS, the cursor's
     moves, HOME, CLR, DEL, INST, RETURN; the colours kept, not yet
     shown), the terminal's cells a C64's screen codes, and the
     keyboard's keys as a C64's (the table above). (Until the PETSCII
     fonts the nesp32 sent each screen code as the ASCII font's.) An
     ASCII emulation (CR, LF,
     BS, FF) stays, for the tests' plain terminal. Tested on the computer
     (`tests/test_term_petscii.py`), and the demo, now typed in PETSCII,
     in Mesen.
   - **Telnet**: built. A TCP connection in the hal (`tcp_*`: on the
     board `firmware/main/client.c`, a task on lwIP that reads from the
     socket only while its 4 KB ring has room; on the computer, buffers
     the tests fill and empty). Telnet (`telnet.c`): binary both ways
     asked for, NAWS 40 by 25 offered, TTYPE `PETSCII`, ECHO and SGA
     taken, everything else refused, each option answered only when it
     changes; CR NUL outside binary; IAC doubled. Raw TCP as well. The
     connection's news on the screen (CONNECTING TO, CONNECTED, NO SUCH
     HOST, NO ANSWER, DISCONNECTED, HUNG UP); the keys go to the server,
     as a C64's, with no echo of their own. What comes is read only as far
     as the terminal has room, so a server faster than the console waits
     at its end. Tested on the computer against a stand-in BBS in the
     tests (`tests/term_bbs.py`, `tests/test_term_telnet.py`: the
     negotiation, a server that answers everything not looping, 17 KB at
     once all shown); the board's code built, not yet run, since nothing
     calls a BBS until the settings screen. A stand-in on a real socket,
     for Mesen, is phase 4's.
   - **The settings screen and the phone book**: built. Host, port,
     protocol (telnet, raw TCP), terminal (PETSCII, and ASCII, plain, in
     place of VT100 until it comes), the
     display speed (as fast as the console draws, 300, 1200, 2400, 9600
     baud), echo, and what Enter sends; Connect or Hang up, Back to the
     terminal, Save to the phone book, Demo text; six entries in the
     book. Kept over power-off in the NVS, as Bluesky's favorites are.
     The ROM reads controller 1 at the end of its NMI and sends it as
     WRITES's fourth byte; Select, or Ctrl and Escape, opens and closes
     it. While it shows the terminal takes nothing: the text waits, the
     connection stays up, and nothing is skipped. Not yet: the colours,
     and Backspace's code. Tested on the computer
     (`tests/test_term_menu.py`), and its look in Mesen.
   - **Tried on the MiSTer with SNAC and a StickS3** (2026-12-10): a
     40-column PETSCII BBS over telnet, drawn smoothly and quickly; Select
     opened the settings screen and the session went on after it. Its
     art showed with no colour and no graphics then (phases 3 and 6), and
     its positioning looked wrong, until the fonts ("What has been
     learned").
3. **The fonts**: both sets of 6 by 8 PETSCII, drawn and looked at.
   Built (2026-12-10): `fonts/petscii-upper.txt` and `petscii-lower.txt`,
   by screen code. The letters, digits and signs are the ASCII font's;
   the graphics are drawn for 6 pixels, not copied from the C64's
   character ROM: a half is 3 pixels across, a quarter and three eighths
   2, an eighth 1; the lines are 1 pixel, in column 2 and row 3, where
   they meet; the C64's thin lines at eight heights and places are at
   eight rows and six columns, so two pairs of its across are the same
   here. The console draws from the font a `$C3` run names; the ROM's
   tests draw every code of each font byte for byte as the model does,
   and the demo has a box of graphics, looked at in Mesen. On the
   MiSTer with SNAC (2026-12-10) a BBS's art first showed letters in
   places, from the character set's lock taken wrongly ("What has been
   learned"); with that put right, its art looked right.
4. **Together in Mesen**, through the bridge, which runs the firmware's
   services on the computer and uses its keyboard as the Bluetooth one:
   the settings screen, and a real C64 BBS over telnet. The bridge's
   socket for it is built (2026-12-10), tested against a socket of the
   tests' own; what a BBS sent on the last connection is kept as
   `term-in.bin` in the bridge's data folder. Not yet used with a real
   BBS in Mesen.
5. **On hardware**: a StickS3 and a Bluetooth keyboard, on a real NES and
   on the MiSTer, with a flash cartridge that has CHR RAM. The MiSTer with
   SNAC done for phases 1b to 3 (2026-12-10); a real NES only for phase
   1.
6. **Colour** (below): version 1 built, a colour a square.
7. **ANSI and VT100** (below), each a line of the settings screen's
   Emulation.
8. **On the cartridge** (below).
9. **Stretch goals**: 80 columns, and SSH (below), each a line of the
   settings screen: Columns, and Protocol and Key.

## Colour (phase 6)

The NES has four background palettes of three colours, and the
background's colour, and each square of 16 by 16 pixels takes one palette.
That is 13 colours on the screen at most, and a square is two and two
thirds characters by two rows. A C64 colours each character with any of
16. No mapper on a flash cartridge changes that much (MMC5 colours each
tile, still from four palettes).

- **Version 1 is one colour a square at most**: with two pictures in a
  tile, a palette is the text's colour and the background's, so there are
  four colours of text on the screen, one for each square, and PETSCII's
  colours are taken to the nearest of them that the nesp32 chose.
  **Built (2026-12-10)**, and it is less than that: a square's palette
  must show its own plane (the chessboard of planes), so two palettes
  serve the squares of plane 0 and two those of plane 1, and a square has
  the two colours of its plane to choose from. A line of text crosses
  squares of both planes by turns, so both planes have the same two: the
  screen shows two text colours, and a third or fourth as the nearer of
  those. How the nesp32 chooses: it keeps each character's colour, counts
  the lit pixels by colour on the console's screen as it is to be, keeps
  the two colours it has while they are on the screen, and gives a place
  up only to a colour with more than twice the pixels of the one there
  (and 32 more); each square takes its colour or the nearer of the two
  (by a C64's RGB). At first each plane had its own two, the most used in
  its squares, chosen afresh each batch: on the MiSTer (2026-12-10) a
  picture in three colours showed one of them as two, square by square,
  a chessboard, and lines already drawn changed colour, flashing, as
  more came. The tests have both now. A square is two lines high, so two lines of different colours
  share one. The writes are the palettes' and the attributes' that
  differ, before the batch's groups; the ROM is unchanged. The C64's
  colours as the NES's: black `$0F`, white `$30`, red `$16`, cyan `$2C`,
  purple `$14`, green `$1A`, blue `$12`, yellow `$28`, orange `$27`,
  brown `$17`, light red `$26`, dark grey `$2D`, grey `$00`, light green
  `$2A`, light blue `$21`, light grey `$10`; the background stays the
  NES's dark blue `$02`. Tested on the computer
  (`tests/test_term_colour.py`), and the demo, now partly in colour, in
  Mesen; not yet on hardware, and its cost to the nesp32's time to answer
  not measured on a board.
- **What it should look like**: PETSCII's text in colour (menus, prompts,
  headings) right, on PETSCII's one background, which is the NES's own.
  Art dense with colour close, but rounded to its square's palette.
- **Version 1 was not good enough** (on the MiSTer, 2026-12-10): two
  colours to a screen makes PETSCII art look wrong. Colour proper is
  next, designed below and measured before any of it is built.

### Colour proper: the design

**Each tile of the text a picture of its own, in both planes: each pixel
its character's colour, as its square's palette has it.** A square of 16
by 16 then shows up to three colours, and the screen up to twelve (four
palettes of three). What it costs is tiles: no longer two pictures to a
tile, so 750 places on the screen for 2 x 253 tiles. What pays for it is
that places alike share a tile.

**Measured** (`tools/colour_budget.py`, on what two BBSes sent,
2026-12-10: TheOldNet.com's art, ten screens, kept by the bridge as
`term-in.bin`; RapidFire, a C*Base BBS on an Ultimate 64, logged in as a
guest by a script on this computer: its logon art, graffiti wall, main
menu, system information, statistics and top users, thirteen screens;
and a screen made up of the plan's own words, every line a colour of its
own, the worst case for text):

| | TheOldNet, ten screens | RapidFire, thirteen | Dense text, every line its colour |
|---|---|---|---|
| Colours on a screen | 6 to 10 | 5 to 15 | 8 |
| Squares of two or more colours | 6 to 69 of 208 | 4 to 85 of 208 | 188 of 208 |
| Lit pixels in their own colour: four palettes of three, chosen greedily | 93 to 100% | 89 to 99% | 89% |
| The same, one colour a square at best (version 1 had two to a screen) | 75 to 92% | 61 to 85% | 56% |
| Tiles, split after text row 10 (top table, bottom; 253 and 251 to have) | at most 202 and 178 | at most 199 and 204 | 239 and 315 |
| The same, split after row 13 | at most 223 and 148 | at most 212 and 143 | 301 and 249 |

The tiles are counted as the PPU holds them: by each pixel's index in its
square's palette, not its colour, so that the same letters in two colours
are one tile when each is its palette's colour 1 (counted by colour, the
dense screen needed 279 and 360). So:

- **Art and menus fit, with room**: on both BBSes, at most 202 of the
  top table's 253 and 204 of the bottom's 251, at the split as it is.
  RapidFire's menus, in many colours a line, fit as its art does.
- **Dense text in many colours does not**: some 550 tiles where there are
  504, at whatever split. It needs the fallback below. Text in one colour
  a region, as most BBS menus are, falls between the two.

**The parts:**

- **Tiles are the nesp32's to hand out**, no longer fixed to the ring
  row: in each pattern table, a tile for each picture on the screen in
  that table, those alike held once (counted by how many places show
  them), tile 0 the blank. The nametable's names become the nesp32's to
  write, a row's with its groups. Scrolling still moves no row's names but
  the crossing row's, which is drawn in the top table as now, from tiles
  it has there or new ones; the row leaving the top gives its back. Rows n
  and n + 15 no longer share anything, so the split may go after any row.
- **The palettes are the screen's, held**: four of three colours, chosen
  greedily (each the three colours that show the most pixels right), and
  held as version 1's are, a palette changed only when one is no longer
  used or another would show more than twice the pixels: a change of a
  palette changes the colour of every square that has it at once, and a
  square moved to another palette must have its tiles drawn again (their
  indices change). Measured, greedy shows 89 to 100% of the pixels right.
- **The console draws a group in both planes**: a group run says, for
  each of its three tiles, the tile's number and its two characters'
  indices (1 to 3) in its square's palette, and whether to draw it (a
  tile the table has already is only named). A character crossing two
  squares may have two indices, one in each. Drawing is twice the bytes:
  16 a tile, where now 8. So the vblank takes some 2 groups of new tiles a
  frame where it takes 4 now, and text in a colour draws at about half
  today's speed, some 225 characters a second of full lines (my estimate,
  to be measured: they have run high). Tiles a table has already cost
  only their names. Text in one colour could keep today's speed only by
  keeping two pictures to a tile, which is the fallback below.
- **The fallback, when a table has too few tiles**: rows of squares (two
  lines) go back to two pictures a tile, one colour a square, starting
  with those that lose least colour, until the table has enough. Those
  rows need two of the four palettes, one for each plane as version 1
  has them, so a screen with any such rows has two palettes of three for
  the rest: six colours, not twelve.
- **The nesp32's copy of the console** becomes each table's tiles (each
  tile's picture and how many places show it), each place's name, and the
  palettes and attributes: some 10 KB, where now 4.5 KB.

**The work, in order**, each step tested as the phases before were:

1. The nesp32's side alone, with the tests' model of the PPU drawing the
   new group run: tiles handed out and shared, palettes chosen and held,
   the picture checked pixel by pixel against the text drawn in its
   colours. The tool's figures again, from the firmware's own choices.
2. The ROM: the group run in both planes, its cycles counted against the
   vblank on py65 and in Mesen; `WORK` measured again.
3. The fallback, for screens over the tiles.
4. The MiSTer and a real NES, with the BBS whose art version 1 showed
   wrong.

**Decided** (Armitage64, 2026-12-10): half the speed for text in colour
is fine; the fallback is for screens over the tiles only, not for speed.
A second BBS's screens (RapidFire, above) were measured before building.

**Steps 1 and 2 built** (2026-12-10; the computer and py65 only, not yet
Mesen or hardware):

- **The nesp32 draws each tile too**, from the console's fonts (as C,
  `term_font.h`, made by `tools/font.py --c`), to know which places are
  alike: tiles are shared by picture, a table's tiles found or free
  handed out, and a tile no place names still found by its picture.
- **The row crossing the split** has its tiles drawn in the top table
  without names; its names go to the console in pieces, which it keeps
  (`$C5`), and a step (`$C4`) writes them, clears the row leaving the
  top and moves the mark. Sending the names with the step instead took a
  whole batch of 36 bytes, so after a lost exchange, when the console
  asks for 20, the screen never scrolled again (the slow nesp32's test).
- **The mark sprite 0 hits** can no longer be lit in a plane its square
  does not show: every plane shows. It is in the split's row alone, moved
  by each step, and sprite 0 is in front of it in palette 1, the
  background's colour.
- **A palette no square needs is kept** until another set takes its
  place, rather than emptied: emptied, a blank screen lost its light blue.
- **Speed**, on py65, the line simulated: 240 characters a second of a
  BBS's lines kept up (4 frames behind at the end, as at 120); 360 did
  not (95 frames behind after 2205 characters), where before colour it
  did. A screen of all different characters drew in 162 frames, where
  it took 66. Text in one colour shares tiles well, so this is nearer two
  thirds of the speed before than the half estimated.
- **The vblank**: `WORK` is now in tiles drawn, 8 a batch; the NMI's
  writes ended at most 2009 cycles into the vblank's 2273 (1920 before).
  Drawing a batch took at most 4640 cycles of the 13,000 before the split.
- **RapidFire's thirteen screens**, replayed through the firmware and the
  tests' model of the console (which the ROM matches byte for byte): 87
  to 99% of lit pixels in their own colour, as the measuring tool said
  (89 to 99%).
- **The nesp32's time to make a batch**, which the console waits for
  in its exchange: on this computer (the firmware's C, through Python,
  some 31 µs of it Python's), RapidFire's capture took 62 µs a batch at
  the median and 186 µs at most, once lines not changed since they were
  drawn are passed over and the palettes' search scores each candidate
  once a square. An ESP32-S3 is many times slower, and the screen's copy
  (38 KB) is in its PSRAM: to be measured on the board. A slow answer
  costs frames, not the picture (the slow nesp32's test, at 3 ms).
- **On the MiSTer** (2026-12-10, a StickS3), three faults, fixed on the
  computer and not yet tried again there:
  - **A clear drew the new text over the old**, a line at a time from
    the top, and the old changed colour first (the palettes went to the
    new screen's colours). Now a clear is shown first: once the console
    shows the line that was at the top at the clear, every row's names
    are cleared, before the colours change and before what came after it
    is drawn.
  - **Ctrl-Escape's settings screen did not show**, though it was open.
    The next batch is now made ahead, in the tick a board gives the
    services after each reply, and WRITES only sends it; made again only
    if the console asks for less than it was made for. After that
    Ctrl-Escape worked on the MiSTer with a Bluetooth keyboard, and not
    in Mesen: there the settings screen, closed and opened again with
    nothing in it changed, was not drawn at all (it was marked to be
    drawn only when its text changed). Fixed, and seen in Mesen.
  - **The background is black**, not a C64's blue, as asked, and the
    text starts white (as asked, since light blue is dim on black). A
    C64's black text does not show on it.
  - **PETSCII screens changed colour as they were drawn.** A BBS sends a
    page in pieces (RapidFire's first: 512 bytes, then 484 bytes 137 ms
    later), and the console began at the first: the palettes were chosen
    from the page's first lines, drawn, and chosen again as the rest
    came, the drawn text taking the new colours until its tiles were
    drawn again. Now, after a clear, the clear is shown at once and the
    page is held until its text has stopped coming for 15 frames, or 90
    at most; then its colours are chosen from all of it. Pixels that
    changed from one colour to another while RapidFire's captured
    screens were drawn, fed 120 bytes a frame, frames that scroll left
    out, without the hold and with it: 18,393 and 875; 20,718 and 456;
    28,221 and 713; 9,620 and 9,046; 34,704 and 34,052. What is left in
    the last two is the palettes chosen again as art longer than the
    screen scrolls: one change, then some 20 frames while the tiles that
    had the old palette are drawn again. In the simulation only.
    Held only on a line faster than the console draws: over 8 bytes a
    frame in the 32 frames before the clear (480 a second). At 2400 baud
    (4 a frame) the hold ran to its 90 frames every time and then drew a
    third of the page, and changed about as many pixels as no hold.
- **The Plus2 has no PSRAM**: its 38 KB come from internal RAM, if it
  has them; not tried.
- **Not yet: the fallback.** A screen over a table's tiles leaves the
  places that found none showing what they had. Text in one colour fits
  (a screen of the plan's words, every line full: 193 and 232 tiles), but
  text in many colours a line does not, and NESterm's own demo, with its
  lines in four colours, is such a screen.

### More colour, and colours that hold: sprites (measured, not built)

What a page in colour could have beyond the four palettes, and whether it
could also end the colours changing while a page comes (the hold above
helps only when a page comes faster than the console draws it). Measured
2026-12-10 on the computer only, with scripts that model the console
rather than run the firmware: on RapidFire's captures and the other
BBS's, some 45 screens.

- **Sprites as colour patches**: the four sprite palettes are 12 more
  colours. Each 8 by 8 tile of text whose square's palette shows it worst
  gets a sprite over it, in the sprite palette that shows most of the
  rest; 6 a text row (a scanline has 8, the cursor and sprite 0 may take
  two). Each sprite is a tile of its own, which the tables are short of
  already; that is not counted below, nor the ROM's work (the sprites
  moved with each scroll, OAM written when they change).
- **Whole screens, each known before it is drawn**: the lit pixels shown
  in their own colour.

  | | the other BBS | RapidFire |
  |---|---|---|
  | Adaptive palettes, as now | 98.0% | 97.1% |
  | Fixed palettes, no sprites | 87.5% | 81.6% |
  | Fixed palettes, 6 sprites a row | 96.5% | 91.5% |
  | Fixed palettes, any number of sprites | 97.1% | 92.9% |
  | Adaptive palettes, 6 sprites a row | 100.0% | 99.8% |

  Fixed palettes (8 of 3 is 24 places, more than a C64's 15 colours
  besides black) would never be chosen again, so nothing drawn would
  change colour and no page need be held; chosen from one BBS's screens
  and measured on the other's (chosen from both, they measured 98.0%, a
  fit to the test), they show less than adaptive palettes, and best with
  each colour once in the background palettes. Adaptive palettes with
  sprites show nearly all.
- **As a page comes, at 2400 baud** (4 bytes a frame; the console drawing
  6 characters a frame, a full screen in 162 frames as measured): pixels
  already drawn that changed colour, the frames they changed in, and the
  share in their own colour at each page's end, on seven captures:

  | | pixels changed | frames | own colour |
  |---|---|---|---|
  | Adaptive, held after a clear (as now) | 353 to 1,937 | 8 to 24 | 96.1 to 98.6% |
  | The same, not held | 364 to 4,227 | 9 to 43 | 95.6 to 98.6% |
  | Adaptive palettes and sprites | 42 to 746 | 4 to 43 | 98.5 to 100% |
  | Mixed: nothing drawn may change colour | 28 to 645 | 1 to 5 | 88.1 to 96.9% |

  In the mixed scheme a palette keeps the colours drawn pixels show
  through it, a square with text drawn keeps its palette, and a drawn
  sprite its place; a new colour takes a free place or a sprite, else
  shows as the nearest colour there is. What still changes is pixels
  shown as a nearest colour, becoming their own when a free place takes
  it. Choosing afresh once the line has been quiet 15 frames helps only
  the page the line stops on (rf1: 92.3% to 99.9%): at 2400 baud a BBS
  sends page after page with no pause between.
- **At RapidFire's pace** (120 bytes a frame) the model finds next to no
  change with any of them, where the firmware itself, measured with the
  console's own drawing, changed thousands of pixels without the hold
  (above): the model is not good enough there, and is not used for it.
- **So**: adaptive palettes with sprites would give nearly every pixel its
  colour and change fewer drawn pixels than now, at either speed, but not
  none; holding every drawn colour costs too much colour.
- **Decided** (Armitage64, 2026-12-10): adaptive palettes with sprites,
  the page held after a clear only on a fast line.

**Built** (2026-12-10; the computer, py65 and one look in Mesen, not yet
on hardware):

- **The runs**: `SPRITE` (`$C6`: a slot and its OAM bytes) and
  `SPRITES_OFF` (`$C7`), taken into the console's sprites as the batch is
  drawn, before the split, so that the next vblank's copy shows them with
  the batch's writes. A step moves the colour sprites up a row and hides
  those that leave the text, on the console and in the nesp32's copy
  alike, for no bytes. The ROM's own test checks its sprites against the
  model through sprite runs, steps and a `SPRITES_OFF`.
- **The sprite palettes**: the cursor is now colour 3 of the first, which
  leaves it two colours; sprite 0's dot is colour 1 of the second, which
  leaves it two; the other two have three: ten colours, not the twelve
  measured above.
- **Choosing** as measured: the pixels each tile's square's palette lacks;
  the sprite palettes by the background's rule, except that a palette a
  sprite shows in is never changed (when one was, every sprite in it
  changed colour at once: rf5 at 2400 baud, 27,003 pixels changed, then
  12,349); then the tiles that gain most, those that have one first, up
  to 6 a row and 62 in all, at least 4 pixels each.
- **Sent** row by row, before the row's own tiles, so that pixels come in
  their colour and not the nearest first; and a sprite is put only over a
  tile not yet drawn, or in place of one it had. A tile drawn without one
  (no tile free, or no slot) does not gain one later, which would change
  its colour. Its tile is had only while the second table keeps 8 free
  for the text.
- **Measured** (the firmware's own code, on this computer): lit pixels
  in their own colour, each screen once drawn, on seven captures: 95.5%
  without sprites, 99.1% with (the worst screen 79.4% and 94.3%). Pixels
  drawn that changed colour, RapidFire's captures:

  | | 120 bytes a frame, held | 4 bytes a frame (2400 baud) |
  |---|---|---|
  | rf2 | 875, then 308 | 12,318, then 11,447 |
  | rf3 | 9,046, then 6,555 | |
  | the first screen | 456, then 9,034 | 18,403, then 22,795 |
  | rf4 | 713, then 982 | 20,803, then 21,853 |
  | rf5 | 34,052, then 33,092 | 11,961, then 12,349 |

  So about as many changes as before, not fewer as the model said: most
  are the background palettes chosen again as the text scrolls (the first
  screen's 9,034 is one such, at its first step, which the sprites' bytes
  moved to a worse moment), which sprites do not touch.
- **Not yet**: on hardware; the time the choosing takes on a board; the
  background palettes' choosing knowing that sprites can show what they
  lack.
- **On the MiSTer** (2026-12-11): colour good, and little enough of it
  changing; drawing noticeably slower; and the old screen showed while
  the new was drawn, after a clear and when the settings were opened or
  closed. In the simulation, a clear wiped the old rows a few a batch (5
  frames), and the settings had no clear at all (the old screen showed
  for 43 frames opening them and 107 closing). Now a clear, and the
  settings opened or closed (a wipe), blank the screen in one vblank: the
  background palettes the background's colour and the sprites hidden;
  the names are cleared unseen, and the palettes come back, chosen
  afresh, with the new screen. Only the frame of the key itself shows the
  old screen now (simulation). The palettes cost a clear 18 bytes more.
- **Where a batch's bytes go**, RapidFire's session replayed: the text's
  groups 42.5%; the row crossing the split, drawn again in the top table
  at each step, 32.3%, and its names sent ahead, 13.7%; the sprites'
  tiles 3.7% and their places 3.4%; the rest 4.4%. Making a batch on this
  computer: median 83 us, the most 239 us (62 and 186 before sprites).
- **The StickS3's log on the MiSTer** (2026-12-11, a BBS, Speed "As fast
  as it draws"): 36 to 50 batches a second at the busiest, and in most
  readings the console had caught up; in the two still behind, 42 and 71
  batches in 2 s, where Mesen has 120. Lost or late replies, perhaps;
  not shown. The watch line now says WRITES asked, batches sent again,
  asked again smaller, and made when asked; not yet on the board.
- **Speed set**: 9600 lets 960 bytes a second through, steadily; it is
  slower than none (RapidFire's screens sent at once: 352 frames for
  rf3, 211 with none) because a page coming over seconds has its colours
  chosen again as it comes, and its lines drawn again (text groups 4,326
  bytes, 7,018 at 9600; palettes and attributes 331, 1,191). Holding the
  page by when text reaches the screen, not the network, was tried and
  was no faster (rf2 300 frames, 227 without), the waiting and the
  drawing one after the other: not kept. At 2400 the cursor's line was
  drawn again with each character, three times the bytes (20,567 for
  rf3, 6,552 sent at once); now at most every 6 frames (12,647), and no
  slower, the line being the limit there. Equivalent speed of the
  console (simulation, before sprites): a page after a clear some 370
  characters a second, text in one colour scrolling 240 to 300, in
  colour 120 to 150: 1200 to 3600 baud.
- **The board's time, found and cut** (2026-12-11, the StickS3 on the
  MiSTer, a BBS): the link task runs the services' ticks too, and the
  log (now the link's slowest tick and reply when over 2 ms) had TERM's
  ticks up to 19.5 ms, a reply made in up to 19.9 ms, and the setup
  ROM's link test a slowest reply of 26.9 ms; on busy screens 17 to 37%
  of the exchanges were lost. Each batch counted every pixel of the
  screen twice and hashed some 7 KB to know what had changed: now each
  shown line's counts are kept until its text changes, and the keys
  come from their stamps; a row's sprites are not looked at again while
  nothing of them changes; and on a board (a tick since the last
  request) no batch is made while the console waits: one made ahead
  that does not fit what it asks is made again in the next tick, and it
  is told nothing new. A first try of that left the line being typed
  undrawn for up to 50 s (when it was last drawn was not taken back
  with a lost batch); fixed. Then (2026-12-11, the same): replies made
  in 0.9 to 1.6 ms; 0 to 3 exchanges in 120 lost, the busiest windows
  none or one, 96 batches and 2,800 bytes in 2 s (2,000 to 2,600
  before; Mesen some 3,600); lines and typing as they should be. Ticks
  still take up to 28 ms now and then, and a request in one waits: the
  palettes' choosing and the tiles' search, split over ticks, next. The
  log also says, when text or keys wait, what holds them. Then timed on
  the board (the same day, "Where it stands"): the palettes' searches
  and the pixels' counting made faster, choosing and counting exactly as
  before, the slowest tick down to some 12 ms; not split over ticks.
- **A page held back by the Speed setting** (2026-12-13): at 1200 and
  2400 baud the BBS's page came at network speed and waited on the
  nesp32, going to the terminal 2 to 4 characters a frame. The hold
  after a clear ends when the network is quiet, so it ended with little
  of the page on the terminal, and the palettes were chosen from its
  first lines and again as the rest went. Now, while text waits and the
  console shows the terminal's screen, the nesp32 plays the waiting text
  over a copy of the terminal (`look_ahead` in `term.c`), as far as the
  next clear, scroll or change of character set, and the background
  palettes and the sprites' palettes and places are chosen from that
  page; the lines are still drawn from the terminal as it is. Made again
  only when a clear, a scroll, a wipe or new text after it changes it:
  4 to 59 times a capture, at most 28 us each on this computer (on the
  StickS3, 2.7 to 4.9 ms when a picture comes, 2026-12-14). 6 KB
  more of the screen's memory (78 to 84 KB). Pixels drawn that changed
  colour, RapidFire's captures, the BBS sending at once (simulation):

  | | Maximum | 1200, before | after | 2400, before | after |
  |---|---|---|---|---|---|
  | rf2 | 524 | 13,506 | 556 | 11,529 | 556 |
  | rapidfire-3k | 124 | 23,431 | 404 | 28,654 | 1,460 |
  | rf4-3k | 846 | 19,317 | 750 | 18,914 | 499 |
  | rf5-3k | 124 | 36,491 | 8,092 | 43,462 | 7,308 |

  Background palettes alone from the page ahead left a tile drawn in
  its nearest colour and changed when a sprite palette took its colour
  later: the sprites are planned from it too. What is left is mostly art
  longer than the screen, which scrolls and ends the look-ahead; the
  whole captures, art scrolling on, change as much at Maximum (rf4
  302,100 pixels; 280,447 at 2400). A BBS that is itself slow (fed 4
  bytes a frame at Maximum) leaves nothing waiting to look at, and
  changes exactly as before (rf2 11,083, rf5-3k 40,662).

### MMC5: a tile for every place, a palette for every tile (built)

**Why.** Complex art showed its last 5 to 10 rows scrambled on the
MiSTer (2026-12-13, a test BBS of 16 C64 pictures). TERM's screen was
right: fed the same pictures, its characters and colours were byte for
byte those VICE's C64 printed. The tiles were not: 12 of the 16 need
more than a table holds (the Christmas picture 166 and 340, where the
tables have 253 and 251; Fly Agaric 550 in all, where both have 504), at
any split, and the places that find no tile show what they had (step 3's
fallback, not built). The fallback would cost colour, a colour a square
in the rows it takes. Armitage64 chose fidelity, even at the price of a
mapper and a cartridge of NESterm's own (2026-12-13).

**What the flash cartridges give**, measured with `nes/chr_test.s`
(`make chr-test`: a ROM for each mapper that writes 32 banks of 1 KB of
CHR RAM, all of them, then reads each back, and shows a square for each,
green or red), 2026-12-13 and 14:

| Mapper | Everdrive N8 clone (a real NES) | MiSTer | Mesen |
|---|---|---|---|
| 4, MMC3, 32 KB of CHR RAM asked for | 8 KB | 32 KB, the IRQ's switch | 32 KB, the IRQ's switch |
| 4, MMC3, 32 KB of CHR ROM written to | not written | | not written |
| 30, UNROM 512 | not run | | 32 KB |
| 5, MMC5 | 32 KB, extended attributes | 32 KB, extended attributes | 32 KB, extended attributes |
| 69, Sunsoft FME-7 | 32 KB, the IRQ's switch | 32 KB, the IRQ's switch | 32 KB, the IRQ's switch |
| 28, Action 53 | 32 KB | | 32 KB |
| 1, MMC1 | 4 KB | | 32 KB |
| 64, RAMBO-1 | some banks | | 32 KB |
| 118, TxSROM | 1 KB | | 32 KB |

The N8 clone's mappers are those its SD card has: 0, 1, 2, 4, 5, 9, 19,
22, 24, 28, 32, 33, 64, 65, 69 and 118.

**MMC5's extended attributes** (ExRAM in mode 1): each place of the
nametable has a byte of ExRAM, its 4 KB page of tiles (6 bits) and its
palette (2). With 32 KB of CHR RAM that is 8 pages, 2,048 tiles, for the
text's 750 places, and a palette for each tile of 8 by 8 where now each
square of 16 by 16 has one. So:

- **No screen is over the tiles**: every place can have a tile of its
  own. The fallback is not needed, and the split goes: no sprite 0, no
  mark, no row crossing it as text scrolls, no table for each half. The
  link's routines are not interrupted, as no IRQ is needed.
- **More colour.** Four palettes of three still, but each tile takes
  its own. Lit pixels in their own colour, the 16 pictures, four greedy
  palettes and no sprites (`colour_budget.py`'s search, a palette a
  square and a palette a tile; the computer only): 88.2% a square,
  94.5% a tile; the Christmas picture 86.3% and 95.1%, Girl Power Up
  70.9% and 85.7%. The colour sprites add to either.
- **ExRAM takes writes only while the screen is drawn**, in mode 1: a
  write in the vblank writes 0 (nesdev's wiki). Tried, with the top row's
  bytes written in the NMI and in lines 18 to 28: in the NMI they did
  not take, on the N8 clone, the MiSTer and in Mesen alike; in the
  picture they did, on all three. So the console writes a batch's
  palettes outside the vblank, which leaves the vblank to the tiles and
  names.
- **Each ring row's page is fixed**, its row over 4: 8 pages for the 30
  rows, 120 places a page for its 255 tiles, so a place always has one.
  The console writes the pages into ExRAM as it starts; after that only
  the palettes change. Rows keep their page as the text scrolls, so
  there is no row crossing anything: a step clears the row leaving the
  top, and the row coming in is drawn as any other. The sprites' tiles
  are page 7's, which has ring rows 28 and 29 alone, at `$1000`.
- **A batch's palettes show with its tiles**: the console keeps a batch's
  ExRAM bytes when it draws it, and writes them in the frame after the
  vblank that makes the batch's tiles and names, in the top border's 16
  lines, before the text is drawn (it waits for the MMC5's in-frame bit,
  `$5204` bit 6). A batch has at most some 32 of them.
- **Tiles are drawn through the 1 KB banks** at `$0000` ($5120 to
  $5123), which the extended attributes do not use for the background:
  set to a row's page in the vblank before its tiles. `$1000` ($5124 to
  $5127) is page 7, the sprites', always.
- **No split, no sprite 0**: the cursor is sprite 0, and a row has room
  for 7 colour sprites, where it had 6 (63 in all).
- **Built (2026-12-14)**: the firmware (pages for tables, a palette for
  each place, sent as ExRAM runs, `TERM_RUN_EXRAM`), the ROM (MMC5 setup,
  ExRAM's pages, tiles through the banks, ExRAM written in the top
  border), the tests' model of the PPU and their py65 console (its MMC5:
  CHR banks, ExRAM that writes 0 outside the frame, the in-frame bit).
  Tested on the computer (`make test`, with a screen of more than 504
  tiles) and py65 (`make test-apps APPS=nesterm`, the ROM's drawing byte
  for byte as the model's, and colour art's ExRAM written in the top
  border's lines); in Mesen, the test BBS's pictures (Christmas, Fly
  Agaric, Girl Power Up, Ghouls among them) whole, sent by a stand-in on
  this computer. Figures, simulated: drawing a batch at most 4514
  cycles, the NMI at most 2174 of the vblank's 2273, a full screen of
  text in 132 frames.
- **In Mesen with the test BBS** (Armitage64, 2026-12-14, through the
  bridge, the firmware's code on this computer): all 16 pictures drawn
  to the bottom of the screen right.
- **On the MiSTer with SNAC and a StickS3** (Armitage64, 2026-12-14):
  works well.
- **The board's time** (StickS3 on the MiSTer with SNAC, the test BBS's
  pictures, 2026-12-14): copying the console's state whole, now 39 KB,
  took 4 to 6 ms in every tick and every reply, and up to 15 exchanges
  in 120 were lost (1 in some 4,800 before). Copying only the pages of
  tiles a batch changed (each page stamped when it changes; the same
  replies as whole copies, byte for byte, on the computer): copies 0.4
  to 1.7 ms, replies at most 1.3 ms, 1 exchange lost in some 1,200.
  What is left is the palettes' search: up to 37 ms when a picture
  comes, where it was up to 10 ms by square; the slowest tick 40 ms.
- **Since**: NESterm on the N8 clone in a real NES works correctly
  (Armitage64, 2026-12-14); the palettes' search made faster, 37 ms to
  11.6 ("Colour reproduction and the palettes' search").
- **Where it runs**: flash cartridges with an MMC5 (the N8 clone tried;
  the N8 Pro has one too) and the MiSTer. No MMC5 is made any more, so
  not a cartridge of its own in plastic. The test ran on the N8 clone in
  a real NES, and so has NESterm (2026-12-14).
- **nesp32's cartridge** could follow: MMC5's 32 KB mode of PRG is what
  the MMC1's is to the NROM programs now ("The cartridge, later").
  Not decided.

### Colour reproduction and the palettes' search (built, timed on a board)

Planned 2026-12-14, with Armitage64, for the session after. Two things
at once, since both are the same code: the palettes' search made fast
enough again on the board, and the colours of a BBS's art measured
against a C64's and made better where they can be.

**Where it stands.** On the StickS3 (the test BBS's pictures,
2026-12-14) the search takes up to 37 ms when a picture comes, where it
took up to 10 ms by square: it scores 120 sets of three of the 10 most
used colours, over every lit place (up to 750, where there were up to
208 squares), in up to four rounds. It is the slowest tick (40 ms);
exchanges lost are 1 in some 1,200. Lit pixels in their own colour,
four greedy palettes and no sprites, by the measuring tool's search
(not the firmware's): 94.5% with a palette a place, 88.2% by square.

**What there is to measure with:**

- **The pictures**: the test BBS's 16 C64 pictures, as the files it
  sends, in `~/git/petscii-bbs/images/*.seq` (on Armitage64's computer).
  The BBS itself is at 192.168.1.212, port 64128: Return shows the next
  picture, at random; `.` logs off.
- **A C64 to compare with**: VICE (`x64sc`) is installed, and so is
  `~/git/c64-test-harness` with its skill (`c64-test`), which runs
  programs on VICE and reads its memory. A picture printed by a C64's
  CHROUT gives its screen memory, colour memory and a screenshot: what
  the art is meant to look like. On 2026-12-13 this was done by hand,
  with scratch scripts (a PRG that prints a `.seq`, VICE's remote
  monitor to save `$0400` and `$D800`): its screen memory was TERM's
  terminal byte for byte. Those scripts were in a session's scratch
  folder and are gone; the harness is the way to do it again.
- **NESterm's picture of it**: the firmware's code on this computer
  (the host library, as the tests have it), fed a `.seq`, and the
  tests' model of the PPU (`tests/term_ppu.py`) drawing what the console
  would show, sprites and all; and through Mesen with the bridge,
  calling the BBS, for the real path. The colours the NES shows are
  `nes_colours` in `term.c` (a C64 colour's nearest NES one) and the
  NES's palette as Mesen has it.

**The work, in order:**

1. **A tool for it**, kept in `tools/` (not scratch): each picture's
   C64 reference from VICE through the harness; NESterm's picture of it
   from the firmware; both as images side by side; and the figures
   below, for one picture or all of them. Measured on these 16 and on
   RapidFire's captures, so that nothing is tuned on one set alone.
2. **The figures, for each picture**: lit pixels in their own colour;
   how far the wrong ones are (by the colours as the eye sees them, the
   C64's against what the NES shows); and where each wrong pixel comes
   from: a colour no palette has; a colour its place's palette lacks
   and no sprite gives (the row's 7 sprites taken, or the sprite
   palettes lacking it); the nearest colour chosen when one was
   missing; or the C64 colour's NES colour itself (`nes_colours`).
3. **The search's profile, for each picture**: places lit, places that
   are alike (the same pixels by colour), candidate colours and sets,
   rounds taken, and its time on the computer against the board's
   (the board's `term head` lines say "palettes searched").
4. **Then the changes, each measured with the figures, on both sets of
   pictures, and its time on the board**:
   - for speed: places alike scored once, with their count (many in art
     and in text are the same); fewer candidate sets, or only those
     that can beat the weakest palette; the search over only what
     changed since the last; one round a batch, if the colours then do
     not change as art comes (measured, as in "A page held back by the
     Speed setting");
   - for colour: `nes_colours` checked against VICE's palette and the
     NES's, a colour at a time; the nearest colour chosen by how the eye
     sees it; the palettes and the sprites chosen together, now that a
     row has 7 sprites; and whether a C64 colour as dark as the
     background is better left as the background.
5. **For Armitage64 to judge**: the side-by-side images of the 16
   pictures, before and after, and the figures. A change to colour is
   kept only if it measures better and looks better beside the C64's.

**Done when**: the search is back to some 10 ms at most on the board
(as by square), and no picture's colours are worse than now on either
set, measured.

**What was done (2026-12-14, on this computer only):**

- **The tool**: `tools/colour_check.py SEQ...` (with `--images`,
  `--nes-palette mesen|kitrinx|fbx`, `--json`), and
  `tools/c64_reference.py`, which it runs with the c64-test-harness's
  Python: each `.seq` printed by CHROUT in VICE (PAL, black screen,
  white text, as NESterm starts), screen memory, colour memory and
  VICE's frame kept in `build/colour-check/ref`. The C64's colours are
  colodore's (Pepto's of 2017), as the file has them, not as VICE's CRT
  model shows them (more saturated). The NES's: Mesen's default, and the
  MiSTer NES core's Kitrinx (its default) and FirebrandX Smooth. All 15
  pictures (the folder has 15, not 16): TERM's characters and colours
  are the C64's, byte for byte.
- **Where the error was**: the mean distance of a lit pixel from the
  C64's colour was 10.71 (CIEDE2000, Mesen's palette), and 10.6 of it
  was `nes_colours` itself; 97.5% of pixels were already in their own
  colour. C64 orange was $27, a bright orange 31.5 away.
- **The search**: a place (a tile's two sides) has at most two colours,
  so a set is scored from sums by colour and pair of colours, not place
  by place, and each place's score by palette is kept between rounds;
  the sprites' search likewise. Same choices as before (checked with
  the old scoring beside the new: tests, random PETSCII, the 15
  pictures). On this computer the slowest search from 215 to some 43
  us, the sprites' planning from 167 to 58; the board took 37 ms, about
  170 times this computer, so some 7 ms is expected there. Not timed.
- **`nes_colours`** chosen as the eye sees it, the mean over the three
  NES palettes, weighted by the colours' use, each pair kept at least
  half as far apart as on a C64: green $2A, blue $02, yellow $38,
  orange $17, brown $07, light green $3A, light blue $11 (the rest as
  they were).
- **Palettes from every colour** on the screen (they were from the 10
  most used); a missing colour shown as the colour that looks nearest
  (`colour_apart`, made by `colour_check.py --apart`).
- **Figures, the 15 pictures**, before and after:

  | NES palette | Mean distance | Pixels in their own colour |
  |---|---|---|
  | Mesen | 10.71 to 6.81 | 97.50% to 98.11% |
  | Kitrinx (MiSTer) | 10.96 to 8.25 | the same |
  | FBX (MiSTer) | 10.60 to 8.51 | the same |

  No picture further from the C64's with Mesen's or Kitrinx's palette;
  with FBX's, three (dusk, frozen, petsciitracing: blue $02, where FBX's
  $12 is nearer). What is left is mostly the NES's palette itself: the
  "floor" is 6.5 of the 6.81.
- **Tried and not kept**: a missing colour drawn as the background when
  that looks nearer (6.94 to 6.88; a character can vanish); sprite
  palettes from 15 colours, not 8 (98.11% to 98.20%, planning three
  times as long, Girl Power Up further).
- **Judged** by Armitage64 from the side-by-side images (2026-12-14):
  good. The 15 pictures are the set: a good representation of complex
  full-screen PETSCII, so RapidFire's screens are not needed.
- **The board's time** (StickS3 on the MiSTer with SNAC, the test BBS's
  pictures, 16 of them, 2026-12-14): the search at most 11.6 ms (was
  37), the sprites' planning at most 3.8 ms, the slowest tick 16.3 ms
  (was 40); no exchange lost or batch sent again in some 6,900
  requests (was 1 in some 1,200). The board took some 230 times this
  computer's time, not 170: what is left of the search is its passes
  over the places, whose state is in PSRAM. Just over the 10 ms aimed
  at; the rest of the slowest tick is the lines' making (up to 9.2 ms).
- **Not yet**: the pictures seen on the MiSTer (yellow
  $38 is paler than a C64's); the palettes and sprites chosen
  together (the wrong pixels left are mostly sprites not placed: all 63
  taken, or a tile's two colours in two sprite palettes).

## ANSI, later

- An ANSI interpreter (cursor addressing, erase, SGR's colours and
  bright, a background colour for each cell) and a font of the PC's
  characters, CP437, in 6 by 8.
- **Width is the problem, more than colour.** Most ANSI BBSes and their art
  are 80 columns. NESterm tells the server 40 by 25 (NAWS), which some
  BBS software takes; for the rest, a window of 40 over 80 columns that
  follows the cursor, or moved by hand, is to be tried, and so is 80
  columns on the screen at once (a stretch goal, below).
- A cell's background colour is one of its square's three, so a bar of
  blue under white text works and busy ANSI art is approximated.
- **VT100**, for shells over SSH rather than BBSes: ASCII, with DEC's line
  drawing characters; the cursor's movements, erasing, scroll regions,
  and the arrows and function keys sent as VT100's escape sequences.
  Most of it is ANSI's interpreter; what differs is the font, the keys,
  and that it needs no colour. As xterm's subset that programs like
  `nano` and `top` use, it would want 80 columns.

## Stretch goals

Two things past the proof of concept, colour and ANSI. Each was weighed
for whether it can be done at all and whether it fits in the firmware;
both can, with the conditions below.

### 80 columns: tried, and how they are built (2026-12-14)

**Tried first, with no terminal: they can be read, cramped; the art is
good.** `make wide-test` builds `build/wide_test.nes` (`nes/wide_test.s`,
`tools/wide_test.py`), an MMC5 ROM of still screens drawn on the computer
from the CP437 fonts in `fonts/` (a BBS's menu, a message, art in blocks
and lines, the character set), monochrome, each at 80 columns of 3 pixels
and at 60 of 4 (3 and a column of gap), with four colours of text to try.
Seen by Armitage64 on a real NES by composite (the N8 clone) and on the
MiSTer by RGB (2026-12-14):

- 80 columns could be read on both, but the letters, touching, were too
  cramped; the art (blocks, shades, line drawing) looked good.
- 60 columns were comfortable on both. Not wanted: 80 or nothing.
- A narrow font, letters 2 pixels and a column of gap where a letter can
  be (C E F J L c f i j l r s t z, some digits and punctuation; the rest
  3, about two thirds of the letters), read no better. Dropped.

So the font is `fonts/cp437-3x8.txt` as it is: letters 3 pixels wide,
capitals in rows 0 to 6, lower case 2 to 6, descenders to 7; line drawing
and blocks drawn to fill the cell, so that they join. (`cp437-4x8.txt`,
the same letters with a gap, is the test's alone.)

**The settings screen's Terminal line** is the emulation and the width
together: **PETSCII/40**, **ASCII/40**, **ASCII/80** and **ANSI/80**
(Armitage64, 2026-12-14: there is no 80-column PETSCII, and no ANSI at 40).
The settings screen itself stays at 40 columns, in ASCII's font.

**The design** (built 2026-12-14; tested on the computer and py65; on
the MiSTer with SNAC and a StickS3, PETSCII/40, ASCII/40, ASCII/80 and
ANSI/80 all worked in everything tried, Armitage64, 2026-12-14; not yet
on a real NES, nor in Mesen):

- **A third way of drawing, `TERM_FONT_WIDE`**: the CP437 font of 3 by 8,
  256 characters, 2 KB, in the ROM after the three of 6 by 8. A line is
  still 10 groups of 3 tiles, so nothing of the screen's layout changes
  (the ring, the pages, the names, the scroll); a group is 8 characters
  where it was 4. Its run is the same `TERM_RUN_GROUP`, its group
  `TERM_GROUP_WIDE_BYTES` (15): 8 codes, a byte with a bit for each that is
  reversed (CP437 has all 256 codes, so reversed is not a code's bit), then
  the 3 tiles' numbers and hows. A tile has 3 or 4 characters: tile 0
  `a | b >> 3 | c >> 6`, tile 1 `c << 2 | d >> 1 | e >> 4 | f >> 7`, tile 2
  `f << 1 | g >> 2 | h >> 5`, each character's 3 pixels in bits 7 to 5.
  A wide tile is in one colour: its how's `LEFT_0` and `LEFT_1` are its
  planes, and `RIGHT_*` are not used.
- **Monochrome**: at 80 columns palette 0 is the text's white alone, every
  place has it, and there are no colour sprites and no look-ahead: none of
  the palettes' search, which is most of the board's time with PETSCII's
  colour. Tiles are still shared by places alike (a page has 255 for its
  120 places, as before).
- **ANSI's colours on one colour**: a cell keeps its colours (foreground,
  background, bold), so that colour could come later, and is drawn so that
  the brighter of its two is lit: white on blue is the text lit, black on
  cyan (a status bar) is it reversed, and a cell whose two are the same is
  lit all over if that colour is bright, blank if dark. So text is never
  lost to its own background, and art in blocks keeps its light and dark.
- **The cursor** is 3 pixels wide at 80 columns: the cursor's tile is
  sent again when the width changes.
- **The terminal's lines are 80 cells**: a 40-column terminal uses the
  first 40. Changing the Terminal line starts the screen clean, as
  changing the emulation always has (a cell's code is another
  emulation's), and at another width the server is told the new size
  (NAWS), so that one that draws again on it does.
- **ASCII/80** is ASCII/40's interpreter at 80 columns, in the CP437
  font.
- **ANSI/80** is ANSI as BBSes use it (ANSI.SYS's, and the parts of
  VT100's that BBS software sends): the cursor's movements and addressing
  (`A` to `D`, `H` and `f`, `s` and `u`, ESC 7 and 8), erasing (`J` and `K`),
  `m` (colours, bold, reverse, and their ends), lines and characters
  put in and taken out (`L`, `M`, `@`, `P`, `X`), a report of where the
  cursor is (`6n`, which many BBSes use to find out whether a terminal has
  ANSI) and the device attributes (`c`), CR, LF, BS, tab, bell (ignored)
  and FF. Not drawn: scroll regions (`r`) and modes (`h`, `l`). Characters are CP437. A character in the last column leaves the
  cursor there until the next one, as VT100's do, so that art 80
  characters wide with CR LF after each line does not leave blank lines.
  Telnet's terminal type is `ANSI`, and its size 80 by 25. The arrows,
  Home, End, Insert, Page Up and Down and F1 to F4 send VT100's
  sequences, Delete VT220's (`ESC [3~`).
- **The phone book** keeps the Terminal line's choice for each entry (the
  emulation's number, 0 to 3, where 0 and 1 are PETSCII and ASCII as they
  were, so the entries kept keep their meaning).

**How fast** (py65, simulated): a group of 8 is 15 bytes where a group of
4 is 10, so a batch of 36 bytes has 2 groups, 16 characters a frame. A full
screen of 80 columns took 148 frames (about 2.5 s; 40 columns, 132).
Drawing a batch of 2 wide groups took at most 5,390 cycles of the 13,000
there are, some 2,700 a group, twice my estimate of 1,000 to 1,300 (this
time it ran low); the NMI's writes at most 2,135 of the vblank's 2,273.

### SSH as well as telnet

**Built (2026-12-15), on the S3 boards: SSH worked on a StickS3 the same
day (Armitage64), and so did the login at the terminal that replaced
the password asked at the settings screen.** Many of
the BBSes running today (Synchronet, Mystic, ENiGMA½) take SSH, mostly
the ANSI ones, and so do Unix systems. Few C64 BBSes have it.

- **wolfSSH on wolfCrypt, not libssh2 on mbedTLS.** The firmware will be
  built with ESP-IDF 6 alone once mbedTLS 3.6 (ESP-IDF 5's) ends in March
  2027, and ESP-IDF 6.0.3 has mbedTLS 4.1.1, whose cryptography is PSA's
  alone: `rsa.h`, `cipher.h`, `bignum.h` and the rest are private, `ecdh.h`
  is gone. libssh2's last release (1.11.1, 2024) does not build with it;
  its main branch has moved its hashes and random numbers to PSA but not
  its ciphers, RSA, ECDH or big numbers, and the rest is a pull request
  (libssh2 #2284) that its author said needs reworking (2026-10). wolfSSH
  brings its own cryptography, which ESP-IDF's changes do not touch, and
  is GPLv3, as nesp32 is. Both are submodules at their release tags
  (wolfSSL 5.9.4, wolfSSH 1.6.0), built unchanged with nesp32's settings
  (`firmware/components/wolfssl/include/user_settings.h`).
- **What it takes**, measured: about 180 KB of the S3's image (wolfCrypt
  about 114 KB, wolfSSH about 56 KB; the classic Diffie-Hellman groups
  only 3 KB of it). The StickS3's image is 1,865,936 bytes of its 2 MB
  slot with ESP-IDF 5.5.5, 1,913,456 with 6.0.3. The Plus2's does not
  grow (it has no NESterm). The session's memory is PSRAM's, as mbedTLS's
  is, and so is the connection task's stack (16 KB: a key exchange's).
- **The algorithms**: key exchange by curve25519, ECDH on P-256, P-384
  and P-521, or Diffie-Hellman groups 14 and 16 and group exchange; host
  keys Ed25519, ECDSA and RSA with SHA-2; AES in GCM or CTR, with
  HMAC-SHA2. All tried against OpenSSH 10.3 on the computer (OpenSSH 10
  no longer offers Diffie-Hellman by default; it was turned on to try
  it). Not offered: ChaCha20-Poly1305 and the encrypt-then-MAC MACs,
  which wolfSSH has not; strict key exchange (the Terrapin fix) is on.
- **The terminal's type**: `ansi` for ANSI/80, `dumb` for ASCII, and
  `PETSCII` for PETSCII, as Unix's terminfo names them. wolfSSH has no
  call for it and asks for `xterm` unless it can read `TERM` from the
  environment, which it does only with `HAVE_SYS_IOCTL_H`; ESP-IDF's
  `sys/ioctl.h` lacks a terminal's size, which a header of nesp32's gives
  (`firmware/components/wolfssh/nesp_wolfssh_port.h`), and nesp_ssh sets
  `TERM` before the login: no change to wolfSSH. `xterm` would matter:
  a shell's prompt sets the window's title with it (`ESC ]`), and
  `less` and `vim` would use scrolling regions NESterm does not draw.
  Asked for at 80 by 24 (wolfSSH's), the size is told right after the
  login, and again when the columns change.
- **`ESC ]` and the other strings** (a window's title, DCS, APC and the
  rest) are read to their end and not drawn, whatever the terminal's
  type; so are `ESC (` and the other escapes with intermediates. Before,
  their text showed.
- **Logging in, at the terminal** (as PuTTY does; changed 2026-12-15,
  after the first tries on hardware, from a User line to fill in and a
  password typed at the settings screen's foot, and the User line taken
  out): `login as:` is asked at the terminal before connecting, at each
  login (SSH sends the name before the server can ask anything). Then
  each prompt of the server's (the password's, `nes's password:`, or
  keyboard-interactive's own, `Password:`, a code's) is asked at the
  terminal: shown as `*`, or as typed where the server says it may be
  echoed; Enter sends it, Escape hangs up. A wrong answer is asked again,
  three times at most. wolfSSH's client cannot wait for an answer (its
  callback must answer at once), so the connection's task waits in the
  callback, up to 3 minutes, while the link's task shows the prompt and
  takes the keys (the hal's `ssh_prompt` and `ssh_answer`). The answers
  are never sent to the console or kept: wiped once used.
- **The server's key**: trusted the first time, as OpenSSH does, and kept
  (its SHA-256, OpenSSH's fingerprint) in the settings and in the phone
  book's entries for that host and port. Its fingerprint is said on the
  terminal (not in PETSCII, which has no lower case at 40 columns in its
  first set) and shown on the Key line. Another key afterwards stops the
  login before anything is sent. The key goes with the host and port,
  not with how they came to be on the settings screen: typed, the phone
  book's key for them is taken (a bug found on hardware, 2026-12-15:
  a host typed rather than chosen from the book had no key, and its next
  login trusted any server's and wrote it over the book's; the fix tried
  on a StickS3 the same day, and good). The Key line
  shows `(not set)` when there is none; Delete on it removes the trusted
  one, from the book's entries for that host and port too ("Delete:
  Remove key").
- **The phone book** has the key in each entry. Settings kept by an
  earlier build (before SSH, or with its User line) are not read, and the
  book starts empty once: no build of NESterm was ever given out, so
  nothing reads the older layouts.
- **Where it runs**: in the connection's task (`firmware/main/client.c`),
  not the link's, which may not wait; the services see the terminal's
  bytes as they see telnet's. The session's code (`nesp_ssh`) is plain C
  on a socket, also built on the computer for the tests.
- **How long, and how much stack** (a StickS3, three logins to a server
  on the LAN, 192.168.1.1, its key type not logged then; 2026-12-15):

  | Login | Key exchange | The server's, after the password | Waiting for the person | In all |
  |---|---|---|---|---|
  | 1 | 1,336 ms | 1,540 ms | 2,350 ms | 5,226 ms |
  | 2 | 1,400 ms | 1,549 ms | 2,249 ms | 5,198 ms |
  | 3 | 1,337 ms | 1,659 ms | 2,850 ms | 5,846 ms |

  The key exchange is from the connection to the first prompt: the
  curve's agreement, the server's signature checked, and the login's
  first round trips, all in software (wolfSSL takes its small, constant
  time curve25519 and ed25519 on Xtensa; the S3's units have no
  curve25519). Once a connection, so left as it is. After the password
  the time is mostly the server's (its check of the password, which on
  Linux is slow on purpose, then the session, the terminal and the
  shell). The client task's stack had at least 10,704 of its 16,384 bytes
  free: some 5.7 KB used, the same each time. It is in PSRAM, so the 16
  KB is kept, for an RSA key or Diffie-Hellman, slower and not measured.
  The log says, at each login, the key exchange's time, the login's and
  the stack's, and what was agreed ("agreed: ECDH Curve25519 SHA-256,
  ssh-ed25519, AES-256 GCM", wolfSSH's words for them).
- **Tested**: the client on the computer against an SSH server there
  (`tests/test_ssh.py`, asyncssh); the settings and the terminal's side
  against a stand-in for the hal (`tests/test_term_ssh.py`); the three
  boards' firmware built with ESP-IDF 5.5.5, the StickS3's with 6.0.3.
- **Left**: an RSA host key's and Diffie-Hellman's times on the S3; a BBS's SSH
  (Synchronet's, Mystic's); the key exchange's time on the S3 and the
  stack's use (the log says both); SSH's own keepalives (TCP's are
  on); the Mesen bridge has no SSH (its board offers telnet and raw TCP).
- **Later, if wanted**: a key of the nesp32's own (Ed25519), made on it,
  its public half shown to be copied to a server; the password kept if
  asked to, in the NVS, which is not encrypted (whoever has the Stick and
  a cable could read it).
- **What SSH does not secure**: the keys typed reach the nesp32 over
  Bluetooth first. The firmware allows LE Secure Connections and legacy
  pairing. A keyboard paired with Secure Connections can't be read by
  someone who only listens (only an attacker there at the pairing could
  come between); one paired the legacy way can be, by someone who heard
  it pair. The manual says so where the password is typed.

## The cartridge, later

nesp32's cartridge is an MMC1 with CHR ROM. For NESterm, and for Gallery
and Chat, it becomes the MMC1 with 8 KB of CHR RAM and 512 KB of PRG
(SUROM, as Dragon Warrior III and IV have):

- the menu copies each program's 8 KB of tiles, now in PRG, to CHR RAM
  before it starts it, about three frames with the screen off;
- the NROM programs go on unchanged: to one that never writes to the
  mapper, CHR RAM looks the same as CHR ROM;
- NES Radar, which changes its page of tiles through the mapper, copies
  its second page instead. On SUROM the same register's bit 4 picks the
  half of PRG, so its old write would be wrong, not just useless. Radar is
  upstream's, so the change goes through the fork;
- the 512 KB is room the cartridge needs anyway: Chat's plan found it
  full.

Not a different mapper: the MMC1's 32 KB banks are what let the NROM
programs on unchanged, and its mirroring is set for each program. MMC3
and UNROM-512 fix a bank at the top, and BNROM, AxROM and GTROM fix the
mirroring. A scanline IRQ, MMC3's best part, cannot be used with the
link's routines anyway.

To try first, before the cartridge changes: SUROM on the flash cartridges
people use, on the MiSTer and in Mesen.

Since then (2026-12-14): NESterm needs the MMC5 ("MMC5", under
"Colour"), whose 32 KB mode of PRG would carry the NROM programs as the
MMC1's does. Whether the cartridge follows is not decided.

## Not done, and not planned yet

On the to-do list, `README.md`'s "Not done", under "Stretch goals":
scrolling back, file transfers, UTF-8, VT100 and the cartridge.

The phone book starts with three C64 BBSes, petscii.retrobits.tv:64128
(added first, 2026-12-20), theoldnet.com:6400 and 8bitatari.com:23, chosen
by Armitage64 (2026-12-15), on a nesp32 that has kept no settings yet.
