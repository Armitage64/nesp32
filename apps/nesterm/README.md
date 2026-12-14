# NESterm

A terminal for bulletin boards on the Nintendo Entertainment System: 40
columns by 25 rows of 6 by 8 pixels, in the console's CHR RAM, with a
[nesp32](../..) on controller port 2. The design, and what comes next
(telnet, PETSCII, colour, ANSI), is in [`PLAN.md`](PLAN.md).

NESterm is this ROM and nesp32's TERM service
([`docs/PROTOCOL.md`](../../docs/PROTOCOL.md)). The nesp32 has the
terminal; once a frame the console asks it what to draw, and draws the
characters from its own font, four at a time into the three tiles they
share.

## Status

Phases 1 to 3 of the plan and colour: the screen drawn by the console,
the terminal in PETSCII over telnet with its settings screen and phone
book, PETSCII's two character sets, graphics and all, drawn for 6 by 8
(`fonts/`; `make fonts` draws them to `build/fonts.png`), and colour:
each tile a picture of its own, four palettes held, a palette for each
place of 8 by 8 (the MMC5's extended attributes), and sprites for the
colours a place's palette lacks. C64 BBSes' art shows right, in colour,
on the MiSTer with SNAC (2026-12-11). Where it stands and what is next:
`PLAN.md`, "Where it stands, and next"; what the building and trying
taught: `PLAN.md`, "What has been learned".

| Part | State |
|---|---|
| TERM's screen in the firmware | tested on the computer (`tests/test_term.py` at the top of nesp32) |
| The ROM against it | tested on py65 over the simulated line: its drawing byte for byte against the model of it, and the screen against the text; run in Mesen through the bridge at 240 to 960 characters a second, where the text is drawn right and whole |
| A real NES | phase 1 ran there, too slow and out of order (`PLAN.md`, "How fast"); phase 1b, the console drawing, not tried yet |
| The MiSTer with SNAC | with a StickS3 (2026-12-10): the demo drawn and scrolled smoothly, whole and in order at 120 to 960 characters a second; a C64 BBS over telnet, its art right in one colour. 2026-12-11: C64 BBSes' art in colour, with sprites, right and steady; clears and the settings blank the screen at once; the board's replies in time (0 to 5 exchanges in 120 lost) |
| PETSCII | the interpreter and the keyboard's codes, tested on the computer (`tests/test_term_petscii.py`); a 40-column PETSCII BBS on the MiSTer: its text, its art and the cursor's positioning right, once the BBS's change of character set was taken as a C64 takes it |
| The PETSCII fonts | both sets drawn (`fonts/petscii-upper.txt`, `petscii-lower.txt`), the ROM's drawing of every code of each font byte for byte as the model's (py65), the demo's box of graphics in Mesen, a BBS's art on the MiSTer |
| Colour | colour proper and colour sprites: tested on the computer (`tests/test_term_colour.py`), py65 (the ROM's sprites against the model) and Mesen; good on the MiSTer with SNAC (2026-12-11), as an NROM ROM, where complex art's last rows showed wrong |
| The MMC5 | a page of tiles for every 4 rows, a palette for every place (`PLAN.md`, "MMC5"): tested on the computer and py65; in Mesen through the bridge, all 16 of a test BBS's C64 pictures drawn right to the bottom of the screen; on the MiSTer with SNAC and a StickS3, works well (2026-12-14). Not yet on a real NES |
| Telnet and raw TCP | tested on the computer against a stand-in BBS (`tests/test_term_telnet.py`); a real BBS on the MiSTer with SNAC and a StickS3 (2026-12-10); in Mesen through the bridge, on a socket of the computer's |
| The settings screen and phone book | tested on the computer (`tests/test_term_menu.py`) and in Mesen; on the MiSTer with SNAC, Select opened it and the session went on after it (2026-12-10), Ctrl-Esc too (2026-12-11). Its changes of 2026-12-11 (no demo, Maximum to 2400 baud, `<` and `>`, hints) on the computer and in Mesen |

## Building

Needs [cc65](https://cc65.github.io/) (`ca65`, `ld65`), a C compiler,
Python 3, and nesp32, the top of this repository (or `NESP32=`).

```sh
make            # build/nesterm.nes, its fonts from fonts/
make fonts      # build/fonts.png: the fonts drawn, to look at
make test
```

`build/nesterm.nes` is mapper 5 (MMC5) with 32 KB of PRG and 32 KB of
CHR RAM (a NES 2.0 header), in the MMC5's extended attributes' mode: a
flash cartridge or emulator must run that. The Everdrive N8 clone and the
MiSTer do (`make chr-test` builds the ROMs that tried them). It needs a
nesp32 with this firmware: on its own it shows a blank screen. `make WORK=5` builds one that draws 5 groups a
frame, not 4 (PLAN.md, "How fast").

In Mesen, with no hardware:

```sh
make -C ../.. host
python3 ../../tools/mesen_run.py build/nesterm.nes --bridge --frames 1500 --shot 1500
```

In Mesen with its window, `host/mesen/nesp32.lua` (the repository's
`host/mesen/README.md`) runs the firmware's TERM behind the console, with
the computer's keyboard as the Bluetooth one (typing mode) and a real
connection: a BBS typed on the settings screen is called from this
computer. Its settings and phone book are kept in the bridge's data
folder, and so is what the BBS sent on the last connection,
`term-in.bin`, as it came (telnet's commands and all), for looking into
what the screen made of it.

## Using it

A Bluetooth keyboard paired with the nesp32 (in nesp32's Setup, on a
StickS3). NESterm starts at its settings screen:

| Settings screen | Keyboard | Controller |
|---|---|---|
| Choose a line | Up, Down (Tab) | Up, Down |
| Change its value (shown between `<` and `>` while chosen) | Left, Right | Left, Right |
| Type a host or port | the keys; Backspace | |
| Do it (Connect, Hang up, Save, an entry of the phone book) | Enter | A, Start |
| Take an entry out of the phone book (the screen says so on one) | Delete | |
| Back to the terminal | Escape, Ctrl and Escape | B, Select |

In the terminal, Ctrl and Escape, or Select, opens the settings screen
again, on "Back to the terminal" while connected. A connection stays up
while it shows: the BBS's text waits, and
comes once the terminal is back. Its settings take effect at once but for
host, port and protocol, which are the next connection's; a change of
Terminal clears the screen. PETSCII's character set is the BBS's to
choose, as on a C64: a connection starts in upper case and graphics.

Connected, the keys are a C64's (`PLAN.md`, "The keyboard"). With no
connection what is typed comes to the screen, as an echo would.

Text faster than the screen shows it waits on the nesp32: the screen
shows it in its order, as a slower terminal would, every line of it
(`PLAN.md`, "How fast"). Speed (Maximum, or 300 to 2400 baud) holds it
back further, as a modem would. The demo text the tests type with is
not on the settings screen.

## Not done

- The MMC5 on a real NES: built for art over NROM's tiles (12 of a
  test BBS's 16 C64 pictures needed more than 504, and their last rows
  showed scrambled), it works well on the MiSTer with SNAC and a
  StickS3 (`PLAN.md`, "MMC5"); NESterm has not run on the N8 clone in
  a real NES.
- The palettes' search on the board: it was up to 37 ms when a picture
  came, the board's slowest tick (1 exchange in some 1,200 lost). Made
  faster on 2026-12-14 (on this computer from 215 to some 50 us), and
  the colours made nearer a C64's (`PLAN.md`, "Colour reproduction and
  the palettes' search"); not yet timed or seen on a board.
- A second set of pictures to measure the colours on: RapidFire's
  screens were captured once (2026-12-10) and are gone.
- Messages before the nesp32 answers (`NO ANSWER FROM THE NESP32`, `THE
  NESP32 NEEDS AN UPDATE`, `NESTERM NEEDS A BLUETOOTH KEYBOARD`): the
  screen stays blank.
- The background's colour as a setting. (Colour proper and colour
  sprites are built: `PLAN.md`, "Colour".)
- Colours that change as they come, in two cases (`PLAN.md`, "A page
  held back by the Speed setting"). Art longer than the screen: each
  scroll has the colours chosen again, and drawn text changes colour, at
  any Speed. A BBS that is itself slow (a real modem's 1200 or 2400
  bps): the page comes a few characters at a time, so there is nothing
  ahead to choose its colours from, and they change as it comes, as
  they did at a Speed setting before the look-ahead. Holding the page
  longer, or never changing a colour drawn, were measured and not kept
  (`PLAN.md`, "More colour, and colours that hold").
- The look-ahead on the board: its time there, and a look on the
  MiSTer (simulation and Mesen only).
- Before the MMC5 (2026-12-11; since then, the search above): the
  board's ticks still reached some 12 ms while colour art came
  (StickS3 on the MiSTer with SNAC), down from 27 ms, and a
  request during one waits. Exchanges lost were 0.5 in 100 before and
  1 in some 4,800 after. Judged fast enough. Measured with TERM's own
  timing in the log (`PLAN.md`, "For looking at the board"), in a
  batch's making:
  - The palettes' search: under 1 ms mostly, up to some 10 ms when the
    colours change much. It runs up to four rounds a batch. One round a
    batch would bound it to a quarter, but may change the colours while
    art comes; it wants comparing on the computer with screens a BBS
    sent before it is done, since a change there is not seen by eye.
  - Drawing the lines (the tiles each row wants): 4 to 7 ms, every
    window. Not yet broken into its parts.
  - The sprites' planning, about 1 ms, now and then 6; the copies of
    the console's state, about 1 ms. Undoing a lost batch from a record
    of its changes, in place of the copies, was the plan before these
    were measured: it would save about 1 ms.
- A real NES since phase 1; and the bridge with a real BBS in Mesen.
- The settings screen's colours and Backspace's code.
- ANSI and VT100, the cartridge, 80 columns and SSH: the plan's later
  phases.
