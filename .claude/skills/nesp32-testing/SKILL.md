---
name: nesp32-testing
description: Every way of testing nesp32 work without (or before) the user's hardware, and which to pick: the test suites (make test, make test-apps), the simulated consoles on py65 and their sessions on a simulated network, Mesen with no window (tools/mesen_run.py, a Lua probe, a trace), two Mesens in a session in real time (tools/mesen_pair.py) or at full speed (tools/mesen_soak.py), the Mesen bridge and its options and log, host/peer_player.py as the second player, the rendezvous stand-in, and what is left for hardware (logs, kept dumps). Use when a bug has to be reproduced or a fix checked, before asking the user to try something on a console, or when writing a test or a probe.
---

# Testing nesp32 work

Each layer below sees more of the real thing and costs more. Start at the
cheapest one that can show the fault; when it cannot, go one down. Two
faults of 2026-12-05 (R.C. Pro-Am II) passed every simulated test and
showed at once in two paced Mesens: the simulation has no PPU timing and
its line model was right where the bridge's was not.

| To find out | Use |
|---|---|
| the protocol, a service, the link's bytes and timing | `make test` |
| a game's ROM: logic, a session tick for tick, a desync | the app's tests (`make test-apps APPS=<app>`), its `tests/netplay.py` Table |
| the picture, sprites, mapper IRQs and CHR banks, PPU timing, OAM DMA, the APU | Mesen, one ROM: `tools/mesen_run.py`, or a Lua probe |
| a session as it starts and runs in real time: the line's rate, the delay, stalls | two Mesens: `tools/mesen_pair.py` |
| a desync over a long game, random buttons | `tools/mesen_soak.py` |
| a netplay ROM on one real NES, or one Mesen, with no second console | `host/peer_player.py` |
| Wi-Fi, two real consoles, electrical faults, a real NES against the MiSTer | the user's hardware: ask |

Python: this worktree has no `.venv`; use
`/Users/armitage/git/nesp32/.venv/bin/python` (it has pytest, pytest-xdist,
py65), as `PYTHON=...` to make. pyenv's Python has no pytest.

## 1. The test suites

```sh
make test PYTHON=<venv python>                     # tests/, every core
make test-apps APPS="rcproam2 jackal" PYTHON=...   # those apps' own
```

CLAUDE.md: run both before a pull request; a change to
`firmware/components/nesp_services` can break any app's tests. A new test
must stand others running at once (no fixed ports or paths, nothing
counted on from another test): `docs/DEVELOPMENT.md`, Tests.

- `tests/console.py`: a console on py65; `tests/wire.py`: the serial line
  (Wire, nesp32 to console; Tap, console to nesp32; Port, the nesp32's
  UART). The bridge for Mesen uses this `wire.py`; each app has its own
  copy, so a fix in one is not in the other (#118 was that).
- An app's `tests/netplay.py` `Table`: two consoles, two nesp32s (the
  firmware built for this computer) and a network: `delay` (a number or a
  function, for jitter), `drift`, `turnaround`, `input_delay`, outages.
  `table.start()` begins a session with no menu; `table.run(frames,
  pads)`; `table.same_game()` checks the two games tick for tick;
  `table.ticks(side)`, `table.stalls()`. A script under the scratchpad
  that imports it (`sys.path` the app's `tools/` then `import bench`, as
  `tools/desync_hunt.py` does) answers most "what does the session do
  here" questions in seconds.
- R.C. Pro-Am II's `tools/`: `desync_hunt.py` (a bad network until the
  games part), `same_race.py` (two builds, the same race), `bench.py`
  (`make bench`), `profile.py` (`make profile`). Other apps have some of
  these; read the app's README, "Measuring".

What the simulation leaves out: the PPU's timing (when in the frame a
write lands), OAM DMA's 513 cycles, the DMC's stolen cycles, CHR banks,
IRQs from the mapper as hardware times them. Anything near the vblank's
end, or that jumps or flickers, goes to Mesen.

## 2. Mesen with no window, one ROM

```sh
python3 tools/mesen_run.py ROM --press 300:start:3 --press 420:a:3 \
    --shot 1500 --ram 1500 --out DIR [--bridge] [--bridge-arg=--peer --bridge-arg=idle]
python3 tools/png_diff.py A.png B.png --out diff.png
```

