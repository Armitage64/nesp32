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

Phase 1b of the plan, the screen drawn by the console, and the first step
of phase 2, the terminal in PETSCII. The nesp32 types a demo text into the
terminal in PETSCII, 240 characters a second, and what is typed on its
Bluetooth keyboard comes to the screen too, as a C64's keys send it. There
is no connection to a BBS yet, and the console's font is still the
placeholder ASCII one: PETSCII's graphics show as one checked sign until
the PETSCII fonts (phase 3).

| Part | State |
|---|---|
| TERM's screen in the firmware | tested on the computer (`tests/test_term.py` at the top of nesp32) |
| The ROM against it | tested on py65 over the simulated line: its drawing byte for byte against the model of it, and the screen against the text; run in Mesen through the bridge at 240 to 960 characters a second, where the text is drawn right and whole |
| A real NES | phase 1 ran there, too slow and out of order (`PLAN.md`, "How fast"); phase 1b, the console drawing, not tried yet |
| The MiSTer with SNAC | phase 1b, with a StickS3: drawn and scrolled smoothly, whole and in order at 120 to 960 characters a second (2026-12-10) |
| PETSCII | the interpreter and the keyboard's codes, tested on the computer (`tests/test_term_petscii.py`); a 40-column PETSCII BBS over telnet on the MiSTer with SNAC and a StickS3 (2026-12-10): drawn smoothly and fast, but its graphics and colours not yet (the placeholder font, phases 3 and 6), and its cursor's positioning not right, being looked into |
| Telnet and raw TCP | tested on the computer against a stand-in BBS (`tests/test_term_telnet.py`); a real BBS on the MiSTer with SNAC and a StickS3 (2026-12-10); in Mesen through the bridge, on a socket of the computer's |
| The settings screen and phone book | tested on the computer (`tests/test_term_menu.py`) and in Mesen; on the MiSTer with SNAC, Select opened it and the session went on after it (2026-12-10) |

## Building

Needs [cc65](https://cc65.github.io/) (`ca65`, `ld65`), a C compiler,
Python 3, and nesp32, the top of this repository (or `NESP32=`).

```sh
make            # build/nesterm.nes, its font from fonts/ascii.txt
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
host, port, protocol and the character set to start in, which are the
next connection's; a change of Terminal clears the screen.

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
- The rest of the plan's phases.
