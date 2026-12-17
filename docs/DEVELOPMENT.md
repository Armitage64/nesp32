# Building and testing nesp32

What is in the repository, how to build it, what the tests cover, and how
far each part has got. The [README](../README.md) has what the nesp32 is,
and the steps for a first build.

## Building

For working on it, beyond the README's first build: a Python environment
for the tests, and the firmware's code built for this computer.

```sh
git submodule update --init    # the games, nes-radar, and wolfSSL and wolfSSH
python3 -m venv .venv && .venv/bin/pip install -r requirements-dev.txt
make            # build/setup.nes, and the firmware's code for this computer
make cart       # build/nesp32.nes: the cartridge (needs the nes-radar submodule)
make nesterm    # build/nesterm.nes: NESterm, the terminal (not on the cartridge)
make test       # under a minute, on every core (pytest-xdist)
make test-apps  # each program's own tests, on every core
```

The nesp32's firmware is built with ESP-IDF, from `firmware/`
([its README](../firmware/README.md)). Each program in `apps/` has a
Makefile and a README of its own, and so does each sample in
[`samplecode/`](../samplecode): small ROMs written to be read and copied,
a two-player game's lobby and session, an HTTPS fetch, and a Bluetooth
keyboard.

Four programs are other people's, and are not in this repository. Their
code is in submodules in `third_party/`. Three are games with netplay, from
disassemblies, and here is only what puts each on the link and the few
lines that call it, as patches, with each submodule kept at the commit the
patches were made for:
[nes-contra-us](https://github.com/vermiceli/nes-contra-us), vermiceli's,
for [nes-contra](../apps/contra),
[NES-Games-Disassembly](https://github.com/cyneprepou4uk/NES-Games-Disassembly),
cyneprepou4uk's, for [nes-drmario](../apps/drmario), and
[TetrisNESDisasm](https://github.com/CelestialAmber/TetrisNESDisasm),
CelestialAmber's, for [nes-tetris](../apps/tetris). Contra's build also needs a copy of the game, which whoever
builds it supplies. The fourth is [nes-radar](https://github.com/k6lcm/nes-radar),
k6lcm's, for [nes-radar](../apps/nes-radar), which from its 0.5.0 is for a
nesp32 and nothing else: its source has the link in it, and nothing here
patches it. The tests of the firmware's RADAR service run its 0.4.4
server's code beside the service, from a copy in `tests/fixtures`. None of
the games is on the cartridge; NES Radar is, so the cartridge's build needs
that submodule. Nothing else here needs any of the four.

[wolfSSL](https://github.com/wolfSSL/wolfssl) and
[wolfSSH](https://github.com/wolfSSL/wolfssh) (GPLv3, as nesp32 is) are
NESterm's SSH client, in the S3 boards' firmware
(`firmware/components/nesp_ssh`). They are submodules at their release
tags (wolfSSL 5.9.4, wolfSSH 1.6.0), unchanged: the firmware builds the
files it needs of them with its own settings
(`firmware/components/wolfssl/include/user_settings.h`). Building the S3's
firmware needs them, and so does `make test`, whose `tests/test_ssh.py`
builds the client for this computer (`make ssh-try`) and logs in to an SSH
server of the tests' own (asyncssh, in `requirements-dev.txt`). To move
either to a newer release: its submodule to the new tag, then the firmware
built for all three boards and `make test` run.

[Bubble Bobble](../apps/bubblebobble) has no disassembly to start from, so
its build makes one: `tools/convert.py` writes ca65 source of the game
from the copy of it that whoever builds supplies (`baserom.nes`), with the
names and comments of its `tools/game.map` and the addresses its
`tools/trace.py` saw the game run at in the simulation
(`tools/entries.txt`). Neither file holds any of the game. The original
built from that source is checked against the ROM's SHA-512.
[River City Ransom](../apps/rcr),
[Chip 'n Dale Rescue Rangers](../apps/rescuerangers),
[R.C. Pro-Am II](../apps/rcproam2) and
[Life Force](../apps/lifeforce) are built the same
way, each from its own `tools/convert.py`, `tools/game.map` and
`tools/entries.txt`.

[Jackal](../apps/jackal) is built from RayofJay's disassembly, a submodule
at `third_party/NES-Jackal_Disassembly_Fully_Commented`, which is for
ASM6 and leaves out the graphics: its `tools/convert.py` writes ca65
source of it, and takes what the disassembly leaves out from the copy of
the game that whoever builds supplies. The original built from that
source is checked against the ROM's SHA-512.

[Tecmo Super Bowl](../apps/superbowl) is built from bruddog's
disassembly, a submodule at `third_party/Tecmo_Super_Bowl_NES_Disassembly`,
which is for asm6f: its `tools/import.py` read it once, through asm6f's
listing, into `tools/game.map` (addresses, names and comments, none of
the game's bytes), and its `tools/convert.py` makes ca65 source of the
copy of the game that whoever builds supplies with it, in `build/gen`.
The original built from that source is checked against the ROM's
SHA-512.

### Changing a borrowed program's code

NES Radar's is changed in nes-radar itself, and the submodule moved to the
commit ([its README](../apps/nes-radar/README.md) has how). For the three
games, the build copies the submodule's sources into the program's
`build/` (`build/src` for Contra, `build/upstream` for Dr. Mario and
Tetris) and applies its `patches/` there; the submodule is never
written to. Bubble Bobble's, River City Ransom's, Jackal's, Tecmo Super Bowl's, Rescue Rangers', R.C. Pro-Am II's and Life Force's builds apply their `patches/` to a
copy of their converted source, `build/gen` copied to `build/src`. To change what nesp32 adds to their own files, edit the
copies, then

```sh
make patches    # patches/ again, from the copies
make            # before editing the copies again
```

Run `make` after each `make patches`, before the next edit to the copies:
`make patches` can remake a copy from the old patches, and an edit made
to it in between is lost.

A patch is made with no context, so it holds our lines and where they go
and none of the original. That is why each submodule is kept at one commit
(`CONTRA_COMMIT`, `DRMARIO_COMMIT` and `TETRIS_COMMIT` in the Makefiles): the
patches are line numbers in that commit's files. `make clean` will not
delete copies that have changes `patches/` has not.

Bubble Bobble's patches are line numbers in the converted source, so a
change to its `tools/game.map` or `tools/entries.txt`, which moves the
converted lines, can put a patch's lines in the wrong place. After one,
make `build/src` again from `build/gen` with the edits, mark it up to date
(`touch build/upstream.stamp`) before `make patches`, and check the
build: `make patches` first remakes `build/src` from the old patches when
the converted source is newer than it.

### The games' patches for players

Players don't build the games: each game's `dist/` has the netplay ROM
(Family BASIC's ROM) as a BPS patch to the original, which they apply to
their own copy. `make bps` in the app writes it, from the original as
built and verified (Dr. Mario, Tetris, Contra, TMNT II, Bubble Bobble,
Jackal, River City Ransom, Tecmo Super Bowl, Rescue Rangers, R.C. Pro-Am II, Life Force) or from `baserom.nes` (Family BASIC); `tools/gen_patch.py` copies
what it can from the player's ROM and refuses a patch that carries sixteen
bytes in a row of the game. `make web` puts all twelve, as committed, on
the web site's ROM patches page (`patches/`, from
`web/patches/index.html`), which says which release of each game a player
needs and how to apply the patch. The site's workflow has no copy of any
game, so it builds none of the patches: after a change to a game, run
`make bps` and commit what it writes. `tests/test_patch.py` in each app
fails while a patch is out of date. Each patch's entry in `PATCHES` in
`tools/gen_web.py` gives the first firmware release it works with
([RELEASING.md](RELEASING.md)). A new game's patch needs an entry there
and a card on `web/patches/index.html`, or the site's build stops.

### Versions and releases

The firmware and the cartridge are released together, as a tag on main
cut by `tools/release.py`, and the web site has the latest release.
[RELEASING.md](RELEASING.md) has how. A pull request that changes
something a player or a ROM sees adds a line to `CHANGELOG.md` under
Unreleased.

## The cartridge

![The cartridge's menu](cart-menu.png)

One ROM with every program in the [README](../README.md)'s table but the
two games, and a menu that is up at power-on: Up and Down, and A or Start
to run a program. Reset is the menu again. Each program is built from its
own directory in `apps/`, with its own Makefile, into `build/cart/`.

### Buttons

Every program on the cartridge works the controller the same way:

| | |
|---|---|
| **A** | OK: choose, play, look up, type the key |
| **B** | back a step, from a deeper screen to the one before; on a keyboard, delete. Never out of the program |
| **Start** | start, or send what was typed where A and B are for typing |
| **Select** | the cartridge's menu, from any screen the program reads the controller on. Built by itself, a program has none, and Select does nothing |

B never leaves a program so that pressing it again and again, to get
out of a screen several steps in, stops at the program's first screen
instead of throwing away what was on the way there. A program's first
screen says `SELECT : MENU` at its foot on the cartridge, beside what A
does, written `A : PLAY`, a space either side of the colon and three
between one button and the next. Deeper screens say what B does. Setup
keeps its Quit, under its menu's other lines, and Bluesky its own short
help, `Sel:menu`, for want of room. NESpedia's reader is the one screen
where Select is not the menu: there it is back to the search, and A and B
page down and up through the article.

While sampled sound plays (the Jukebox, NESradio) only A can be read,
since the controller is read on the line the samples come in on: B and
Select work again once A has stopped or paused it.

It is an MMC1 (mapper 1) with 256 KB of PRG and 128 KB of CHR ROM and no
memory. Set to 32 KB of PRG and 8 KB of CHR, an MMC1 is an NROM to a
program that never writes to it, so the six programs that are each an NROM are
on it as they were built, their serial routines on the
pages they were timed on. `nes/cart/gen_cart.py` has where everything is
and the few bytes that are not as built: six in each program's padding and
its reset vector, which make reset the menu.

A program that fits in 16 KB is built as an NROM-128, one bank, to leave
room on the cartridge (five banks are free), and NES Radar's build for it
is one bank too. An NROM-128 has its bank at `$C000` and again at `$8000`;
on the cartridge the MMC1 has the setup ROM at `$8000` under it instead,
so a program in one bank may read nothing below `$C000`, and the tests
hold each one to that. A program of 32 KB starts at an even
bank, since the MMC1 leaves out the low bit in that mode.

NES Radar is not an NROM: it has two pages of tiles, its
splash's and its scope's, and changes between them. By itself it is a
CN-ROM, whose latch is a write to the ROM, and on an MMC1 that write would
go to the mapper and move the banks from under it. So the cartridge has a
build of its own (`make cart` in [nes-radar](../apps/nes-radar)), which
asks the MMC1's CHR register for the page it wants, five writes, and is
told when it is built where its two pages are. It is the one program the
mapper hears from, and the tests hold it to that register and no other.

The menu is in the last bank, which is the one an MMC1 has at `$C000` when
the power comes on. Emulators do that, and most of the chips; one that did
not would not start this cartridge.

## Logs and crash dumps

A nesp32's log is on its USB serial port. `firmware/deploy.sh watch`
prints every connected board's without restarting it; `idf.py monitor`
restarts the board when it opens the port. When a ROM says hello the log
names it (`radio: app TSBO version 1`), and the nesp32's screen does too.

**A desync's dump.** A netplay ROM whose digest differs from the other
console's sends its 2 KB of RAM to its nesp32 (PEER's DUMP) before it
gives the session up: Tecmo Super Bowl, Bubble Bobble, Rescue Rangers, R.C. Pro-Am II and Life Force do. The nesp32
writes it to its log at once, a heading that names the ROM and the tick,
32 lines of 64 bytes in hex and `dump end`. With both consoles' dumps,
the bytes that differ are where the two games parted
([MULTIPLAYER.md](MULTIPLAYER.md) has how Bubble Bobble's first ones were
read).

**The kept dump.** The nesp32 also keeps the last whole dump in its flash
(NVS, `dumphead` and `dumpram`; `firmware/components/nesp_services/kept.c`
and the hal's `dump_last` and `dump_keep`), with its tick, the ROM and the
firmware's version, and says it again in its log a second after it starts
and a second after a ROM says hello, then every minute, five times. So a
dump from a game played with no computer on the cable can be had later:
switch the console on again, or reset the nesp32, with the log open. The
lines' exact form is in [PROTOCOL.md](PROTOCOL.md), "A kept dump".

**For players: the web site's log page** (`web/log/`, pull request #105):
the log recorded in the browser over Web Serial (Chrome, Edge or Opera on
a computer), with no ESP-IDF. It keeps the last 10 recordings in the
browser, finds each dump, live or kept, and counts it once, and **Report
the problem** opens a GitHub issue with the dump, the game and the
firmware's version in it, and copies the log's end to paste below. The
page's open of the port does not restart the nesp32; **Restart the
NESP32** does (RTS high 100 ms, DTR low, as esptool does), for a kept dump
when the console is not to hand. `tests/test_web.py` holds the page to its
build.

**A console that stops: Tecmo Super Bowl's debug build.** A dump needs a
console that is still running. One that freezes, or crashes into its
reset, sends nothing, and the other only says `OTHER STOPPED`. For those,
`make -C apps/superbowl` also builds `build/superbowl_net_debug.nes`, the
netplay ROM assembled with `NET_DEBUG` (beside `superbowl_net.nes`, the
ROM for players, and `superbowl_net_slow.nes`). The debug build keeps, in
the save RAM past the game's save (from $7FA2, which the game's clear of a
damaged save leaves alone), what the console last did:

| Row on NETWORK GAME | Kept | Its 12 bytes |
|---|---|---|
| 25 | `net_resets`: what the last reset found, before the game's reset cleared the RAM (`net_reset_keep`, from the game's `RESET_START`); the reset before it is kept too, not shown | the stack pointer, `net_mode`, `net_tick`, `net_silent`, `TASK_BUSY_FLAG`, `net_nmi_busy`, the two banks' shadows, and the stack's top 4 bytes |
| 26 | `net_crumb`: where the last session NMI that came to the exchange found the console (`net_nmi_read`) | the stack pointer, the tick, the two banks' shadows, and the stack's top 8 bytes |
| 27 | `net_beat`: the session NMIs since that one, lags and those with a task at work (`net_beat_keep`) | how many (16 bits, low byte first), then the last one's pushed flags and return address (low, high), `TASK_BUSY_FLAG`, `SOFT_PPU_CTRL`, `SOFT_PPU_MASK`, the stack pointer, the two banks' shadows, `CURRENT_TASK` |

To read them: put the debug ROM on the console, play, and after a stop
press the console's Reset, then open NETWORK GAME from the title. Rows 26
and 27 are in the battery-backed save RAM and outlast anything; row 25 is
what the console's RAM held at the Reset, so switching it off instead
loses that row, and on a flash cartridge whose Reset goes through its own
loader (the N8 clone multicart's), which clears the RAM, row 25 is the
loader's leftovers and only 26 and 27 tell. The
rows are in hex, four bytes to a group. A count in row 27 that is small,
with no NMI after the one it names, says the NMI stopped or the CPU did;
a large one, that the console ran on outside the exchange. The README's
"What has been learned" reads one through, the MiSTer's rows that found
the NMI taken as PPUCTRL turned it off.

The recording costs some 100 cycles in the NMIs that do not exchange, and
none in those that do (the first split comes in them). The ROM for
players has none of it: its rows are blank and it writes nothing there.
The two play the same game, and a session may have one of each.
`tests/test_menu.py`'s `test_a_reset_in_play_is_kept_for_the_menu` holds
both builds to that. The other netplay games have no debug build yet.

## How far each part has got

Each program's README has its own status, with the figures from hardware.
What is still to do on the hardware and the firmware is in
[TODO.md](TODO.md).

| Part | State |
|---|---|
| The protocol ([`PROTOCOL.md`](PROTOCOL.md)) | version 1: frames, short frames, hello, and the services SYS, NET, RAW, PEER, DIAG, KBD, HTTP, JUKE, WIKI, RADAR, TUNER, WEATHER, BSKY and TAPE |
| The link and services in C (`firmware/components/`) | done; tested on a computer |
| The console's library (`nes/lib/`) | done; every read and write timed on py65 |
| The firmware (`firmware/main/`): UART, Wi-Fi, HTTPS, the screen, the files, the USB drive, the connection to another nesp32 | working on a StickS3 and on a StickC Plus2, with the MiSTer and with a real NES ([its README](../firmware/README.md)) |
| The nesp32's files, in a FAT filing system, with rips converted on the nesp32 itself | working on hardware: written over USB with `tools/put_files.py` to a StickC Plus2, and copied to a StickS3 as a USB drive |
| A computer in place of a nesp32 (`host/serial_host.py`) | written, not run on a cable |
| A nesp32 in the Mesen emulator ([`host/mesen/`](../host/mesen)): a Lua script and a bridge to the firmware's code, with the computer's keyboard as the Bluetooth keyboard | working in MesenCE: the cartridge's programs, HTTP, the keyboard, and PEER (Tetris and River City Ransom against a nesp32 on a real NES, Dr. Mario between two headless MesenCEs; [its README](../host/mesen/README.md)) |
| The cartridge (`nes/cart/`): eight programs and a menu, on an MMC1 | working on hardware with the first five, a real NES and the MiSTer, with each board. NESradio, Weather and Bluesky start from the menu on a simulated console; the cartridge with them has not yet run on hardware |
| [Setup](../apps/setup), SYS, NET, DIAG | working on hardware |
| A Bluetooth keyboard: KBD, [Setup](../apps/setup)'s screen for it and its Wi-Fi password, [NESpedia](../apps/wiki)'s search and reader, and [Weather](../apps/weather)'s zip code; every program on the cartridge asks for KBD, to keep the keyboard connected, and takes its keys as the controller's buttons (NESradio's until its station plays) | working on hardware: a StickS3 with a Logitech MX Keys S, paired from Setup, typing NESpedia's searches and Weather's zip codes, and paging NESpedia's articles |
| [NESpedia](../apps/wiki), WIKI | working on hardware |
| [Jukebox](../apps/jukebox), JUKE and RAW | working on hardware |
| [Throughput](../apps/throughput), RAW | working on hardware |
| [Dr. Mario](../apps/drmario) and [Contra](../apps/contra), PEER | working on hardware, two consoles on one network |
| [Tetris](../apps/tetris), PEER | the game for two, finished, and a session, on two simulated consoles; not yet on hardware |
| [NES Radar](../apps/nes-radar), RADAR | working on hardware |
| [NESradio](../apps/npr), TUNER | working on hardware, and for long runs |
| [Weather](../apps/weather), WEATHER | working on hardware, the ROM by itself |
| [Bluesky](../apps/bluesky), BSKY | on a simulated console against the firmware's code; not yet on hardware |
| [Family BASIC](../apps/family-basic), KBD (and its KEYS_ALL) | a prototype, working on hardware, the MiSTer and an EverDrive N8: programs typed in on a Bluetooth keyboard, every key of the Famicom's that a computer's has, edited and run, and kept over a reset (on the N8, after `SYSTEM`) |
| [Tecmo Super Bowl](../apps/superbowl), PEER and its SAVE ops | working on hardware, a real NES and the MiSTer, two consoles by room code: the save copied, whole season games played; one console stopped after a play now and then, which a fix (November 2026) has not had since in two whole games |
| [Chip 'n Dale Rescue Rangers](../apps/rescuerangers), PEER | working on hardware (November 2026), the line at 14 cycles a bit, with the faster ways through three of the game's routines; in the simulation, the first level for two and the menu. A game over, the later zones and the end not tried yet |
| [R.C. Pro-Am II](../apps/rcproam2), PEER (and its WIDE) | working on hardware (November and December 2026), a real NES against a second real NES and against Mesen, the line at 14 cycles a bit, an MMC5: whole games in step, races, the shop, the continue screen and a game over |
| [Life Force](../apps/lifeforce), PEER | working on hardware (December 2026), a real NES and the MiSTer with firmware 0.5.0, two consoles in a session, the line at 14 cycles a bit: played through to the end, and every stage again with its debug build; the status bar's split from the MMC3's IRQ |
| [Family BASIC](../apps/family-basic)'s SAVE and LOAD, TAPE | working on hardware, the MiSTer and a real NES: a program saved, the console reset, and loaded again; BG GRAPHIC's not tried |
| [NESterm](../apps/nesterm), TERM and KBD | working on the MiSTer with SNAC and a StickS3 (December 2026): C64 BBSes over telnet in PETSCII and colour, ASCII and ANSI at 80 columns, the settings and phone book; SSH logins to a server on a StickS3, at the terminal, the server's key kept and checked. Runs on a real NES too, with an EverDrive N8 replica whose firmware has a third-party update for MMC5. A BBS's SSH not tried. Its [user manual](../apps/nesterm/MANUAL.md) |

## What is where

| Path | Purpose |
|---|---|
| `proto/nesp.toml`, `tools/gen_proto.py` | the numbers both ends share, and the C, ca65 and Python files written from them |
| `docs/` | the protocol, the wiring, this file, the hardware and firmware to-do list, and write-ups of bugs found on hardware |
| `firmware/components/nesp_core` | frames, CRC, services' registry |
| `firmware/components/nesp_services` | every service, the text code WIKI lays articles out with, the MP3 decoder TUNER plays a station with, and the last crash dump kept over power-off (`kept.c`) |
| `firmware/main` | the board: UART and link task, Wi-Fi, HTTPS fetches, the connection to another nesp32, files, screen and buttons |
| `hardware/` | the hat's board, its parts and pictures |
| `web/` | the product page, the page that flashes a nesp32 from a browser, and the one that records its log and reports a crash (`web/log/`) (`make web`); `.github/workflows/web.yml` puts the site on GitHub Pages with the latest release's firmware and cartridge ([RELEASING.md](RELEASING.md)) |
| `VERSION`, `CHANGELOG.md` | the version of the firmware and the cartridge, and what changed in each release ([RELEASING.md](RELEASING.md)) |
| `tools/put_files.py` | puts the jukebox's tracks on a nesp32, over USB, for a board that cannot be a drive |
| `tools/zophar_probe.py` | runs the firmware's reading of Zophar's Domain (`zophar.c`, for the jukebox) against the real site, by hand, to see that it still reads it |
| `tools/lcd.py` | pictures of the nesp32's own screen, for trying a layout before flashing it |
| `nes/lib/nesp.inc`, `nes/lib/gen_link.py` | the console's library, and its cycle-timed serial routines |
| `apps/` | the programs, a directory each |
| `third_party/` | the games' disassemblies, nes-radar, and wolfSSL and wolfSSH (NESterm's SSH), as submodules; and minimp3, the MP3 decoder (CC0), as a file |
| `nes/cart/` | the cartridge: its menu, and the tool that puts the programs on it |
| `host/nesp_host.c`, `host/nesp.py` | the firmware's code as a library for this computer, with a stand-in for the hardware |
| `host/serial_host.py` | that, on a USB serial cable in place of a nesp32 |
| `host/mesen/` | that, in the Mesen emulator: `nesp32.lua` on controller port 2, and `nesp32_bridge.py`, the nesp32 it talks to, which the script starts and which stops after Mesen does |
| `tools/mesen_run.py`, `tools/mesen_pair.py`, `tools/mesen_soak.py`, `tools/png_diff.py` | Mesen with no window: a ROM with presses, shots and RAM (`--bridge` for a nesp32); two Mesens in a session at the console's frame rate, each driven by the game's own Lua script; two at full speed with random buttons, for desyncs; and which pixels of two shots differ ([host/mesen/README.md](../host/mesen/README.md)) |
| `host/peer_net.py` | for it, PEER's connection to another nesp32 on this computer's sockets, and an opponent who never presses a button |
| `host/peer_player.py` | a second player with no second console: the other nesp32 and its console, for trying a netplay ROM on one NES, in a room at the real rendezvous or by address. `--app` is the game's id (TMN2, CNTR, DRMA, TTRS, BUBL, JACK); each game's version is its builds' own (`VERSIONS`), and a room is met only at the same one |
| `tests/console.py`, `tests/wire.py`, `tests/drive.py` | a console on py65, the serial line, and a hand on the controller |

## Tests

```sh
make test
```

`make test` runs them on every core (pytest-xdist): `tests/conftest.py`
builds the host library once, and the ROMs once under a lock, in a
directory the workers share. `make test-apps` runs each program's and
sample's own tests the same way, one after the other
(`make test-apps APPS="jackal contra"` for some), and `make test-all` runs
both. `conftest.py` at the top keeps each test's time in pytest's cache,
and the next run starts with the longest, one to a worker, so the run does
not end waiting on one. Plain `pytest` runs them one at a time, which is
what to use with `-s` or `--pdb`, or for a file or two.

A program's run on every core ends with its longest test, so a test of
many minutes, whose last stretch adds little that others do not try, is
left out unless `NESP_SLOW_TESTS=1` is set (Tecmo Super Bowl's first
playoff game, some 10 minutes): run them before a release, and after a
change to what they cover.

A new program's tests in `apps/<name>/tests` are found by `make test-apps`
as they are. Written for it, a test has to stand other tests running at
the same time, in other processes:

- No fixed port: bind port 0, or find a free one as
  `tests/test_peer_net.py`'s `free_port()` does.
- No fixed path: what a test writes goes in `tmp_path`, or a directory of
  its own from `tempfile`, never the tree or the home directory.
- What a conftest builds goes in a directory of its own, as each one's
  `build` fixture does: each worker builds its own, or, as
  `tests/conftest.py` does, one builds and the rest wait on a lock.
- No test counts on another having run before it, or after: they are
  started longest first, on whichever worker is free.

- `test_core.py`: the C link and services, bytes in and bytes out.
- `test_link_timing.py`: every sample and every bit of the console's two
  receivers and its sender, at every phase and with the nesp32's clock out.
- `test_link.py`: the ROM and the C code over the line: how soon and how
  late the nesp32 may answer, damaged and lost frames, a nesp32 switched
  off and on.
- `test_text.py`, `test_wiki.py`: an API reply to ASCII to lines of 28, and
  the WIKI service with the test in place of the Internet.
- `test_raw.py`: a run agreed, called off, sent and heard, with the test as
  the clock and the UART, and then on the simulated line at its own rate.
- `test_juke.py`: the playlist as a stream whatever is lost on the way,
  the buttons, and a sound handed to RAW, with the test as the console.
  The jukebox's ROM itself is run against this code in nes-jukebox's tests.
- `test_peer.py`: the lobby, the greetings and the relay of buttons, with
  the test as the network between two nesp32s; a desync's dump to the log,
  and the last one kept in the stand-in's flash and said again at the
  start and at a hello. Dr. Mario's netplay ROM is
  run against this code, on two consoles, in nes-drmario's tests.
- `test_peer_net.py`: a computer's stand-in for that network, on real
  sockets on this machine.
- `test_peer_player.py`: `host/peer_player.py` against a console of the
  test's: the digest sent back, what player 2 does, and each game's
  version held to the apps' sources.
- `test_radar.py`: where an airport is from Wikidata's answer, a reply
  from adsb.fi to a scene and its names, held to the bytes nes-radar's own
  server makes of it and of 40 made up, and the fetches by the clock, with
  the test as both sites. nes-radar's ROM is run against this code in
  nes-radar's tests.
- `test_tuner.py`: a station's stream, an MP3 of a tone, to the tone on
  the line as the console's DAC would have it; a ring that fills and one
  that runs dry; and every way the sound ends. NPR's ROM is run against
  this code in its own tests.
- `test_weather.py`: a place as typed, or a zip code, to where it is and
  its weather to a report, from what Open-Meteo's geocoding and forecast
  sent for a few; the report's name for a place, and its units; every
  weather code's picture; a place that does not exist told from a site
  that is down; the place kept; and the fetches by the clock. Weather's ROM is run against this
  code in its own tests.
- `test_bsky.py`: an account's posts to cards, from what Bluesky sent for
  one; text as ASCII, wrapped and cut; ages and dates; posts offered as
  they come; handles; an account that does not exist told from a site
  that is down; and the favorites, kept. Bluesky's ROM is run against
  this code in its own tests.
- `test_http.py`: an address set in pieces, a GET and the reply as it
  came (its status, whatever it is, its type and length, how long it
  took, and the start of its body), an older fetch refused, and one that
  failed, with the test as the site. The HTTPS sample's ROM is run
  against this code in its own tests.
- `test_put_files.py`: the image of the tracks that goes over USB.
- `test_mesen.py`: `host/mesen/nesp32_bridge.py`, the nesp32 for Mesen: a
  keyboard's reports to characters, held to `firmware/main/keyboard.c`;
  pairing, forgetting and typing through KBD; a ROM's files kept and
  loaded again; fetches as the firmware makes them, with the test as
  the site; a bridge with `--exit-when-idle` stopping once no Mesen
  is connected; and PEER between two bridges, by address and in a room at
  `host/rendezvous.py`'s stand-in, and against the idle opponent.
- `test_vgm.py`: the converter of rips, held to the same bytes as
  nes-jukebox's Python over its rips, over made-up ones, and over 300 made
  at random.
- `test_setup.py`: every screen of the setup ROM worked with the
  controller, to a network joined with a password of every character.
- `test_cart.py`: the cartridge on a console with its mapper: every
  program on it as built, started from the menu, and left by reset, and
  NES Radar's tiles as it asks the mapper for them. It skips without the
  other programs in `apps/`, or without nes-radar in `third_party/`.

The ROM tests need cc65 and skip without it.
