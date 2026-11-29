# To do: the hardware, the firmware and the tools

What is still to do on the nesp32 itself, and on the tools for working
on it. Each program in `apps/` keeps its own list in its README.

## Not measured, or not known

- Why the network between two nesp32s is slower for the first eight to ten
  seconds after they connect than it is from then on
  ([the protocol](PROTOCOL.md), "The delay").
- What the access point costs a netplay session. Its spikes are in every
  packet's way and differ from day to day; marking the packets for the
  class Wi-Fi sends first, and never holding one back to send with others,
  were not seen to help ([nes-contra's figures](../apps/contra/docs/Netplay.md)).
- Why a real NES's receiver that hunts for each start bit fails at 8
  cycles a bit and the MiSTer's does not. A sweep of the throughput test
  on a real NES passed every rate from 14 cycles to 6 but 8, which lost
  about one byte in nine every time, so the hat carries the console's
  fastest rate ([the wiring](WIRING.md), "Speed"); no simulated line gives
  that pattern. From 8 cycles down the console's receivers track the start
  bit instead, and the slower ones still hunt: a cause found might be one
  that shows at those too, on another console. A lead, not tried: a hunt
  that looks every 6 or 7 cycles steps over start bits shorter than that,
  which is what failed the tracking receiver's first byte at 6 cycles
  ([the throughput test](../apps/throughput/README.md), "A start bit
  between two looks"); in simulation the 9-cycle hunt starts losing them
  when the line's lows reach the console about 2 cycles short, so a real
  console that sees D0's lows shortened that much would lose bytes at 8.

- The Bluetooth keyboard, which works on hardware (paired from Setup,
  typing in NESpedia and Weather): whether every byte of the 75 KB comes
  back when Bluetooth turns off, over many times; the wait for a sleeping
  keyboard being called off; and a keyboard other than the MX Keys S,
  whose report may be laid out otherwise
  ([the firmware](../firmware/README.md), "A Bluetooth keyboard").
- **HTTPS fails on a StickS3 with a Bluetooth keyboard paired.** Seen
  2026-11-29 in NESpedia and in the jukebox's search: every fetch fails,
  and with the keyboard unpaired they work again. The chip's own RAM: 70
  KB free after boot with Bluetooth off, 27 KB with a keyboard paired (its
  radio's controller, which cannot be anywhere else), and mbedTLS took all
  of a handshake's 40 KB or so from it. Changed the same day, not yet tried
  on a StickS3: mbedTLS's memory from PSRAM
  (`CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC`, `firmware/sdkconfig.defaults.esp32s3`),
  and the report line says the largest free block too. A StickS3 build
  directory from before keeps the old choice in its `sdkconfig`: delete
  it. To see on the board: fetches with the keyboard paired, and whether
  the link's slowest reply, a search's time in NESpedia and the jukebox,
  and NESradio's buffer differ from before. If the chip's own RAM is still
  short, Wi-Fi's and lwIP's buffers can go to PSRAM too
  (`CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP`), measured against a netplay
  session's latency first. The StickC Plus2 has no Bluetooth keyboard.
- The Bluetooth keyboard's 10 s or so to type again once a program that
  uses it starts: see where the time goes in the log, and whether
  NimBLE's GATT caching (so that esp_hid need not read the keyboard's
  services afresh every connection) or keeping Bluetooth on longer
  between programs shortens it.

## Not started

- **Games that differ: find out why, then perhaps mend them.** For later
  consideration. Today a session whose digests differ ends, and both
  consoles go back to the title; no session on hardware is known to have
  ended that way, since the console does not say why it ended.
  1. *A dump when they differ.* Each console sends its 2 KB of RAM to its
     nesp32 before going back to the title, about a quarter of a second
     at 85227 baud, and the nesp32 logs it. The two logs, side by side,
     say which bytes went apart, and from that why. It wants a service to
     take the dump, and is worth doing first: it is a fraction of the
     work below, whose RAM-sending code it shares.
  2. *Resync, if differing turns out to be real and to come back.* The
     console that hosted is taken as right, and its game is copied to the
     other while both screens stand: RAM, the mapper's state, and the
     screen's tiles and palette unless the game draws them again from
     RAM. Between the nesp32s that wants a bulk way, ARQ carrying 32
     bytes a packet and holding 96. A second or less of a black screen in
     place of a session lost; but the digest is one byte in 256 ticks,
     and the player who did not host may see their game jump by up to
     eight seconds. Tetris first (its NMI draws the playfields again from
     RAM), then Dr. Mario; Contra would need its 8 KB of CHR RAM sent too,
     about 12 KB in all, and its going back to the title may well stay.

  Rolling back, as newer games do, is not for any of the three: a
  cartridge with no RAM has nowhere to keep a copy of the game, and no
  frame has the time to run the game again.
- **PEER's session at a faster rate** (issue #15): built, November 2026.
  PEER's RATE runs a session's line faster when its console asks
  ([MULTIPLAYER.md](MULTIPLAYER.md), "A faster exchange"); Jackal, TMNT II
  and Contra ask for 14 cycles a bit. Dr. Mario and Tetris have the room
  at 21 and would not gain; Bubble Bobble would gain a little. TMNT II and
  Contra at 14 have been played on a real NES and are fine, the music as it
  was; their misheard replies are not yet counted. Jackal's sessions at 14 have been played on a real NES with
  each board, levels 1, 2 and 4, the music's samples playing: 0.6% to 0.7%
  of replies misheard, and no fall back to 21 in play. 10 was built (the
  fold receiver) and tried: 12% misheard with Jackal's samples, no faster
  than 14, so Jackal asks for 14. A game with no samples might use it.
- **The exchange ahead**: tried in Jackal and dropped (November 2026; its
  README, "To do"). Made at the end of a tick that lagged, with the MMC3's
  scanline IRQ as its deadline, it was slower in a two-console session
  (46.6 frames a second against 48.2 in level 2), where a model of one
  console had it faster: the early exchange seldom has the other
  console's buttons.
- **Games for three or four, a console each.** For later consideration
  (November 2026); a big lift. Everything today is for two: a room holds
  a host and one more (`ROOM IS FULL`), PEER talks to one other nesp32,
  and TICKS's reply carries one byte, the other console's buttons, naming
  no player. It would want:
  1. *PEER for N.* Either each nesp32 to every other (least delay, but
     six pairs to punch through their NATs for four, and any one failing
     fails the room), or each to the host, which passes the buttons on
     (simpler; two that did not host are two hops apart, and the delay
     must cover that). The bulk of the work.
  2. *The rendezvous* to hold rooms of up to four, give each its player
     number, and the host to start when the room is full.
  3. *TICKS* to carry the others' buttons, a byte each, by player: two
     bytes more a frame for four, added to the exchange's 2500 to 3100
     cycles. A game whose frames are nearly full slows for it.
  4. *Lockstep for N*: each tick waits for the slowest of the others, and
     a session must say what becomes of it when one of them leaves.
  5. *Each game's patch*, much as today: the game's read of the Four
     Score (or the Famicom's adapter) is replaced by the buttons from the
     ring, and it is told one is there, so no player needs a real one.
     The nesp32 in port 2 leaves each console one controller of its own.

  Bomberman II is three at most. Four: Nintendo World Cup, Super Spike
  V'Ball, Gauntlet II, Super Off Road, RC Pro-Am II, M.U.L.E. To begin, N
  in the firmware and the Linux simulators with a game that takes turns
  (M.U.L.E.), which no delay troubles; then one played in real time.
  Three consoles, with Bomberman II, is the same work with fewer pairs.
- **For [Family BASIC](../apps/family-basic):** TAPE, its SAVE and LOAD,
  is done. Left: the time a SAVE takes on hardware, a list of the files,
  and BG GRAPHIC's SAVE and LOAD tried. Its README, "Not done", has them.
- An idle opponent on the nesp32, as `host/serial_host.py --idle` has, to
  test one console with a nesp32 alone.
- A fetch that drops partway made again; today what came is read, if it
  was a screenful.
- Updates over Wi-Fi (the partitions are laid out for them), and a way to
  put music on a nesp32 without a cable.
- More data lines, for the next board. The hat uses one of controller
  port 2's inputs, D0, and the port has two more, D3 and D4, which the
  console reads in the same `$4017` as bits 3 and 4. With one of them
  wired, a nesp32 could send something else while a sound has D0: the
  headlines of [NPR](../apps/npr) at the station's best rate, where today
  they ride in the samples' eighth bit and want a lower one for the cycles;
  a track's name or a running clock in the jukebox. It wants a level-shifting stage a line
  ([the wiring](WIRING.md)), a second UART or a clocked line on the
  nesp32, and the sound's routines taught to keep those bits out of the
  sample (a read of the port takes all of them at once). Not worked out
  further than that. The port's CLK pin, which every read of `$4017`
  pulses, is the other line the hat leaves alone
  ([the jukebox's plan](../apps/jukebox/PLAN.md), "clocked link").

## Tools for development

For later (November 2026).

- **A soak of every netplay game in Mesen with no window.** Two headless
  Mesens, each with its bridge, join in a session as two consoles do
  (`tools/mesen_run.py`; one hosts by address, the other joins
  127.0.0.1, with `host/rendezvous.py`'s stand-in so nothing reaches the
  real rendezvous). Tried with Tecmo Super Bowl (November 2026): some 200
  to 300 frames a second a console against py65's some 19 for a pair, so
  a whole game at full-length quarters, some 70,000 frames, takes some 6
  minutes, and four pairs at once on a 10-core Mac took 341 s. With
  random buttons on both, the ROM's own digest check (every 256 ticks)
  and its DUMP find a desync with no help from the test: a pair passes if
  neither bridge loses the other before the end, and neither dumps.
  `tools/mesen_soak.py superbowl ROM --frames 70000 --seed 1 --seed 2`
  does that for Tecmo Super Bowl: per pair its own bridges, UDP port,
  folder and seeded presses. To do:
  1. Each other game's way from power-on to a session in its `GAMES`
     table (the presses to its lobby, HOST by address and JOIN by
     address), tried until both screens are in the game.
  2. A `make soak-mesen` in each netplay app (Contra, Dr. Mario, Tetris,
     TMNT II, Bubble Bobble, Jackal, River City Ransom, Tecmo Super Bowl,
     Rescue Rangers),
     opt-in like `NESP_SLOW_TESTS`: Mesen is a desktop program, not in
     the workflows. Run before a hardware session and a release.
  3. A delay between the bridges (and a StickC Plus2's slower replies),
     which the simulation's network has and localhost has not.

  What it is not: a stand-in for the py65 tests. Those compare the two
  consoles' whole RAM at every tick, change both saves at one tick, and
  force an interrupt at a cycle; two Mesens in two processes do none of
  that, and a failure there is not replayed from a seed. Four whole games
  of the ROM that froze on hardware (Tecmo Super Bowl's 1496556f, a few
  cycles' race) ran clean in Mesen. A Mesen console driven over a socket,
  with `tests/console.py`'s interface, would let the lockstep tests run on
  Mesen's timing too: a larger piece of work, for after the soak.
- **Sound in Mesen with no window.** Mesen runs as fast as it can, so a
  stream's sound outruns the Internet and the bridge logs gaps. A run
  held to the console's own speed would let the sound be judged.
- **Ghidra and a Ghidra MCP server**, to read a game whose routines are
  hard to follow. A game with no disassembly is already made into source
  by its own build (RCR's and Bubble Bobble's `trace.py`, `game.map` and
  `convert.py`), and that stays what builds it: Ghidra cannot make source
  that rebuilds the ROM byte for byte. What it adds is reading: what
  calls a routine, what reads and writes an address, a rough decompiler,
  asked by Claude through the server. About a day, when a game wants it:
  1. Java 21, Ghidra, an NES loader (GhidraNes) and the MCP server, at
     versions that fit one another (each follows Ghidra's), pinned and
     moved together.
  2. A script that marks what `entries.txt` says ran as code, since
     Ghidra's own analysis loses its way where the banks switch.
  3. Two scripts between `tools/game.map` and Ghidra's labels, one each
     way, so names settled in Ghidra come back to the repo, which stays
     the source of truth. The Ghidra project holds the game's bytes and
     stays out of git, as `baserom.nes` does.
  4. Tried on a game already known (Contra, against its disassembly).

  Then, for a new game: where the controllers are read (`$4016`,
  `$4017`: the exchange goes there), the NMI and the main loop, the frame
  counter and the random numbers, what of the zero page the sound engine
  owns (left out of the digest), writes to the DMC (`$4010`-`$4013`: a
  game that plays samples needs its read made twice), the mapper's
  writes and the free space, and where the title picks two players and
  the game keeps its level. What runs, and when, is still the
  simulation's and Mesen's to say.
- **A logic analyzer through `sigrok-cli`**, to capture the link's two
  wires and decode them, for the line's timing (the 12% misheard at 10
  cycles a bit, the receivers at 8). Wants a cheap USB analyzer at the
  hat.
