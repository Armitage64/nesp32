# R.C. Pro-Am II for two consoles

Rare's R.C. Pro-Am II (NES, 1992) races up to four cars on one screen,
two of them the players'. This is the work on its netplay ROM for
nesp32: each player on a console of their own, each console with a
nesp32 on controller port 2.

**It is not finished: there is no session yet.** What there is, and what
was tried where:

- The game built from `baserom.nes` byte for byte (`make verify`), with no
  disassembly to start from ("Building").
- The netplay ROM on an MMC5 ("The cartridge"), which with no session
  plays the original game. On hardware (2026-11-30) it played a race on
  the MiSTer and on a real NES with an EverDrive N8 replica.
- In a session, the game going by its ticks and not by the board's speed
  ("Ticks"). Tried only in the simulation.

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
- The switch keeps the carry, as the original's single write does, and
  takes some 40 cycles more.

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

`tests/test_ticks.py` plays the same buttons by the tick on two consoles,
one with its NMIs up to 4,000 cycles longer at random, and holds them to
the same game at every tick, through a race, the screens after it and
the next race, and through the last race and the season's end.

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
- **The game's logic is in its NMI handlers**, in the race and on the
  initials screen at least, so a stall has to leave them out, not only the
  main code.

## To do

The session, the menu and the rest: PLAN.md, "The work, in order", from
step 4.
