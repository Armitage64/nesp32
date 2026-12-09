# NESterm: a telnet BBS terminal on a NES

A plan for NESterm, a terminal for the bulletin board systems that are
still reached by telnet, on a NES with a nesp32 on controller port 2. The
screen is 40 columns by 25 rows, as a Commodore 64's is, drawn in CHR RAM
with a font of its own, and the first BBSes it is for are the Commodore
ones, which speak PETSCII. ANSI comes later.

**Status: phase 1 under way.** The screen works on the simulated console
and in Mesen, with a demo text the nesp32 types (below, "Phase 1: what was
found"). It has not been tried on hardware.

## What it needs

- **A Bluetooth keyboard, paired with a StickS3** (or another ESP32-S3
  board whose KBD can have one). There is no on-screen keyboard, and the
  StickC Plus2, which has no KBD, is not supported: the ROM says so and
  goes no further.
- **A flash cartridge or emulator that runs mapper 0 with 8 KB of CHR RAM**,
  as Gallery's ROM is. NESterm starts as a ROM of its own. It goes on
  nesp32's cartridge later, once the proof of concept has been tried on
  hardware (below, "The cartridge, later").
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

### Why the nesp32 does the work

As with NESpedia and Bluesky, the nesp32 does everything that takes
memory or thought, and the console does what only it can.

- **The nesp32**: the TCP connection and telnet, the terminal (PETSCII,
  later ANSI), the 40 by 25 screen of characters and colours, the font,
  drawing the tiles, choosing which tile and plane each piece of the
  screen goes in, and a copy of what the console's PPU holds.
- **The console**: it asks, once a frame, for the next PPU writes, makes
  them in the vblank, and does the split. It has no font of its own except
  the few lines it shows before the nesp32 answers.
- **The keyboard's keys go straight from KBD to the connection**, on the
  nesp32. They never cross the link, so typing costs the link nothing.

**The console's screen follows the nesp32's; it is never told what
happened.** The nesp32 compares the screen it has with its copy of what
the console shows, and sends the writes that close the gap. When text
comes faster than the link can carry it, what the console has not yet
been sent is drawn once, as it is by then, and the screen catches up. A
lost reply is asked for again and changes nothing. A console that drops
out and comes back is sent the whole screen. This is how NESpedia's lines
already work.

## The screen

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
- **Every ring row has 15 tile numbers of its own, the same in both
  pattern tables**, and each of its 30 tiles is always the same number and
  plane. So there is no choosing of tiles: a row's names are its own
  numbers, or 0 (the blank tile) where it is blank, and they never change
  when the screen scrolls. Rows n and n + 15 share numbers, so no table
  may show more than 15 rows, nor the top one the row crossing into it
  beside its own: the split may be after text row 10 to 14.
- **The split stays at the same line on the screen.** So when the screen
  scrolls, the row that crosses it, from the bottom table into the top
  one, has its tiles drawn first in the top table, where its numbers are
  free; then one batch clears the names of the row leaving the top and
  moves the scroll, in one vblank. Its names do not change. That is up
  to 240 bytes of tiles, some six frames of the link at the most, and
  much less for a short line.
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
| vblank | the last batch's writes, then the sprites' DMA, the scroll and PPUCTRL |
| from then to the split | nothing: the wait for sprite 0's hit, on the last line of text row 10 |
| the split | PPUCTRL changed in the hblank, 7 cycles after the look that sees the hit |
| after it | one exchange: the request, and a batch of up to 36 bytes |

**The exchange is after the split**, so that one that runs late is cut
off by the next NMI, as the link's library does, and costs only itself:
before it, a late reply would make the split late, and the screen wrong
for a frame. A batch that did not come is asked for again smaller (20
bytes), and the nesp32 remakes it to fit (`docs/PROTOCOL.md`, TERM).

### How fast

Measured on the simulated console against the firmware's code over the
simulated line, with the nesp32 answering in 0.2 ms, and with 36 bytes a
batch:

- **A whole screen drawn afresh**: 124 frames, about 2 seconds.
- **Text as it comes**: 120 characters a second (1200 baud) keeps up. 240
  (2400 baud) does not: after ten seconds of it the screen was 70 frames
  behind, and caught up once the text stopped. The estimate here before,
  300 a second, was high: a character costs about 11 bytes of tiles
  (four characters in three tiles), and a frame carries 36.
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

How long a real nesp32 takes to answer is to be measured on hardware.

### Faster, if it is wanted

1. **A second exchange in the frame**, before the split, in the time the
   console now waits for sprite 0. About half as much again; a reply that
   came late would make the split late, so it would need a bound on how
   long the nesp32 may take.
2. **The console draws the characters.** The nesp32 sends a character's
   code and place, 2 bytes or so, in place of 11 of tiles, and the console
   makes the tiles from a font of its own, in the time it now waits for
   sprite 0. Five times as much text, or more; then the vblank's room for
   writes is the limit, not the link. It changes the plan's split of the
   work: the fonts would be the ROM's, and colour and the font's choices
   the console's too.

## The firmware: the TERM service

`firmware/components/nesp_services/term.c`, service `$18` (`$17` is
Gallery's COMMONS, on its unmerged branch). WRITES and its runs are in
`docs/PROTOCOL.md`; a STATE op, for the phone book and for what went wrong,
comes with phase 2.

- **WRITES** carries the number of the last batch the console made, and
  the room it has, and is answered with the next. One the console did not
  hear is asked for again, and sent again, or made again smaller if less
  room is asked for, so a batch is never applied twice or skipped. A
  batch is runs: copies to the PPU's address space (tiles, nametable,
  attributes, palette), copies down a nametable column, fills, the scroll
  and the cursor.
- **The order of a batch's writes is the nesp32's care**: a tile's name
  goes in the same batch as the tile or after it, never before, and the
  scroll with the clearing of the row that leaves, so that what is seen
  part way through a change of several batches is never a tile that is
  not drawn yet.
- **The phone book is drawn by the nesp32 too.** Before a connection, and
  when Ctrl and Escape is pressed during one, the nesp32 draws its own
  screen in the same 40 by 25: the list of BBSes, a line to add one
  (name, host, port, PETSCII or ASCII), connect, hang up. The ROM does
  not know which screen it shows. The list is kept over power-off,
  through the hal, as Bluesky's favorites are.
- **Telnet**: a socket from lwIP, IAC read and answered. The nesp32 asks
  for binary mode both ways (PETSCII uses all 256 bytes, and a `$FF` it
  sends is doubled), says WILL NAWS with 40 by 25, and takes the server's
  ECHO and SUPPRESS-GO-AHEAD. An entry can be a raw TCP connection
  instead, for BBSes that run on one and are confused by telnet's
  questions.
- **PETSCII**: the codes a C64's screen editor obeys: the 16 colours,
  cursor up, down, left and right, HOME, CLR, DEL, INST, RVS ON and OFF,
  the change between the two character sets (`$0E`, `$8E`) and its lock
  (`$08`, `$09`), and `$0D`/`$8D`. Characters wrap at the 40th column and
  the screen scrolls at the 25th row, as on a C64.
- **The fonts are the nesp32's**: two sets of 128 glyphs of 6 by 8,
  upper case with graphics and lower case with upper case, and their
  reverse made from them. They are drawn for nesp32, not copied from the
  C64's character ROM, which is Commodore's. The graphics characters
  (blocks, eighths, lines, checkers) are made for 8 pixels, and each
  needs a choice of how it looks in 6. A tool draws the fonts to a PNG to
  look at, and keeps them in the repository as text.
- **Memory**: the screen of characters (1000 cells of a character and a
  colour), the copy of the console's PPU (8 KB of tiles and 1 KB of
  nametable), the phone book and the socket's buffers: about 12 KB, in
  PSRAM on a StickS3.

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
| Ctrl and Escape | the phone book (not sent) |

