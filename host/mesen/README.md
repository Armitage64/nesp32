# Mesen: a nesp32 in an emulator

A nesp32 on controller port 2 of [MesenCE](https://github.com/nesdev-org/MesenCE),
with no hardware: the cartridge's programs, and any ROM written for a
nesp32, run in the emulator against the nesp32's own firmware, and reach
the Internet. Made for [issue #45](https://github.com/Armitage64/nesp32/issues/45).

Two parts, which talk over a TCP connection:

- **`nesp32.lua`** runs in Mesen's Script Window, in a stock Mesen. It is
  the console's end of the controller port's two wires: it hooks `$4016`
  writes (OUT0, bit 0) and `$4017` reads (D0, bit 0), and times each
  with the CPU's cycle count. Every change of OUT0 goes to the bridge
  with its cycle; the bridge says which bytes go on D0 and when, and
  every read of `$4017` is answered from that.
- **`nesp32_bridge.py`** is the nesp32. It runs the firmware's link and
  services as `make host` builds them for a computer (`build/libnesp_host`,
  through `host/nesp.py`), behind the serial line's model the tests use
  (`tests/wire.py`). The hardware under them is this computer's: real
  HTTPS fetches (with a stream's titles, and HTTP's status and headers),
  real time, a Wi-Fi network that is always joined, the computer's
  keyboard as the Bluetooth keyboard, the files a ROM keeps, and the
  connection to another nesp32 for the games for two (PEER).

The board's clock is the console's CPU cycle count, so the link's timing is
the same as the tests model it, whatever speed Mesen runs at.

## Status

| Part | State |
|---|---|
| The link: the cartridge's menu and programs get past WAITING FOR LINK | working in MesenCE on Windows, with the bridge on Linux, and in a headless MesenCE on Linux |
| Setup, NES Radar, NESradio (sound and titles), Weather | working |
| HTTP (the HTTPS sample's 200 and 404) | working |
| The Bluetooth keyboard (KBD): pairing in Setup, forgetting, typing in Setup, Weather and the keyboard sample, Ctrl with a key, keys held down | working in a headless MesenCE on Linux; tested against KBD in `tests/test_mesen.py`; not yet tried on Windows |
| What a nesp32 keeps over power-off, across restarts of Mesen (`bridge-data`) | the paired keyboard and NES Radar's airport tried; Weather's place and Bluesky's favorites tested in `tests/test_mesen.py` |
| Family BASIC's SAVE and LOAD (TAPE) as files | tested against TAPE in `tests/test_mesen.py`; not yet tried with the game |
| PEER (the games for two): hosting and joining by address and by a room's code, the idle opponent | Tetris and River City Ransom played between Mesen and a nesp32 on a real NES; Dr. Mario played in two headless MesenCEs on macOS, joined by address, some 1330 ticks in step (five digest checks), and against `--peer idle`; tested by address and in a room in `tests/test_mesen.py`; R.C. Pro-Am II against a real NES and between two headless Mesens (`tools/mesen_pair.py`), with the line at the session's own 14 cycles a bit since #118 (before it, every session fell back to 21 after some 4 s of stalls); not yet tried in a room between two Mesens, or with Contra, TMNT II, Bubble Bobble or Jackal |
| Save states, rewind | not supported (Known limits) |
| The script starting and stopping the bridge | working in a headless MesenCE on macOS, also with the script named as the Script Window names it (its file's name alone); not yet tried in Mesen's window, on Linux, or on Windows (`BRIDGE_COMMAND`) |

## Setting up

### 1. The bridge

It needs Python 3 and a C compiler for the firmware's code: Linux, macOS,
or WSL on Windows. From the top of this repository, once:

```sh
make host                    # on Linux: make host CC=clang
```

On macOS and Linux that is all: `nesp32.lua`, run from its place in this
repository, starts the bridge itself when none answers, and the bridge
stops 5 seconds after the script or Mesen does (`--exit-when-idle`). Its
log is `bridge.log` in Mesen's folder for the script's data (on macOS
`~/Library/Application Support/Mesen2/LuaScriptData/nesp32/`), and the
script's message at the top of the screen names it while the bridge does
not answer. What the nesp32 keeps over power-off (below) a bridge the
script starts keeps in `bridge-data` in the same folder, so a paired
keyboard is still paired the next time Mesen starts. When a netplay
session's games differ, the last dump of the console's RAM (PEER's DUMP,
which a nesp32 keeps in its flash) is kept there too, as
`kept-dump.bin` with its tick and app in `kept-dump.json`, and its lines
are in `bridge.log` as a nesp32 writes them to its serial port.
Settings at the top of `nesp32.lua`: `BRIDGE_START = false`
to start it by hand, `BRIDGE_DIR` for a script copied away from the bridge (Mesen's Script
Window gives a script only its file's name, so the script finds its
folder in the window's recent scripts, in Mesen's `settings.json`),
`BRIDGE_PYTHON`, `BRIDGE_DATA` for another folder for what is kept (or
`false` for none: then it is forgotten when the bridge stops), and
`BRIDGE_ARGS` for the options below. A bridge already running, started by
hand, is used as it is and keeps running, with what it was started with.

On Windows the bridge is in WSL, so the script starts it only with
`BRIDGE_COMMAND` set, such as
`"wsl.exe python3 ~/nesp32/host/mesen/nesp32_bridge.py"`; this has not
been tried yet. There the script names no folder for what is kept
(Mesen's is a Windows path, which WSL's Python cannot use): set
`BRIDGE_DATA` to one in WSL, such as `"~/nesp32-mesen"`. Otherwise start
it by hand, as anywhere:

```sh
python3 host/mesen/nesp32_bridge.py
```

It listens on port 7878 (`--port`), on this computer alone (`127.0.0.1`).
In WSL 2 the bridge is reached from Windows at `127.0.0.1` as it is. To run
it on another computer on the network, start it with `--host 0.0.0.0` and
set `BRIDGE_HOST` at the top of `nesp32.lua` to that computer's address;
anyone who can reach the port can then use the bridge, and have it fetch
for them, so do that only on a network you trust.

The bridge fetches `http` and `https` addresses alone, as the firmware
does, and follows a redirect only to one of those: a ROM cannot have it
open a file on this computer.

`--data DIR` keeps what a nesp32 keeps over power-off in that directory:
which keyboard is paired, a ROM's files (Family BASIC's SAVE), and what
the programs keep, as a nesp32 does: NES Radar's airport, Weather's place
and Bluesky's favorites (`kept.json`). Without it they last as long as the
bridge runs, over a reset of the console but not a restart of the bridge.

The log says what the console asked of the radio, every fetch (with any
key, token or password in its address left out), and each pairing.

### 2. Mesen, once

MesenCE is best: it has `emu.getCpuCycleCount()` and `emu.getPressedKeys()`.
A Mesen 2 without the first works, from `emu.getState()["cpu.cycleCount"]`,
but that copies the whole state at each of thousands of calls a frame, so
NESradio's sound may stutter.

- **Settings > Input**: controller **port 2** to **None**. The script is
  port 2.
- **Debug > Script Window**, then the gear (Settings): tick **Allow access
  to I/O and OS functions** and **Allow network access**. The script
  reaches the bridge with Mesen's own LuaSocket.
- **Settings > Audio**: turn off the option that lowers the volume while
  Mesen is in the background, or NESradio is very quiet whenever another
  window has focus.
- For typing (below): **Settings > Preferences > Shortcut Keys**, clear the
  shortcuts on keys that will be typed. Mesen's own are Esc (pause), Tab
  (fast forward), Backspace (rewind), `` ` `` (one frame), `-` and `=`
  (speed), F1 to F8 (load a state), Shift and F1 to F7 (save one), F9 to
  F12, and Ctrl with R, T, S, O or L. The script cannot keep a key from
  them: Esc pauses the emulator even in typing mode.

### 3. Playing

1. Load the cartridge (`build/nesp32.nes` from `make cart`, or the one on
   the [home page](https://nesp32.retrobits.tv/)), or any ROM for a nesp32.
2. Open `nesp32.lua` in the Script Window and run it. The log says
   `NESP32: started the bridge` if it had to, then
   `NESP32: connected to ...`, and the programs get past WAITING FOR LINK.

The nesp32's own two buttons are **Insert** (A) and **Delete** (B), out of
typing mode. `KEY_A` and `KEY_B` at the top of the script change them.

## Games for two (PEER)

The bridge is a nesp32 on this computer's own network, as a nesp32 is on
Wi-Fi: a netplay ROM (Dr. Mario, Tetris, Contra and the others in
`apps/`) hosts and joins through it, by address or by a room's code at
the rendezvous, across the Internet as two nesp32s meet. The other end
can be another Mesen, on this computer or another, a nesp32 on a real
NES, or `host/peer_player.py`. The nesp32's address, which HOST GAME shows,
is this computer's. A firewall may ask, the first time, whether Python
may take connections.

**Two Mesens on one computer** share one bridge, a nesp32 each. One hosts
by address (the firmware's UDP port, 6502: one host by address on a
computer), and the other joins `127.0.0.1`. A room works too, and each
end of it gets a port of its own. Turn off Mesen's option that pauses it
while its window is in the background, or the one without focus stands
still and the other waits for it.

The bridge's options for it, in `BRIDGE_ARGS` when the script starts the
bridge:

- `--peer idle`: an opponent who is there at once, with no other end, and
  presses nothing. HOST GAME starts a game. It sends back the console's
  own digest at the tick that carries one, so the game does not give the
  session up.
- `--peer off`: no connection to another nesp32.
- `--rendezvous URL`: where rooms are met, in place of the firmware's own
  (`host/rendezvous.py`'s stand-in, or a `wrangler dev`).
- `--peer-port PORT`: a host by address listens there, and a guest calls
  there, in place of 6502.

The address last joined is kept as long as the bridge runs, or in
`--data`'s `peer-last` over restarts.

## The keyboard

The computer's keyboard is the nesp32's Bluetooth keyboard: a scan finds
one keyboard, named `Mesen PC keyboard`, and Setup pairs it as it would a
real one. From then on, what is typed in **typing mode** goes to the
nesp32 as a keyboard's reports, and the firmware's own code
(`firmware/main/keyboard.c`, as the bridge has it) makes characters of
them: a US layout, Shift and Caps Lock, Ctrl and Enter for Start, Ctrl and
Escape for Select, a key with Ctrl or Alt for KEYS_ALL, and a key held
down typed again after half a second and 25 times a second, at the ROM's
pace. Where the keyboard comes from does not matter: a laptop's own, or
one paired with the computer over Bluetooth.

**Pair it first.** The keyboard is pretend, but it starts unpaired, as a
real keyboard does with a new nesp32: until Setup has paired it, typing
mode says `No keyboard paired: Setup > Bluetooth` and nothing typed
reaches the nesp32. To pair, out of typing mode: Setup's **BLUETOOTH**,
then **PAIR DEVICE**, and A on `Mesen PC keyboard`. The pairing is kept
over restarts of Mesen and the bridge (`--data`, above), unless
`BRIDGE_DATA = false` or the bridge was started by hand with no `--data`.

**Scroll Lock** or **End** turns typing mode on and off (`TYPING_KEYS`).
On a Mac, which has neither, **Fn and Right Arrow** is End. Mesen says so
for a moment when typing mode goes on or off, and in typing mode puts a
word at the bottom of the screen when no keyboard is paired or the
program asks for none. In typing mode every key goes to
the nesp32, and none to controller 1 or to the nesp32's buttons; the
cartridge's programs take the arrows, Enter and Escape as the
controller's buttons anyway (PROTOCOL.md, KBD). `PAD_WHILE_TYPING = true`
leaves controller 1 its keys as well.

To try it, once paired: typing mode, and type on Setup's
**TYPE HERE** line, in Weather's place, NESpedia's search, or
`samplecode/keyboard`.

The script reads the keys once a frame, so a key must be down for a frame
(1/60 s) to count; a person typing is far slower than that, but a
program that types for you (a macro) may need to hold each key longer.
Mesen hears the keyboard only while its game window has focus.

## Real Bluetooth (Raspberry Pi)

There are two keyboard modes.

1. **Pretend Bluetooth** (the default, above). The computer's own physical
   keyboard acts as the nesp32's Bluetooth keyboard. No Bluetooth hardware is
   needed, anywhere.
2. **Real Bluetooth.** A machine with a Bluetooth radio, such as a Raspberry
   Pi, runs `nesp32_bt_helper.py`. Setup's scan then lists the real keyboards
   near it, and it pairs the one you choose. What is typed on that keyboard
   is what the nesp32 gets. `Mesen PC keyboard` stays first on the list, so
   the computer's own keyboard can still be paired in this mode; whichever
   keyboard is paired is the only one that types.

On the Pi (BlueZ running, `sudo apt-get install python3-evdev`):

    nice python3 nesp32_bt_helper.py --port 7980

It prints its key, made at random the first time and kept in
`~/.nesp32-bt/key` (readable by its user alone). On the bridge's machine,
add `--bt-helper PI_ADDRESS:7980 --bt-key KEY` (or set `NESP32_BT_KEY`),
in `BRIDGE_ARGS` when the script starts the bridge.
Without `--bt-helper` nothing changes.

The helper takes a connection only if it starts with that key: one without
it is closed, and hears neither the keys typed nor anything else. The key
and the keys typed still cross the network unencrypted, so keep the helper
on a network you trust.

What it does: a scan listens for 6 seconds and lists the devices with a name,
strongest first, after `Mesen PC keyboard`, as the firmware keeps them: 8
at most, names cut to 24 bytes. Any device with a name is listed, keyboard or not. A pairing pairs,
trusts and connects the one chosen. If it shows a passkey, the helper
confirms it and the bridge logs it (the nesp32 has no screen for it). Forget
removes it. The keyboard's address is kept in the helper's `~/.nesp32-bt`
and in the bridge's `--data` directory, and only that keyboard is read. The
helper grabs it, so it types nothing on the Pi. It has no loops that spin:
it waits on its sockets and the keyboard, and looks for a missing keyboard
every 10 seconds.

Not done: the helper is not a service (start it by hand, or write the unit),
its port has a key but no encryption (keep it on your LAN), and one paired
keyboard at a time.

## Known limits

- **Save states and rewind** are not supported: the nesp32's state is in
  the bridge, not in Mesen. A reset, a loaded state or a rewind is a
  console with a fresh nesp32, whose link starts again. In a game for two
  it also ends the session.
- **A game for two at real speed.** Fast-forward makes the other console
  wait for this one; the bridge answers the other nesp32 while Mesen is
  paused, so the session lasts, and the other game waits.
- **Turbo A**: NESradio's A both plays and stops a station, so Turbo A
  (Mesen's default for the keyboard is X; plain A is S) plays it and stops
  it a frame later. Tap plain A.
- **The Wi-Fi** is always joined, to a network named `Mesen`; a scan finds
  that one, and a join of any network succeeds.
- **Timing**: Mesen runs the console as fast as it can, and the bridge
  answers as the firmware would, but over TCP: a bridge on another
  computer works, and a slow network makes the emulator wait.

## Tests

`tests/test_mesen.py`, in `make test`: the keyboard's reports to
characters, held to `keyboard.c`; real Bluetooth with a fake helper; pairing, forgetting and typing through
the firmware's own KBD; a ROM's files kept and loaded again; NES Radar's,
Weather's and Bluesky's kept values back on the next board; fetches,
with the test as the site; the bridge stopping once no Mesen is
connected (`--exit-when-idle`); and PEER between two boards, by address
and in a room at `host/rendezvous.py`'s stand-in, the idle opponent, and a
paused Mesen's board still answering the other.

## Running a ROM with no window

`tools/mesen_run.py` runs a ROM in Mesen's `--testrunner` mode (no window,
as fast as it goes), holds controller 1's buttons on the frames it is told,
and keeps the picture and the 2 KB of RAM at the end of chosen frames:

```sh
python3 tools/mesen_run.py build/web/nesp32.nes \
    --press 200:down:3 --press 230:down:3 --press 270:a:3 --shot 400 --ram 400
```

The files go in `build/mesen-run`. It is for the picture, sound and mapper
timing that the py65 consoles in the apps' tests leave out. With no bridge
a nesp32 ROM stops at WAITING FOR LINK; `--bridge` (after `make host`)
starts `nesp32_bridge.py` on a free port and runs `nesp32.lua` ahead of the
runner's own script, so the programs reach the Internet as above, and the
bridge's log is `bridge.log` beside the shots. Mesen runs faster than real
time with no window, so a stream's sound has gaps in the log. `MESEN` names the
program (default: `/Applications/Mesen.app`). Tried with MesenCE on macOS.
`--bridge-arg` passes an option to the bridge, a word at a time
(`--bridge-arg=--peer --bridge-arg=idle`). Two runs at once, each with its
own bridge, one hosting and one joining 127.0.0.1, are a game for two
with no window (a `--bridge-data` folder whose `peer-last` holds
`7f 00 00 01` fills in JOIN's address).

## A session between two Mesens, in real time

`tools/mesen_pair.py ROM SCRIPT.lua` is a netplay session between two
headless Mesens with one bridge, the nesp32 of both, on free ports (its
PEER too, so a Mesen being played on this computer with its bridge on
6502 is left alone). Each Mesen is paced to the console's 60.1 frames a
second: the network between the two runs in real time whatever the
emulator does, so only paced are a session's start, its line's rate and
its delay as on hardware (`tools/mesen_soak.py`, two at full speed with
random buttons, is for desyncs over a long game). The game's own Lua
script drives each side: it is given `SIDE` (0 hosts by address, 1
joins: one computer, so JOIN's address is the host's already), `OUT`
(its side's folder), `L` (the ROM's `net_*` and `nesp_*` labels from its
`.dbg`), `peek`, `frame`, `pad` (the buttons to hold), `shot` and `stop`;
the bridge's log is `bridge.log` in `--out`.

```sh
SESSION_PLAY=race python3 tools/mesen_pair.py apps/rcproam2/build/rcproam2_net.nes \
    apps/rcproam2/probes/session.lua --frames 5000 --out build/pair
```

R.C. Pro-Am II's script (`apps/rcproam2/probes/session.lua`) goes through
the menu by what is on the screen, then logs each frame of the session
(the tick, stalls, lags, the delay, the line's rate), and in the shop the
writes that place the picture, with their line and dot, and a shot of
each frame. It found two faults the simulation could not show
(2026-12-05): this bridge's replies at the link's rate after a session
asked for 14 cycles a bit (#118), and the shop's picture turned on past the
pre-render line's copy of the vertical scroll (its README). Another game
needs its own script: its screens' NMI mode, its menu's presses, and what
to log.

`tools/png_diff.py A.png B.png [--out DIFF.png]` says which pixels of two
shots differ (and draws them in red), to hold two ROMs to the same picture.
With the same buttons, Contra's netplay ROM with no session is the
original 3 frames on: its frame 1097 and the original's 1100 differ only
where the buttons came at different points of the game.
