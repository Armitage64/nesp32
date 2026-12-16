# NESterm

A terminal for bulletin boards on the Nintendo Entertainment System: 40
columns by 25 rows of 6 by 8 pixels (or 80 of 3 by 8, in one colour), in
the console's CHR RAM, with a [nesp32](../..) on controller port 2. The design, and what comes next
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
| A real NES | phase 1 ran there, too slow and out of order (`PLAN.md`, "How fast"); the console drawing (phase 1b on), the MMC5 ROM, runs there on an EverDrive N8 replica whose firmware has a third-party update for MMC5, with a StickS3 (2026-12-14) |
| The MiSTer with SNAC | with a StickS3 (2026-12-10): the demo drawn and scrolled smoothly, whole and in order at 120 to 960 characters a second; a C64 BBS over telnet, its art right in one colour. 2026-12-11: C64 BBSes' art in colour, with sprites, right and steady; clears and the settings blank the screen at once; the board's replies in time (0 to 5 exchanges in 120 lost) |
| PETSCII | the interpreter and the keyboard's codes, tested on the computer (`tests/test_term_petscii.py`); a 40-column PETSCII BBS on the MiSTer: its text, its art and the cursor's positioning right, once the BBS's change of character set was taken as a C64 takes it |
| The PETSCII fonts | both sets drawn (`fonts/petscii-upper.txt`, `petscii-lower.txt`), the ROM's drawing of every code of each font byte for byte as the model's (py65), the demo's box of graphics in Mesen, a BBS's art on the MiSTer |
| Colour | colour proper and colour sprites: tested on the computer (`tests/test_term_colour.py`), py65 (the ROM's sprites against the model) and Mesen; good on the MiSTer with SNAC (2026-12-11), as an NROM ROM, where complex art's last rows showed wrong |
| The MMC5 | a page of tiles for every 4 rows, a palette for every place (`PLAN.md`, "MMC5"): tested on the computer and py65; in Mesen through the bridge, all 16 of a test BBS's C64 pictures drawn right to the bottom of the screen; on the MiSTer with SNAC and a StickS3, works well (2026-12-14); on a real NES with an EverDrive N8 replica whose firmware has a third-party update for MMC5 (2026-12-14) |
| Telnet and raw TCP | tested on the computer against a stand-in BBS (`tests/test_term_telnet.py`); a real BBS on the MiSTer with SNAC and a StickS3 (2026-12-10); in Mesen through the bridge, on a socket of the computer's |
| 80 columns: ASCII/80 and ANSI/80 | the Terminal line's last two (`PLAN.md`, "80 columns"): the wide font (CP437 in 3 by 8, `fonts/cp437-3x8.txt`) in one colour, ANSI's sequences, its colours as light and dark, its answers and keys; tested on the computer (`tests/test_term_wide.py`) and py65 (the ROM's drawing of the wide groups byte for byte as the model's; a full screen in 148 frames); on the MiSTer with SNAC and a StickS3, all four terminal modes worked in everything tried (2026-12-14); on a real NES and in Mesen (2026-12-15). The font itself was judged on a real NES and the MiSTer with a test ROM (`make wide-test`): legible, cramped; art good |
| SSH | on the S3 boards (`PLAN.md`, "SSH as well as telnet"): wolfSSH and wolfCrypt, the server's key trusted at the first login and refused if it changes, the login at the terminal (`login as:`, then the server's own prompts, a password shown as `*` and never kept), the terminal's type `ansi` or `dumb` (not wolfSSH's `xterm`). The client against an SSH server on the computer (`tests/test_ssh.py`: each key exchange, host key and cipher, both logins and their prompts, a wrong answer asked again, a changed key, the size told, 100 KB at once); the settings and the terminal's side against a stand-in (`tests/test_term_ssh.py`); built for the three boards on ESP-IDF 5.5.5, and for the StickS3 on 6.0.3. Logging in to a server worked on a StickS3 (2026-12-15), the password first asked at the settings screen and then at the terminal; the server's key kept with its host and port, chosen from the phone book or typed, and Remove key, tried there too. Measured there, three logins to a server on the LAN: the key exchange 1.34 to 1.40 s, the server's after the password 1.54 to 1.66 s, the client task's stack 5.7 KB of its 16 KB at most (`PLAN.md`) |
| ANSI's strings | a window's title (`ESC ]`, as a shell's prompt sets it) and the other strings, and `ESC (` and the like, read and not drawn (`tests/test_term_wide.py`) |
| The settings screen and phone book | tested on the computer (`tests/test_term_menu.py`) and in Mesen; on the MiSTer with SNAC, Select opened it and the session went on after it (2026-12-10), Ctrl-Esc too (2026-12-11). Its changes of 2026-12-11 (no demo, Maximum to 2400 baud, `<` and `>`, hints) on the computer and in Mesen |

## Building

Needs [cc65](https://cc65.github.io/) (`ca65`, `ld65`), a C compiler,
Python 3, and nesp32, the top of this repository (or `NESP32=`).

```sh
make            # build/nesterm.nes, its fonts from fonts/
make fonts      # build/fonts.png: the fonts drawn, to look at
make test
```

At the top of the repository, `make nesterm` builds the same ROM into
`build/nesterm.nes`, beside the cartridge: the one a release attaches
(`nesp32-nesterm-X.Y.Z.nes`) and the web site's ROMs page offers. Players
don't build it: they download it from there.

`build/nesterm.nes` is mapper 5 (MMC5) with 32 KB of PRG and 32 KB of
CHR RAM (a NES 2.0 header), in the MMC5's extended attributes' mode: a
flash cartridge or emulator must run that. The EverDrive N8 clone, with a
third-party update of its firmware for MMC5, and the MiSTer do (`make
chr-test` builds the ROMs that tried them). It needs a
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

The user manual is [`MANUAL.md`](MANUAL.md); what follows is the short
form.

A Bluetooth keyboard paired with the nesp32 (in nesp32's Setup, on a
StickS3). NESterm starts at its settings screen. Before the nesp32
answers, the screen says why, if it takes long: `NO ANSWER FROM THE
NESP32` (none for a second), `THE NESP32 NEEDS AN UPDATE` (a firmware
with no TERM), or `NESTERM NEEDS A BLUETOOTH KEYBOARD` (none paired, or a
board with no Bluetooth), which Start passes over: the settings screen
and a BBS's art need none.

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

Connected in PETSCII, the keys are a C64's (`PLAN.md`, "The
keyboard"). In ASCII and ANSI, Backspace sends DEL (`$7F`), as xterm and
Linux's console do (Ctrl and H sends BS); Delete sends DEL in ASCII and
`ESC [3~` in ANSI. With no
connection what is typed comes to the screen, as an echo would.

Text faster than the screen shows it waits on the nesp32: the screen
shows it in its order, as a slower terminal would, every line of it
(`PLAN.md`, "How fast"). Speed (Maximum, or 300 to 2400 baud) holds it
back further, as a modem would. The demo text the tests type with is
not on the settings screen.

## Not done

- The update message before the nesp32 answers (THE NESP32 NEEDS AN
  UPDATE) on a console: tested on py65. NO ANSWER FROM THE NESP32 seen
  on the MiSTer (2026-12-14), NESTERM NEEDS A BLUETOOTH KEYBOARD on a
  console (2026-12-15).
- Colours that change as they come, in two cases (`PLAN.md`, "A page
  held back by the Speed setting"). Art longer than the screen: each
  scroll has the colours chosen again, and drawn text changes colour, at
  any Speed. A BBS that is itself slow (a real modem's 1200 or 2400
  bps): the page comes a few characters at a time, so there is nothing
  ahead to choose its colours from, and they change as it comes, as
  they did at a Speed setting before the look-ahead. Holding the page
  longer, or never changing a colour drawn, were measured and not kept
  (`PLAN.md`, "More colour, and colours that hold").
- The board's time with colour art (StickS3 on the MiSTer with SNAC,
  2026-12-14): the slowest tick 16.3 ms, no exchange lost in some
  6,900; judged fast enough. The palettes' search is at most 11.6 ms
  (it was 37; `PLAN.md`, "Colour reproduction and the palettes'
  search"); the rest is mostly drawing the lines (the tiles each row
  wants), up to 9 ms, not yet broken into its parts. Undoing a lost
  batch from a record of its changes, in place of the copies of the
  console's state, would save about 1 ms.
- The bridge with a real BBS in Mesen.
- ANSI's scroll regions (`r`), its modes (`h`, `l`, the cursor hidden
  among them), and iCE colours are not drawn.
- SSH on a board: a BBS's SSH (Synchronet's or Mystic's), and a server
  with an RSA host key or Diffie-Hellman, the slow cases (the log names
  what each login agreed). Keepalives of SSH's own (TCP's are on), and a
  key of the nesp32's own for logging in without a password: not done.