ASCII and PETSCII swap the case of letters; the table is what a C64
sends, which is what a C64 BBS expects. The table is the nesp32's own,
made from KBD's codes inside the firmware (KEYS_ALL's: F1 to F7 are
`$01`-`$07` there and F8 `$0E`), not from characters sent to the console.

## The ROM (`apps/nesterm`, `build/nesterm.nes`)

Mapper 0, NROM-128 if it fits (it should: it has no font or screens of its
own to speak of), with 8 KB of CHR RAM and vertical mirroring, as Gallery's
is. Its parts:

- the link's library (`nes/lib`), and a hello that asks for TERM and KBD;
- a small 8 by 8 font in PRG, copied to CHR RAM at power-on, for what it
  shows before the nesp32 takes over: `NO ANSWER FROM THE NESP32`,
  `THE NESP32 NEEDS AN UPDATE`, `NESTERM NEEDS A BLUETOOTH KEYBOARD` (KBD
  says this board cannot have one, or none is paired);
- the frame above: the vblank's writes from a buffer of the last reply,
  the exchange, Gallery's split, the cursor sprite;
- nothing else. Every screen past those is the nesp32's.

## Phases

1. **The screen, with nothing behind it.** Built as TERM's drawing half
   in the firmware, not a stub, with a demo text it types and the
   Bluetooth keyboard's keys, and the ROM. Tested on the computer
   (`tests/test_term.py`: the batches applied to a model of the PPU, its
   picture checked pixel by pixel against the text drawn straight from
   the font, with batches lost and remade), on py65 (`apps/nesterm/tests`:
   the same, and every write in the vblank, the split in the hblank), and
   in Mesen through the bridge. Left: a real NES and the MiSTer with SNAC,
   the nesp32's real time to answer, and the screen at 80 columns, for the
   stretch goal below.
