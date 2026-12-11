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

Phases 1 to 3 of the plan: the screen drawn by the console, the
terminal in PETSCII over telnet with its settings screen and phone book,
and PETSCII's two character sets, graphics and all, drawn for 6 by 8
(`fonts/`; `make fonts` draws them to `build/fonts.png`). A C64 BBS's
art shows right on the MiSTer with SNAC, in one colour; colour's first
version is built since, a colour for each square of 16 by 16 pixels,
two to a screen well (`PLAN.md`, "Colour"). What the building and
trying taught is in `PLAN.md`, "What has been learned".

| Part | State |
|---|---|
| TERM's screen in the firmware | tested on the computer (`tests/test_term.py` at the top of nesp32) |
| The ROM against it | tested on py65 over the simulated line: its drawing byte for byte against the model of it, and the screen against the text; run in Mesen through the bridge at 240 to 960 characters a second, where the text is drawn right and whole |
| A real NES | phase 1 ran there, too slow and out of order (`PLAN.md`, "How fast"); phase 1b, the console drawing, not tried yet |
| The MiSTer with SNAC | with a StickS3 (2026-12-10): the demo drawn and scrolled smoothly, whole and in order at 120 to 960 characters a second; a C64 BBS over telnet, its art right in one colour |
| PETSCII | the interpreter and the keyboard's codes, tested on the computer (`tests/test_term_petscii.py`); a 40-column PETSCII BBS on the MiSTer: its text, its art and the cursor's positioning right, once the BBS's change of character set was taken as a C64 takes it |
| The PETSCII fonts | both sets drawn (`fonts/petscii-upper.txt`, `petscii-lower.txt`), the ROM's drawing of every code of each font byte for byte as the model's (py65), the demo's box of graphics in Mesen, a BBS's art on the MiSTer |
| Colour, version 1 | tested on the computer (`tests/test_term_colour.py`) and the demo in Mesen; not yet on hardware |
| Telnet and raw TCP | tested on the computer against a stand-in BBS (`tests/test_term_telnet.py`); a real BBS on the MiSTer with SNAC and a StickS3 (2026-12-10); in Mesen through the bridge, on a socket of the computer's |
| The settings screen and phone book | tested on the computer (`tests/test_term_menu.py`) and in Mesen; on the MiSTer with SNAC, Select opened it and the session went on after it (2026-12-10) |

## Building

Needs [cc65](https://cc65.github.io/) (`ca65`, `ld65`), a C compiler,
Python 3, and nesp32, the top of this repository (or `NESP32=`).

```sh
make            # build/nesterm.nes, its fonts from fonts/
make fonts      # build/fonts.png: the fonts drawn, to look at
make test
```

`build/nesterm.nes` is mapper 0 (NROM-128) with 8 KB of CHR RAM and
vertical mirroring. It needs a nesp32 with this firmware: on its own it
shows a blank blue screen. `make WORK=5` builds one that draws 5 groups a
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
| Change its value | Left, Right | Left, Right |
| Type a host or port | the keys; Backspace | |
| Do it (Connect, Hang up, Save, an entry of the phone book) | Enter | A, Start |
| Take an entry out of the phone book | Delete | |
| Back to the terminal | Escape, Ctrl and Escape | B, Select |

In the terminal, Ctrl and Escape, or Select, opens the settings screen
again. A connection stays up while it shows: the BBS's text waits, and
comes once the terminal is back. Its settings take effect at once but for
host, port and protocol, which are the next connection's; a change of
Terminal clears the screen. PETSCII's character set is the BBS's to
choose, as on a C64: a connection starts in upper case and graphics.

Connected, the keys are a C64's (`PLAN.md`, "The keyboard"). With no
connection:

| Key | |
|---|---|
| Letters, digits, signs | typed on the screen |
| Enter, Backspace | a new line; the last character off |
| Escape | the demo stops, or starts again |
| F1 to F4 | the demo at 120, 240, 480 or 960 characters a second |

At 480 and 960 the screen falls behind the demo's text, which fills its
lines: it shows the text in its order, as a slower terminal would, every
line of it, and the demo waits for it (`PLAN.md`, "How fast").

## Not done

- Messages before the nesp32 answers (`NO ANSWER FROM THE NESP32`, `THE
  NESP32 NEEDS AN UPDATE`, `NESTERM NEEDS A BLUETOOTH KEYBOARD`): the
  screen stays blank.
- The background's colour as a setting. (Colour proper and colour
  sprites are built: `PLAN.md`, "Colour".)
- The settings screen:
  - The demo text taken out, and its item: no longer needed, and offline
    Escape starts and stops it, so a stray Escape (or a keyboard
    reconnecting) starts it unasked.
  - The help line at the bottom taken out.
  - Speed's "As fast as it draws" called "Maximum".
  - Opened while connected, "Back to the terminal" chosen first, not
    "Hang up".
  - Taking an entry out of the phone book shown on the screen, and done
    with the controller too: now only the keyboard's Delete does it, on
    the entry, and nothing says so.
- Speed set to 9600 draws slower than "As fast as it draws" (RapidFire's
  rf3: 352 frames, 211 at full speed, simulated), the colours chosen
  again as a page trickles in (`PLAN.md`, "Speed set"). Not a problem
  at full speed.
- The board's ticks still reach some 28 ms now and then (choosing the
  palettes, searching the tiles), and a request in one waits: split
  them over ticks.
- A real NES since phase 1; and the bridge with a real BBS in Mesen.
- The settings screen's colours and Backspace's code.
- ANSI and VT100, the cartridge, 80 columns and SSH: the plan's later
  phases.