`--bridge` starts `host/mesen/nesp32_bridge.py` (after `make host`) on a
free port and puts `nesp32.lua` on controller port 2. `--peer idle` is an
opponent who is there at once and presses nothing: HOST GAME starts a
session with one Mesen, enough to see a line's rate or a session's first
screens. It runs as fast as Mesen goes (hundreds of frames a second).

A Lua probe for more (an app's `probes/`, R.C. Pro-Am II's the model;
`probes/run.sh NAME` runs `common.lua` plus `NAME.lua` on the original):

- `emu.addMemoryCallback(fn, emu.callbackType.write, 0x2001)`: each write
  with `emu.getState()["ppu.scanline"]` and `["ppu.cycle"]` (line -1 is
  the pre-render line; 241-260 the vblank). `probes/shop.lua` logs the
  writes that place a picture so.
- `emu.eventType.nmi`, `emu.eventType.endFrame`, `emu.takeScreenshot()`
  (the frame just drawn), `emu.getCpuCycleCount()`.
- A trace: an exec callback over `0x0000, 0xFFFF` from an NMI to a write,
  "cycles since the NMI, address" a line, for one or a few NMIs only.
  Two traces side by side say where extra cycles went
  (`apps/rcproam2/probes/session.lua`, `SESSION_TRACE`).
- Controller 1: `emu.setInput(table, 0)` in an `inputPolled` callback.
  Port 2 is the bridge's (Mesen's own port 2 set to None).
- A screen that jumps for a frame: is the picture turned on (`$2001`)
  after dot 280 of the pre-render line, where the PPU copies the vertical
  scroll in? (R.C. Pro-Am II's shop, its README.)
- More writes in an NMI that turns its picture off: the deadline is that
  `$2001` turn-on, not the vblank's end, and an OAM DMA (513 cycles) may
  come between the last `$2007` and it. Log where `$2001` lands, on the
  original too, and keep each case no later than the original's worst
  (R.C. Pro-Am II's `probes/attrs.lua`, the colours at the scroll's
  edges). Log too where the NMI reaches a fixed point before the work in
  question: from there each case's cost is fixed, and the arrival says
  what earlier work to make room in.

## 3. Two Mesens in a session

**Paced, scripted: `tools/mesen_pair.py`.** One bridge, the nesp32 of
both, on free ports (its PEER on a free UDP port too); each Mesen paced to
60.0988 frames a second, since the network between them runs in real
time. Side 0 hosts by address, side 1 joins (the address JOIN fills in
is this computer's, the host's). The game's Lua script drives each side,
given `SIDE`, `OUT`, `L` (the ROM's `net_*`/`nesp_*` labels from its
`.dbg`), `peek`, `frame`, `pad`, `shot`, `stop`, `at_stop`.

```sh
SESSION_PLAY=race python3 tools/mesen_pair.py apps/rcproam2/build/rcproam2_net.nes \
    apps/rcproam2/probes/session.lua --frames 5000 --out <scratchpad>/pair
```

`apps/rcproam2/probes/session.lua` is the model: the menu step by step by
what the screen is (not by fixed frames), the session's frame counted from
its start, a `frames.csv` a side (tick, stalls, lags, delay, the line's
rate), screenshots, the shop's PPU writes. Another game needs its own
script: its NMI modes, its menu, what to log. A run takes the frames'
real time (5,000 frames: 83 s); run it in the background if long.

**Fast, random: `tools/mesen_soak.py GAME ROM --frames N --seed S`.**
Each Mesen through `mesen_run.py` with its own bridge, rooms at the
rendezvous stand-in; random buttons; passes if neither bridge loses the
other and neither dumps. Only games in its `GAMES` have their presses
(Tecmo Super Bowl now); `docs/TODO.md` has the rest.

**The user's Mesen.** The user plays Mesen on this computer with
`nesp32.lua`, whose bridge listens on 7878 with PEER on UDP 6502
(`ps aux | grep nesp32_bridge`, `lsof -nP -iUDP:6502`). Leave it running;
use other ports (`mesen_pair.py` does). Its log is
`~/Library/Application Support/Mesen2/LuaScriptData/nesp32/bridge.log`,
worth reading for the user's own sessions. A fix to the bridge reaches
the user's Mesen only once they restart the script (the bridge stops 5 s
after it).