- SSH in Mesen: the bridge offers telnet and raw TCP only
  (`host/mesen/nesp32_bridge.py`). To add: nesp_ssh with wolfSSL and
  wolfSSH built as a library for the computer (as `make ssh-try` builds
  them), and the bridge running a session on its socket in a thread, as
  `firmware/main/client.c` does, so that Mesen tries the firmware's own
  client against a real server or BBS.

### Stretch goals

Past what NESterm set out to be; kept here so they are not lost.

- Scrolling back through what has left the screen, a page at a time.
  Looked at (2026-12-16), not started: firmware only (`term.c`, some 250
  to 400 lines), no change to the ROM, as the settings screen already
  shows other text in place of the terminal's and goes back to it
  (`menu_on`, a wipe, the screen drawn again). The terminal keeps only
  its 25 lines and 25 before them, so the lines that leave the top go
  into a ring of their own, in PSRAM (160 bytes a line at 80 columns:
  500 lines are 80 KB), emptied when the emulation changes. A page back
  copies its 25 lines to a view the drawing reads in place of the
  terminal's (`line_groups`, `line_colours`, `counted`, `look_ahead`),
  with the cursor hidden; a page forward at the bottom goes back to the
  live screen. ANSI/80 sends Page Up and Down to the BBS (`ESC [V`,
  `ESC [U`), so the keys are Shift and Page Up or Down (a key of
  `keyboard.c`'s, as Shift and Home is); the plain keys could do it in
  PETSCII and ASCII. Each page costs a whole redraw, as a BBS's clear
  does, a few frames; a line at a time would need the ROM to step its
  scroll back. To decide: whether text that comes while looking back
  waits (as it does behind the settings screen) or brings the live
  screen back; whether a clear keeps the screen it clears (BBS menus) or
  only lines scrolled off are kept; and whether something shows how far
  back the view is (all 25 rows are text).
- File transfers (XMODEM, Punter), to the nesp32's drive.
- UTF-8: ANSI/80 draws each byte as CP437, as BBSes
  send it, so a Unix system in a UTF-8 locale draws its boxes wrong
  (dpkg-reconfigure's, say). With `TERM=ansi`, ncurses sends `┌` as
  `C3 9A` there, CP437's `DA` taken as Latin-1 and sent as UTF-8, and as
  `DA` in the C locale (ncurses on a Mac); Linux's ncurses and
  whiptail's slang not yet captured. UTF-8 can't always be decoded:
  BBS art has pairs that are UTF-8 too (`─┐` is `C4 BF`). The idea: a
  Terminal value of its own, UTF-8/80, ANSI/80 with UTF-8 decoded to
  the CP437 glyphs nearest (kept in the entry's Terminal, so the phone
  book's layout stays). For now, `LANG=C` on the server draws the boxes
  right: dpkg-reconfigure tzdata's, tried on hardware (2026-12-15), with
  the column, row and repeat they need (a1fd110).
- VT100, a Terminal value of its own (`PLAN.md`'s phase 7).
- NESterm on nesp32's cartridge: it needs the MMC5, and whether the
  cartridge moves to it is not decided (`PLAN.md`, "The cartridge,
  later").
