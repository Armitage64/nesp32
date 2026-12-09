# NESterm

A terminal for bulletin boards on the Nintendo Entertainment System: 40
columns by 25 rows of 6 by 8 pixels, drawn by a [nesp32](../..) on
controller port 2 into the console's CHR RAM. The design, and what comes
next (telnet, PETSCII, colour, ANSI), is in [`PLAN.md`](PLAN.md).

NESterm is this ROM and nesp32's TERM service
([`docs/PROTOCOL.md`](../../docs/PROTOCOL.md)); the console draws nothing
of its own, and asks the nesp32 once a frame for the next writes to its
PPU.

## Status

Phase 1 of the plan: the screen, with nothing behind it. The nesp32 types
a demo text into the terminal, 120 characters a second, and what is typed
on its Bluetooth keyboard comes to the screen too. There is no connection
to a BBS yet.

| Part | State |
|---|---|
| TERM's screen in the firmware | tested on the computer (`tests/test_term.py` at the top of nesp32) |
| The ROM against it | tested on py65 over the simulated line; run in Mesen through the bridge, where the demo's text is drawn right |
| A real NES | the demo runs; too slow, and a row's characters come out of order (`PLAN.md`, "How fast"): the console is to draw the characters next (phase 1b) |
| The MiSTer with SNAC | not tried |
| Telnet, PETSCII, the phone book | not begun (phase 2) |

## Building

Needs [cc65](https://cc65.github.io/) (`ca65`, `ld65`), a C compiler,
Python 3, and nesp32, the top of this repository (or `NESP32=`).

```sh
make            # build/nesterm.nes
make test
make font       # the firmware's term_font.c, from fonts/ascii.txt
```

`build/nesterm.nes` is mapper 0 (NROM-128) with 8 KB of CHR RAM and
vertical mirroring. It needs a nesp32 with this firmware: on its own it
shows a blank blue screen.

In Mesen, with no hardware:

```sh
make -C ../.. host
python3 ../../tools/mesen_run.py build/nesterm.nes --bridge --frames 1500 --shot 1500
```

## Using it

A Bluetooth keyboard paired with the nesp32 (in nesp32's Setup, on a
StickS3):

| Key | |
|---|---|
| Letters, digits, signs | typed on the screen |
| Enter, Backspace | a new line; the last character off |
| Escape | the demo stops, or starts again |
| F1 to F4 | the demo at 30, 120, 240 or 960 characters a second |

At 240 and more the screen falls behind the text, and catches up when it
stops: the link keeps up with 120 characters a second of new text and not with 240
(`PLAN.md`, "How fast").

## Not done

- Messages before the nesp32 answers (`NO ANSWER FROM THE NESP32`, `THE
  NESP32 NEEDS AN UPDATE`, `NESTERM NEEDS A BLUETOOTH KEYBOARD`): the
  screen stays blank.
- The rest of the plan's phases.