## 4. The bridge, and its log

`host/mesen/nesp32_bridge.py` runs the firmware's code (`make host`)
behind `tests/wire.py`'s line, the console's clock its cycle count.
Options: `--peer net|idle|off`, `--peer-port`, `--rendezvous URL`,
`--data DIR` (what a nesp32 keeps over power-off, a kept dump among it),
`--port`. Lines worth knowing:

- `peer: line at 14 cycles a bit: the session's, as its console asked`,
  and `the link's again, nothing heard at the session's`: a session's own
  rate, and its fall back.
- `peer: player 1, line 14, delay 2, advised 2 (...); N frames, L late,
  A again; network needs 1:.. 2:..`: every 2 s. Late: requests that
  brought no new buttons (the game stood still waiting for the other);
  again: a reply not heard, asked again.
- `peer: dump ...`: a desync's RAM, as a nesp32 logs it.

To see what the bridge's UART decodes and sends, wrap it rather than edit
it: a script that imports `nesp32_bridge`, calls `load_nesp32(<repo>)`,
replaces `b.wire.Port.read` / `write` / `line_write` with logging ones,
and calls `main()`; point `mesen_run.BRIDGE` at it.

## 5. host/peer_player.py: the second player, with no second console

```sh
host/peer_player.py JOIN K7QF --app RCP2       # the room the console opened
host/peer_player.py HOST --app RCP2            # a room for the console to join
host/peer_player.py JOIN 192.168.1.23 --app RCP2   # by address
```

This computer is the other nesp32 and its console: it says hello as the
game (`--app`, at its `VERSIONS`), sends one byte of buttons a tick, and
sends back the console's own digest (it keeps no game). `--play copy`
(the console's buttons half a second later, the default), `still`,
`random`. Against a console on a real NES, or Mesen. With Mesen on the
same computer the two cannot share a UDP port: `--port` is this one's
own in place of 6502, the bridge's is `--peer-port`; which port a call by
address goes to is in `host/peer_net.py`, not tried here yet, so read it
first (rooms at the stand-in avoid the question). It paces itself by the
console, so it does not show what two consoles' own timing does. Rooms go to the real rendezvous unless
`--rendezvous` names the stand-in (`host/rendezvous.py`,
`FakeRendezvous`): use the stand-in for anything automated.

`host/serial_host.py PORT` is the same code on a USB serial cable in
place of a nesp32 (`--game`, `--idle`, `--tracks`); not yet tried on a
cable.

## 6. Hardware: the user's

The user tries builds on two real NESes with nesp32s, Mesen against a
real NES, the MiSTer with SNAC (a result on one is not one on another).
Ask before flashing a board over USB (CLAUDE.md); `firmware/deploy.sh
watch` (the boards' logs, no restart) is safe. Hand the user the ROM's
path and say what to look for and where (which log line, which screen).
A desync's kept dump is in the nesp32's flash and its log
(`web/log/`, the unlisted log page, or `deploy.sh watch`); R.C. Pro-Am
II's `make debug` dumps both consoles' RAM from the shop on a button. Say
in the docs what was tried on hardware and what only in the simulation.

## Traps

- The worktree's shell refuses commands it cannot see stay in it: a
  `for` loop, `&&` chains with `git`, or long paths with "git" in them
  (the scratchpad's). Put the steps in a script in the scratchpad and
  run that, or run them one at a time.
- `make patches` can remake `build/src` from the old patches first and
  lose an edit: after editing `build/src`, check `make -n patches` only
  diffs, then check the patch has the change.
- Mesen's `--testrunner` stops itself after its `--timeout`; give long
  runs a long one (`mesen_pair.py` does from `--frames`).
- A screenshot at `endFrame` is the frame just drawn; the writes an NMI
  makes after it show in the next one.
- Mesen's read callback's `value` is before other callbacks change it
  (`nesp32.lua` answers `$4017` in its own): log cycles, not values, there.