2. **TERM's terminal**, tested on the computer: telnet and the PETSCII
   interpreter, for streams of PETSCII made up for the tests. A stand-in
   BBS in Python (`host/bbs_stub.py`) answers telnet with those streams.
3. **The fonts**: both sets of 6 by 8 PETSCII, drawn and looked at.
4. **Together in Mesen**, through the bridge, which runs the firmware's
   services on the computer and uses its keyboard as the Bluetooth one:
   the phone book, and a real C64 BBS over telnet, which needs the hal's
   socket on the computer too.
5. **On hardware**: a StickS3 and a Bluetooth keyboard, on a real NES and
   on the MiSTer, with a flash cartridge that has CHR RAM.
6. **Colour** (below).
7. **ANSI** (below).
8. **On the cartridge** (below).
9. **Stretch goals**: 80 columns, and SSH (below).

## Colour, later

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
- **Colour proper**: a square that needs more than one colour has tiles
  of its own with both planes, and each pixel one of the palette's three
  colours. Those tiles cost twice as much room, which tiles shared
  between places pay for: a blank tile, or any two alike, is held once,
  as Gallery's pictures are. The nesp32 chooses the four palettes for the
  screen and each square's, as Gallery chooses a picture's. When a screen
  needs more tiles than there are, some squares go back to one colour.
- **What it should look like**: PETSCII's text in colour (menus, prompts,
  headings) right, on PETSCII's one background, which is the NES's own.
  Art dense with colour close, but rounded to its square's palette.
- **None of it changes the ROM.** It only writes what it is sent.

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

## Stretch goals

Two things past the proof of concept, colour and ANSI. Each was weighed
for whether it can be done at all and whether it fits in the firmware;
both can, with the conditions below.

### 80 columns, drawn as 40 are

**It costs the design almost nothing. Whether it can be read is the
question, and only a television answers it.**

- **80 characters across 240 pixels are 3 pixels wide**, 3 by 8. 80 by 25
  is still 30 by 25 tiles, so it is still 750 tiles, the same two
  pictures in a tile and the same split. Eight characters share three
  tiles. A character changed still touches one tile or two, a screen
  drawn afresh is still 6 KB, and a line scrolled still costs the same.
  Nothing on the console changes. On the nesp32 it is a font of 3 by 8
  and the width as a setting of the screen: a few KB.
- **A font 3 pixels wide has no room for a gap between characters**: the
  glyphs use all three columns and touch, or use two and are hardly
  letters. M, W, m, w and the like are the hard ones. Fonts of 3 by 5 can
  be read on a sharp screen, at 1 to 1.
