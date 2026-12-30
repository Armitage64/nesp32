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
  Measured 2026-12-04 with R.C. Pro-Am II on a home network (both ends on
  it, met directly), from the nesp32s' logs
  ([R.C. Pro-Am II's plan](../apps/rcproam2/PLAN.md), "Next session"):
  with Mesen on a Mac (5 GHz) at one end and a StickS3 at the other, the
  other's buttons too late for a delay of 2 frames 3.5 and 5.5 times in
  100; with a StickS3 and a StickC Plus2, 17 and 20 times in 100, both
  nesp32s holding the delay at 4 or 5 all game. Idle after, 300 pings from
  the Mac to each Stick: means 14 and 22 ms, 5% and 13% over 40 ms, in
  bursts of 100-220 ms at no steady interval, where the Mac's pings to the
  router were all under 9 ms. Power saving was off and Bluetooth off; the
  Sticks are on 2.4 GHz, where four other networks were on channels 5 and
  6. Next to try: the router's 2.4 GHz on channel 1 or 11, the Sticks
  nearer it, and the same pings and logs again.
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
- **One slow reply early after a nesp32 starts.** Seen 2026-11-29 on
  both boards, after most boots: the log's slowest reply 3.5 to 7.4 ms
  within the first seconds (once on a StickC Plus2 0.74 ms), and never
  more than about 0.2 ms after. A
  console gives the nesp32 a few milliseconds, so a reply that slow is
  missed and asked again. Not looked into: a hello while Wi-Fi is still
  joining is a guess.
- The chip's own RAM on a StickS3 is short. HTTPS needs some of it that
  DMA can reach, for the AES unit, though mbedTLS's memory is PSRAM's
  (`sdkconfig.defaults.esp32s3`): with 14.8 KB free, some 7 KB of it RTC
  RAM that DMA cannot reach, every station failed to tune in (2026-12-24).
  With the fetch task's stack in PSRAM (`main/fetch.c`) 40 KB is free for
  DMA with a keyboard paired and not connected, and 34 KB with a station
  playing. NPR and the jukebox also work with the keyboard connected, and
  the wiki and weather programs work; how much is free with it connected
  was not noted. The log's report says how much ("for DMA"). If anything
  else wants a big block of it, Wi-Fi's and lwIP's buffers can go to PSRAM
  too (`CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP`), measured against a netplay
  session's latency first.
- **Pairing the MX Keys S often fails** on a StickS3: for many rounds
  the pairing after one the nesp32 forgot failed and the next worked,
  then three in a row worked, then the second failed again (2026-12-16).
  The keyboard
  takes the connection and NimBLE never hears it was made; what was ruled
  out is in [the firmware](../firmware/README.md), "A Bluetooth keyboard".
  A pairing is one try of 5 s, so a failure is said at once; Setup could
  say to put the keyboard in pairing mode and pair again. Left to try: the controller's own HCI log,
  ESP-IDF 6.0.3's controller, and whether a PC sees the same.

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
- **A full-duplex exchange.** For later consideration (December 2026).
  The two directions are separate wires (OUT0 out, D0 in), but a short
  frame goes one way and then the other. Measured in R.C. Pro-Am II's
  simulation at 14 cycles a bit, a race's exchange is some 3,300 cycles,
  of which the request on the wire is 780 and the reply 830 with the wait
  for it; the rest is the console's own work (its README and PLAN.md).
  With the nesp32 starting its reply as the request begins, both would
  go at once. What it wants:
  1. *A routine that sends a bit and takes one in the same period*
     (`nes/lib/gen_link.py`), with the NMI's timeout as today. Both in one
     bit is some 20 to 24 cycles, so not at 14: five bytes each way at 22
     would be some 1,100 cycles against 1,610 now, about 500 saved a frame.
  2. *PEER's short frames changed* (`docs/PROTOCOL.md`, `peer.c`): a
     reply that cannot depend on the request it overlaps, so its CRC no
     longer covers the request's first byte, and the guard against a
     damaged request made up by the next one looked at again.
  3. *The simulated wire* both ways at once (`host/nesp_host.c`, each
     program's `tests/wire.py`).
  4. *The ten programs on short frames* moved to it, or kept on the old
     way: Bubble Bobble, Contra, Dr. Mario, Jackal, R.C. Pro-Am II, River
     City Ransom, Rescue Rangers, Tecmo Super Bowl, Tetris and TMNT II.
     Tens of lines each; then each tried on a real NES and on the MiSTer
     with SNAC, whose margins at faster rates have differed.

  Worth it once the cuts a game can make alone are done: in R.C. Pro-Am
  II those come to some 900 to 1,200 cycles, without the link changing.
  R.C. Pro-Am II then moved its exchange after its frame's work instead,
  left out when the frame runs late (PEER's WIDE): 14.2 frames dropped in
  100 to 9.7 at a delay of 2, 5.2 at 3 (simulation, its PLAN.md), more
  than 500 cycles a frame would give.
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
- **The StickC Plus2 on ESP-IDF 6.1.1**, as the StickS3 and the generic
  ESP32-S3 are. It is built with 6.0.3 for now: 6.1.1 renamed or removed
  the DAC functions M5GFX's Panel_CVBS calls, so M5GFX doesn't build for
  the ESP32 with it (m5stack/M5GFX#425). 6.0.3 has the same Mbed TLS
  (4.1.1). Once an M5GFX release has the fix, move to it, with the
  M5Unified made for it (`firmware/main/idf_component.yml` says why the
  two move together); build the Plus2 with 6.1.1 in
  `.github/workflows/release.yml`; take out or reword every note that the
  Plus2 is built with 6.0.3 or needs an ESP-IDF older than 6.1.1; and try
  the Plus2 on hardware. This finds the notes, with mentions of 6.0.3
  that are history and stay:

  ```sh
  git grep -n -F -e 6.0.3 -e 'older than 6.1.1' -e M5GFX#425
  ```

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
     Rescue Rangers, R.C. Pro-Am II),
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