- **The NES's composite video is not a sharp screen.** Its pixels are
  about as narrow as the colour subcarrier, so a column of one pixel
  beside a gap of one blurs and crawls with colour on a composite TV. 40
  columns at 6 pixels has strokes of one pixel too, but with a gap
  between characters. 80 at 3 is likely to be readable only by RGB (the
  MiSTer, or a console modded for RGB or HDMI), and perhaps not on
  composite at all.
- **Colour gets coarser**: a square of 16 by 16 is five and a third
  characters across.
- **What it is for**: ANSI BBSes and their art at the width they were
  made for, and, with SSH (below), a shell on a computer.

**How it is decided**: phase 1's screen made by a tool is made at 80
columns as well, from a first 3 by 8 font, and looked at on a real NES by
composite and on the MiSTer by RGB. If it reads on neither, the window of
40 over 80 is the way to ANSI's width. If it reads by RGB only, 80
columns is a setting for those who have it.

### SSH as well as telnet

**It can be done, and fits, on the S3 boards NESterm is for.** Many of
the BBSes running today (Synchronet, Mystic, ENiGMA½) take SSH, mostly
the ANSI ones, so it goes with ANSI and is worth most after it. Few C64
BBSes have it.

- **A library, not our own SSH.** libssh2 has a back end on mbedTLS, which
  ESP-IDF has and the firmware already uses for HTTPS, so only the SSH
  layer is added, not a second set of cryptography. There are ports of
  it to ESP-IDF to start from. wolfSSH is the other choice; it brings
  wolfCrypt with it, which is more code.
- **Flash**: the StickS3's firmware is 1.61 MB in its 2 MB slot
  (`partitions.csv`), so about 440 KB is free. libssh2 is estimated at
  150 to 250 KB with mbedTLS already in, so it fits, but it is the
  largest thing added to the firmware in some time, and the room is the
  slot's for everything that comes later. To measure first: the image's
  size with it built in. TERM goes in the S3 builds only (a StickC Plus2
  has no KBD), so the Plus2's image does not grow.
- **Memory**: a session needs its key exchange, its ciphers, and buffers
  for a packet of up to 32 KB each way, some 60 to 100 KB, in the 8 MB of
  PSRAM, as TLS's memory already is (`sdkconfig.defaults.esp32s3`). The
  window the nesp32 offers the server is kept small, since the console
  takes text slowly anyway. The chip's own RAM, about 67 KB free with
  Bluetooth on, is not where it goes.
- **Time**: a key exchange on curve25519 or P-256 takes tens of
  milliseconds on an S3 at 240 MHz; checking an RSA host key, more. Once
  per connection.
- **To check before committing to libssh2**:
  - that its mbedTLS back end builds with the mbedTLS of both ESP-IDF
    versions the firmware is built with (5.5.5 and 6.0.3);
  - which host keys and key exchanges that back end has. If it lacks
    ed25519, most servers also offer an ECDSA or RSA host key, but not
    every one.
- **Logging in**: a name and a password, or keyboard-interactive, typed
  on the Bluetooth keyboard into the nesp32's own screen, never sent to
  the console. The phone book keeps the name. It keeps the password only
  if asked to, in the NVS, which is not encrypted.
- **The server's key**: trusted the first time, as OpenSSH does. Its
  fingerprint is shown, and is kept in the phone book's entry. A key that
  changes after that stops the connection and says so.
- **Later, if wanted**: a key of the nesp32's own (ed25519), made on it,
  its public half shown to be copied to a server.
- **What SSH does not secure**: the keys typed reach the nesp32 over a
  Bluetooth pairing made with no code, which someone close by can listen
  to. The plan should say so where a password is typed.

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

## Not done, and not planned yet

- File transfers (XMODEM, Punter), to the nesp32's drive.
- Scrolling back through what has left the screen.
- A list of BBSes to start the phone book with: which ones, and whether
  to ask their sysops, is for Armitage64 to decide.

## For Armitage64 to decide

- The key for the phone book during a connection: Ctrl and Escape (nesp32's
  Select) in this plan.
- Which BBSes the phone book starts with, if any.
- Whether colour or ANSI comes first after the proof of concept.
