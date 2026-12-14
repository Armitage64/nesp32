# NES Jukebox: implementation plan

> **October 2026: the link's far side has moved to [nesp32](../..).**
> This plan is the record of how the jukebox was designed and brought up
> with a link protocol of its own at 38400 baud, a MicroPython firmware
> for the Stick and a desktop streamer, which is the form in which it
> played on a real NES. The stream format, the player, the screen and the
> sound routines below still stand. The firmware (`firmware/stick/`), the
> desktop host (`host/`), the link protocol and their tests are gone from
> this tree, though not from its history: the playlist was ported to C as
> nesp32's JUKE service, sampled sound travels as a run of its RAW
> service, and the link is nesp32's, at 85227 baud. The throughput test
> has moved the same way: its ROM runs the test itself through RAW, and
> its script for the Stick, the protocol the two spoke and
> `tools/gen_crc_table.py` are gone with the rest. See
> [`README.md`](README.md), [`docs/PROTOCOL.md`](docs/PROTOCOL.md) and
> [`../throughput/README.md`](../throughput/README.md) for how things are now.

Stream NES music from `.vgm` files to a stock NTSC NES over the controller-2
serial link proven in `../../../nes-radar`, and play it on the console's own APU.

## Goals and non-goals

Goals:

- Play the 2A03 channels of NES `.vgm`/`.vgz` rips on real hardware (pulse 1
  and 2, triangle, noise) with frame-accurate timing.
- The NES is the timebase. Playback runs from its own vblank NMI, exactly as
  the original game's sound engine did, so host jitter and USB latency cannot
  reach the audio.
- The host feeds a RAM ring buffer on the NES through small bursts that the
  NES requests. The host never transmits unless asked.
- The product's host is the **M5StickS3** in MicroPython. A desktop Python
  streamer on nes-radar's FTDI cable exists for **testing and diagnosis
  only**: it proves the NES side on hardware before the Stick's untested
  parts join in. The Mac also stays the build machine that converts rips to
  `.jbs` for the Stick.
- Until an S3 is on hand, hardware testing uses an **M5StickC Plus2**. The
  Stick firmware runs on both and picks its pins by board; the Plus2 is a
  stand-in, not a second product.

Non-goals for v1:

- DPCM sample playback. The DMC can only fetch from `$C000-$FFFF`, which is
  cartridge ROM, not NES RAM. See phase 7.
- Raw PCM through `$4011` inside a rip (voice or drum streams). It is
  thousands of writes per second, far more than the stream of register
  writes can carry. Occasional `$4011` level writes are kept, because the
  level changes the triangle and noise mix. (Sampled sound as a track of
  its own came later and goes another way: see phase 5.)
- Expansion audio (VRC6, VRC7, N163, MMC5, 5B). VGM does not carry it. FDS is
  representable in VGM but needs the FDS hardware.
- PAL consoles. As in nes-radar, only NTSC is in scope. (Since done in
  the nesp32's firmware, with no change here: ../../docs/PAL.md.)

## Key findings that shape the design

These come from the analysis of the nes-radar link and the VGM format.

1. **The radar pacing is far too slow.** With its 5 ms byte guard and 30 ms
   chunk gap it moves about 110 bytes/s. Raw VGM for a typical NES track is
   1.1-2.2 KB/s. A new streaming mode is required. The wiring, electrical
   design, and level shifting are reused unchanged.
2. **Compressed frames average 3-5 bytes.** That is a per-frame record of
   changed registers, described below. The original estimate was 7-13;
   phase 1 measured five real rips at 2.7-5.0 mean, p99 13-18, and a worst
   second of 256-492 bytes (about 8 per frame).
3. **At 9600 baud, requesting data every frame doesn't fit.** Per frame
   there is about 16.6 ms. It goes to the NMI (measured in phase 2: median
   0.1-0.4 ms, p99 about 1 ms, and up to 3 ms on a song's opening frame), a
   4-byte
   request (4.2 ms at 9600), host turnaround (an estimated 2-5 ms and not yet
   measured), and a margin. That leaves about 6 ms, or 5 bytes, which is
   barely a burst header. **The target is 38400 baud**, with 57600 as a
   stretch goal:

   | baud | byte time | request | payload per frame (1 ms NMI, 5 ms turnaround) |
   |---|---|---|---|
   | 9600 | 1.04 ms | 4.2 ms | about 0 |
   | 38400 | 0.26 ms | 1.0 ms | about 28 bytes |
   | 57600 | 0.17 ms | 0.7 ms | about 44 bytes |

   Twenty-eight bytes per frame against a measured average need of 3-5 is
   5-9x headroom. The ring buffer absorbs busy frames and the slow opening
   frame.
4. **The radar receiver cannot go faster.** It strobes `$4016` on every
   sample, and its start-bit hunt takes 50+ cycles per pass. A lean receiver
   reads `$4017` directly, which is safe because port 2 has no controller on
   it. Its hunt is `lda JOY2 / lsr / bcc` at 9 cycles, which is 19% of a
   38400 bit (46.6 cycles). That is a new, cycle-verified routine, not an edit
   to the radar's `receive_byte`.
5. **One baud rate for both directions.** The ESP32 and FTDI UARTs use a
   single rate, so the NES's bit-banged transmit also has to be rewritten for
   the new rate. It uses the radar's branchless `uart_tx_byte` technique at a
   46-47 cycle bit period.
6. **38400 is feasible on the port.** The console has no serial hardware.
   A `$4017` read gates D0's level for that one cycle through an inverting
   74HC368 buffer, so the receiver is pure bit-banging. The wiring adds at
   most about 4% of a bit in edge delay, even on the StickS3's NPN stage
   with a long cable. The NES-to-host direction is slower on the Stick: its
   RX base resistor is now 100 kΩ (so a MiSTer SNAC adapter's strobe still
   reaches a valid high), which is estimated to distort a 38400 bit by about
   8-15%. Measure it on a scope in phase 5. The CPU is the limit, and the
   budget holds:

   | Item | Cycles | Share of a 46.6-cycle bit |
   |---|---|---|
   | Start-bit hunt granularity (unrolled `lda JOY2 / lsr / bcs`) | 8 | 17% |
   | Bit sample (`lda JOY2 / lsr / ror zp`) | 11 | 24%, rest is padding |
   | Drift by the stop bit, alternating 46/47 cycles per bit | <1 | 2% |
   | Worst-case offset from mid-bit | | about 30% margin left |

   57600 (31.1 cycles per bit) is thin but possible. 115200 is not: the
   hunt granularity alone uses up the margin. Conditions:
   - Nothing may take CPU cycles mid-byte: `sei` always, DMC off, OAM DMA
     only inside the NMI, and the APU frame IRQ inhibited. **The converter
     forces bit 6 on in every `$4017` write in the stream.**
   - Never use a read-modify-write instruction on `$4017`. Its write would
     hit the APU frame counter. The receiver uses `lda` only.
   - The host sends **2 stop bits**, which adds about 46 cycles between
     bytes, and the NES runs the CRC over the whole burst after it arrives.
     Between bytes the receiver only stores, indexes and counts before it
     starts hunting again.
7. **The NMI doubles as the receive timeout.** The NES requests only as many
   bytes as fit before the next vblank. If the host is late anyway, the NMI
   still fires on time and plays the frame. If it interrupted a receive
   window, it rewrites its return address to `rx_abort`. Music never stalls,
   the hunt loop stays at 9 cycles with no timeout counter, and the damaged
   burst fails its CRC and is requested again.

## Architecture

```text
 .vgm/.vgz --(tools/vgm2jbs.py)--> .jbs stream  (desktop, offline)

 host (desktop+FTDI or StickS3)               NES (NROM-256)
 ------------------------------               ----------------------------
 holds the .jbs for each track                NMI, every vblank:
 answers each request with one burst            decode one frame from ring
                                                 -> APU registers
                                                 read controller 1
                                              main loop, after NMI:
      <---- REQ(seq, credit) ----------------    if ring space >= threshold:
      ---- BURST(seq, len, data, CRC) ------>      send REQ, receive burst,
                                                   CRC ok -> commit to ring
```

### Stream format (`.jbs`, jukebox stream)

This is a byte stream of records. The converter writes it, the host sends it
in bursts, and the NES decodes one frame per NMI. The byte values below are
proposals, finalized in `docs/PROTOCOL.md` during phase 1.

```text
0nnnnnnn  n>=1  wait n frames with no writes
00000000        the next write record does NOT advance a frame
                (chains two write records in one frame, for order-sensitive frames)
1ggggggg        write record, then advance one frame. Bits select groups:
                  g0 pulse1   $4000-$4003     g4 DMC   $4010-$4013 (v1: $4011 only)
                  g1 pulse2   $4004-$4007     g5 $4015 status/enable
                  g2 triangle $4008,$400A,$400B
                  g3 noise    $400C,$400E,$400F   g6 $4017 frame counter
                For each set group, in apply order: one submask byte
                (low nibble = which of the group's registers), then values.
```

Apply order within a record is `$4015` first, then channels in ascending
order, then `$4017`. A typical frame comes to about 1 + 2-3 groups × (1 + ~2)
= 7-10 bytes.

Control records, carried in-band and handled by the host rather than stored
long-term, are reserved in `$80` with no group bits set, plus an extension
byte: end of track, loop point, and track metadata. These are finalized in
phase 1.

### Converter rules (`tools/vgm2jbs.py`)

- Parse the VGM header (v1.61+). Check that the NES APU clock at `0x84` is
  nonzero. Handle `.vgz` by gunzipping it. Follow the loop offset. Honor
  `0xB4 aa dd` and the waits `0x61`, `0x62`, `0x63`, `0x70-0x7F`.
- Quantize each write's sample timestamp (44100 Hz) onto the NTSC frame grid
  (60.0988 Hz). This keeps the tempo of PAL rips.
- For a PAL rip (clock 1662607), rescale pulse, triangle and noise periods to
  NTSC pitch.
- Remove redundant writes only on registers without side effects. **Never
  deduplicate `$4003`, `$4007`, `$400B` or `$400F`.** Writing them restarts
  the length counter and envelope (and the pulse phase), and games repeat
  those writes on purpose to retrigger notes.
- When one register gets several writes in one NTSC frame, keep the last one,
  but keep a trigger if any of those writes was a trigger register.
- If the fixed apply order would give a different end-of-frame APU state or
  trigger set than the original order, emit chained records with `0x00`.
- Begin every track with `$4015=$0F`. A rip that starts after the game
  enabled its channels never writes `$4015`, and was silent on the console
  (found on hardware with Castlevania's Vampire Killer).
- Force bit 6 on in every `$4017` write. That disables the APU frame
  interrupt, which would otherwise take cycles mid-byte from the receiver.
- Drop `$4010`, `$4012`, `$4013` and `$4015` bit 4. Keep `$4011` as a plain
  register, except in frames with more than 4 writes to it (raw PCM). Report
  dropped DMC activity in a summary, so a rip that relies on DPCM is obvious.
- Output the `.jbs` plus a JSON report: frames, bytes, mean and p99 bytes per
  frame, the worst 60-frame window, dropped writes, and the loop point.

**Checking the converter:** a Python model of APU register state (not audio)
replays the original VGM and the `.jbs` side by side. It asserts that register
values and trigger events match at every frame boundary, apart from the
reported drops.

## Link protocol v1 (`docs/PROTOCOL.md`, 38400 8N2 host to NES)

The wiring is identical to nes-radar, for both the FTDI cable and the StickS3
NPN hat.

**NES to host request, 4 bytes:**

```text
$4A ('J'), SEQ, CREDIT, CHECK          CHECK = $A5 ^ $4A ^ SEQ ^ CREDIT
```

- `SEQ` is the burst the NES wants next. If it equals the last burst sent,
  the host resends that burst. If it is one more, the host sends new data.
  This covers lost requests, lost bursts, and CRC failures without a separate
  NAK.
- `CREDIT` is the largest payload the NES can take, computed from free ring
  space and the time left before vblank.
- More ops follow the same frame shape: `$48` ('H') HELLO/reset, and `$42`
  ('B') button events (next and previous track, pause).

**Host to NES burst:**

```text
$A5, SEQ, LEN, PAYLOAD[LEN], CRC_HI, CRC_LO
```

The CRC is CRC-16/CCITT-FALSE over `SEQ` through the payload, the same
algorithm as nes-radar but table-driven on the NES (512 bytes of ROM, about
30 cycles per byte). It runs over the whole burst after the last byte
arrives, about 0.7 ms for 40 bytes, never between bytes. Payload bytes are written directly at the ring's tail.
The tail is committed only once the CRC is good, so a bad burst is never
visible to the decoder.

**Timing contract:**

- The host must start a burst within `T_turn` of the request's last stop bit.
  `T_turn` is measured in phase 3 for both hosts.
- The host sends bytes back to back with 2 stop bits and no other guard.
  The lean receiver does nothing between bytes except store, index and
  count. The NES sends its requests with 1 stop bit; the host UART accepts
  either.
- The NES idles OUT0 at mark. Controller reads in the NMI briefly drop OUT0,
  and the host may see that as noise. The host decoder scans for the `$4A`
  frame with a valid check byte and resyncs one byte at a time, the same
  approach as nes-radar's `nes_uart_request.py`.
- **Session:** the NES sends HELLO. The host resets `SEQ`. The NES fills the
  ring without playing until it passes a threshold (for example, 768 of 1024
  bytes, about 1 s at 38400), then starts playback.
- **Looping and track changes** happen on the host. It restreams from the
  loop point and inserts track-boundary control records. The NES decoder
  never seeks.

## NES ROM design (`nes/`)

- **Mapper:** NROM-256 (mapper 0, 32 KB PRG, 8 KB CHR). No bank switching is
  needed. Assembled with ca65/ld65, like nes-radar.
- **RAM map:** zero page for player state and the screen's bars; `$0100`
  stack; `$0200-$03FF` player, link and screen state, including a 64-entry
  staging list (there are no sprites, so no OAM shadow);
  **`$0400-$07FF` 1 KB ring buffer**. Using a whole number of pages keeps
  wrap-around cheap.
- **Ring indices** (built in phase 2): head is the decoder's and tail is the
  link's, each a two-byte address. The main loop publishes tail through
  `tail_prev` and a one-byte `tail_busy` flag, so the NMI always sees a
  consistent tail. It reads head high byte first, so a torn head can only
  understate free space. `nes/jukebox.s` explains both.
- **Staging** (built in phase 2): the NMI decodes a whole frame into a
  staging list before touching the APU. If the ring runs dry partway, it
  writes nothing, leaves head alone, and counts an underrun.
- **NMI:** save registers, read controller 1 and write to the PPU while
  vblank lasts, decode exactly one frame (or consume one frame of a wait),
  work out the screen's bars for the next vblank, and increment a frame
  counter. On
  underrun, write nothing: the notes hold, and an underrun counter
  increments. If `rx_active` is set, rewrite the stacked return address to
  `rx_abort` before `rti`.
- **Main loop:** wait for the frame counter to change. Handle buttons (send a
  `B` request). If ring space is at least the minimum burst, compute
  `CREDIT = min(space, bytes_that_fit(time_left))`, send the request, set
  `rx_active`, receive, verify the CRC, commit, and clear `rx_active`.
- **Screen** (built in phase 6, `nes/ui.inc`): the title, the game's
  and the track's names and length from control records in the stream, a
  clock, a status line, and 28 bars driven by the APU writes. Background tiles only. Everything is drawn
  from the NMI, so the main loop's request keeps its fixed place after it.
- **Timing-critical routines** (`rx_byte`, `tx_byte`, and the start-bit
  hunt) live on their own pages in the `RXTX` segment, so no branch pays the
  page-crossing cycle. `tests/test_serial_timing.py` measures every read and
  write they make on py65, which charges page-crossing penalties, against
  the ideal bit centers at their linked addresses.

## Repository layout

```text
PLAN.md                 this file
README.md               written in phase 1
docs/PROTOCOL.md        stream format and link protocol
tools/vgm2jbs.py        converter
tools/apu_model.py      register-state model used by the tests
tools/gen_crc_table.py  CRC-16 lookup tables for the link ROM
nes/                    jukebox.s (player), ui.inc (screen and controller),
                        fake_link.inc, serial_link.inc, nrom256.cfg
                        (Makefile at the root)
tools/gen_ui.py         tiles, the screen's layout and tables for ui.inc
tools/embed_song.py     song -> build/song.bin + song.inc for the ROM
tools/demo_song.py      original demo tune, so builds need no rips
tools/pcm.py            sampled sound: rates, bytes, and the .pcm file
tools/gen_pcm.py        the link ROM's routines that play it, one per rate
tools/wav2pcm.py, mp32pcm.py, pcm_preview.py
                        make a .pcm file; hear one without a console
host/                   protocol.py (link protocol, host side); the desktop
                        streamer comes in phase 4
firmware/stick/         MicroPython port of host/ for the StickS3, and for
                        the StickC Plus2 as a stand-in (its own README)
tests/                  pytest: converter, protocol, both ROMs on py65, a
                        cycle-exact serial line model, and the Stick
                        firmware against the desktop host
```

Copyrighted VGM rips are never committed. Tests build synthetic VGMs in code,
and local rips go in the git-ignored `music/` directory.

## Phases and milestones

Each phase ends with something runnable. Everything before phase 3 needs no
serial hardware.

1. **Format and converter.** Write `docs/PROTOCOL.md`. Implement `vgm2jbs.py`
   and `apu_model.py` with tests on synthetic VGMs: triggers, deduplication,
   quantization, PAL rescale, loop points, and chained records. Run it on real
   rips in `music/` and read the bytes-per-frame reports to confirm the 7-13
   estimate. *Exit:* equivalence tests pass, and the reports on at least 5
   real rips show p99 bytes per frame under 30. **Done.**
2. **Standalone player ROM (no link).** An NROM-256 ROM with one `.jbs` built
   into PRG, decoded from the NMI through the same ring-buffer path, fed by a
   memcpy "fake link". Run the decoder on py65 in pytest and compare its APU
   writes with `apu_model`. *Exit:* correct playback in an emulator (Mesen2
   recommended) and on a flash cart. **Built and tested on py65:** all five
   rips play frame-exact, with stress and targeted-NMI tests on the ring
   handoff. **Done:** confirmed by ear in Mesen 2 and on real hardware.
3. **Link at 38400, in two parts.**

   **3a. Offline, before the hardware arrives.** Everything that does not
   need a real wire, tested on py65 with a cycle-exact model of the serial
   line (`$4017` reads see the host's bits at the exact CPU cycle; `$4016`
   writes are decoded as the host's UART would):
   - the lean RX and TX routines, with sweeps of baud error, start-bit phase
     and stop bits that report the measured sampling margin;
   - the link-mode ROM: requests, credits, bursts into the ring, CRC, and
     the NMI cutting off a late burst;
   - a Python host protocol module (`host/`), and a whole-system
     simulation joining it to the ROM through the line model, with lost,
     corrupted and late bytes.

   **Done.** `make` builds `build/jukebox_link.nes` beside the standalone
   ROM. Measured in simulation:
   - samples land within 0.12 bit of center at every start-bit phase;
     reception survives host baud error from -4.25% to +6.5%;
   - transmit bits land within 0.62 cycles of ideal and decode at ±3%;
   - full 24-byte bursts land before the next NMI with host turnaround up to
     6.0 ms, which is the budget phase 3b must measure against;
   - late hosts, corrupted and dropped burst bytes, corrupted requests, and
     2% baud error both ways all keep the music frame-exact. The simulation
     found two bugs first: requests went out only every other frame after
     an abort, and a song shorter than the prefill never started.

   **3b. On hardware.** Try `build/jukebox_link.nes` with the desktop host
   first. For finer diagnosis, a loopback ROM: the host sends patterned bursts, the NES
   checks the CRC and replies, the host logs errors and measures `T_turn`.
   Test the FTDI cable first, then the StickS3. *Decides:* 38400 or 57600,
   the `T_turn` budget, and whether mark idle with noisy controller reads is
   acceptable or OUT0 should rest at break with a mark guard (the radar
   approach).
4. **Desktop test host.** `host/jukebox.py`: track list, VGM → `.jbs` on the
   fly, the request/burst server, looping, and next/previous track, over
   the FTDI cable. It is a test fixture, not part of the product: the known
   good cable and the simulation-verified protocol code mean the first
   hardware session tests only the NES side. Keep it lean; tune the FTDI
   latency timer only if resends get in the way of testing. *Exit:* music
   plays over the link on a real console, with the resend rate and reply
   time recorded.

   **Built and tested in simulation.** `host/jukebox.py` streams a playlist
   (`host/playlist.py`) from files or directories, converting rips as it
   loads them. Keys: n, p, r, q. Looping tracks play their loop `--loops`
   times, then the next track follows directly in the same stream (each
   starts with an APU init), always cut at a frame boundary. The status
   line counts requests, bursts, resends and line noise, and shows the
   program's own reply time. Testing it against slow hosts in the
   simulation found and fixed:
   - resends re-sliced by the new credit duplicated stream bytes when an
     older copy was the one committed; resends are now identical;
   - a host steadily slower than about 6 ms got no bursts through at all;
     the NES now waits for the marker across NMIs, times out after 4
     frames, and moves its request later in the frame after a miss;
   - end-of-track was permanent, so a playlist could not continue past it;
     the NES now stays silent until more stream arrives.

   A track change was heard only after the NES's buffer played out (a
   few seconds). The flush burst added in phase 5 makes it immediate; the
   keys are now n, p, s (stop), r (play from the start) and q.

   **Done on hardware:** all five rips play over the FTDI cable on a real
   NES. Resends were 50-60% of requests with the FTDI chip's default
   16 ms latency timer. A first attempt to lower the timer set it to
   232 ms by mistake (macOS takes milliseconds, not microseconds), which
   gave over 80% resends and underruns; `--log` showed reads arriving
   232 ms apart. Chasing that in the simulation found two real ROM bugs,
   both fixed: the request after a late burst did not wait for an NMI
   (a host replying in 6-10 ms lost every other burst), and a burst with
   a damaged length byte could overwrite unplayed music. The NES now also
   reports its link counters to the host.

   **Measured with the timer at 1 ms:** 625 data requests in 40 s with no
   resends, and none of the NES's counters (cut-offs, timeouts, rejects,
   CRC errors, underruns) moved. The request delay stayed at 0, so the
   whole reply, USB included, fits the 6 ms budget. Phase 4's exit is met.

5. **StickS3 host (the product).** Port `host/protocol.py` and
   `host/playlist.py` to MicroPython the way nes-radar does, with parity
   tests against the desktop modules. Convert `.jbs` on the Mac at deploy
   time and store it on the Stick's flash. The LCD shows the track, and the
   buttons control it. *Exit:* music plays from the Stick on a real
   console with no underruns, and the resend rate and reply time are
   recorded. (This was first a 30-minute endurance run with zero
   underruns. The project is a proof of concept, so that run was dropped.)
   *Risk:*
   MicroPython's reply time. If it is too slow, move the reply path to a
   UART RX IRQ handler. If the Stick misbehaves, the desktop test host
   tells whether the fault is on the Stick side or the NES side.

   **Done on the StickC Plus2**, in `firmware/stick/`; the StickS3 is
   still to try. One firmware
   serves the StickS3 and the StickC Plus2 that stands in for it until an
   S3 arrives; `board.py` picks the pins. (The Plus2's pins were not then
   the ones it has now: [`docs/WIRING.md`](../../docs/WIRING.md) has the
   hat both boards share.)
   - The ports send the same bytes as the desktop modules under random
     requests, noise, resends, skips and restarts, and play frame-exact on
     the simulated NES at 1 ms and 12 ms reply times.
   - For the reply-time risk, the next burst is built while the line is
     idle, so the usual reply is a comparison and one `uart.write`. The
     buttons, the screen (one row at a time) and a forced garbage
     collection run right after a burst goes out.
   - Having read one burst ahead, the Stick applies a track skip one burst
     later than the desktop host, and a NES reset next to a track boundary
     can restart the following track.
   - `tools/deploy.sh` converts the music and copies everything;
     `tools/link_monitor.py` tests the NES-to-Stick direction by itself.

   **On the Plus2, over about two minutes of play:** 1433 bursts with no
   resends, and no cut-offs, timeouts, rejects, CRC errors or underruns
   counted by the NES. Replies took 0.9 ms on average and 3.9 ms at worst,
   `uart.write` 0.1 ms, and the longest garbage collection 3 ms. An
   earlier build ran its idle chores at any time and had about 2.5%
   resends, all bursts cut off by the NES's NMI; running them where no
   request can be due removed those. The longest chore was 20 ms, thought
   to be the USB log line, which is now timed by itself.

   That meets the exit on the Plus2. **Still to do, when an S3 is on
   hand:** repeat the bring-up steps in `firmware/stick/README.md`. Its RX stage has a 100 kΩ base
   resistor, the slowest part of the link at 38400, so scope its edges if
   requests fail to decode there.

   **A throughput test for the Stick and the NES: built, and run on the
   Plus2.** It measures the highest rate at which the link stays reliable,
   so the margin over what music needs (about 3-5 bytes per frame) is a
   number and not an estimate. It lives by itself in
   [`../throughput/`](../throughput/README.md): a test ROM with receive and send
   routines for a ladder of rates from 9622 baud up, and a Stick script
   that climbs them in each direction, backs off to the fastest rate that
   passes a long trial, and shows the trial in progress on both screens.
   The Stick is in charge there, the reverse of this link, and commands
   always travel at 9622 baud.

   **On a real NES with the Plus2**, with 1024-byte trials: 298296 baud
   to the NES, which is 6 CPU cycles a bit and the fastest the console can
   sample, and 223722 baud from it, where the next rate up failed. To get
   there the test grew two faster receivers: one that samples in 6 cycles
   and counts on what the unused bits of `$4017` read, and one that tracks
   the start bit instead of hunting for it. So 57600 has a very wide margin
   on this hat, which answers phase 3b's choice for the Plus2. The limit
   to the NES is the console's CPU, not the wire: a rate one step past it,
   which needs 120% of the CPU, failed as it should. The jukebox's own
   receiver passed up to 149148 baud in those runs; the test has since
   dropped it for the faster one at every rate. **Still to do:** the S3.

   **Done on the Plus2: start stopped, stop, and instant track
   changes.** Two to-do entries asked for no music until a button is
   pressed, and for the power button to stop and the front button to
   restart. Both rest on one addition to the link, the *flush burst*
   (`docs/PROTOCOL.md`): a burst with marker `$5A` that makes the NES drop
   what it has buffered, silence the APU, and refill before it plays.
   - The Stick starts stopped and answers every request with an empty
     flush burst, so the NES stays silent without timing out.
   - Button A plays the current track from its start. While playing, A and
     B change track, and the power button stops.
   - A NES reset restarts the track if one was playing, and stays stopped
     if not.
   - A stop or a change is heard at once, and the music returns after the
     prefill (about half a second), where it used to take the few seconds
     the NES had buffered. This is the instant skip phase 6 wanted.
   - In simulation: frame-exact through stops, plays and jumps, with a
     noisy line and slow replies as well.
   - On a real NES with the Plus2: every button does what it should, and
     stops, plays and track changes are immediate. The power button is
     read as UIFlow's `M5.BtnPWR`; the S3's is still to try.

   **To do: investigate streaming digital audio.** Find out whether
   sampled sound (raw PCM through `$4011`) can be streamed to the NES
   over this interface. It is a non-goal for v1 because of the numbers:
   38400 baud with 2 stop bits carries at most about 3500 bytes a second,
   so about 3.5 kHz of 7-bit samples even if the NES did nothing else, and
   today the receiver stops for every NMI. Questions to answer: what
   sample rate is the least worth hearing; whether the UART link can reach
   it at 57600 or with a receive loop that writes `$4011` as bytes arrive;
   how samples keep steady timing when the bytes do not; and whether it
   needs the clocked link described under "Future enhancement", which is
   some 40 times faster.

   The throughput test has since put numbers on the UART: on the Plus2 it
   carries 298296 baud to the NES, about 27000 bytes a second, with a
   receiver that samples in 6 cycles. That is the rate of a bare receive
   loop with every cycle used, so it bounds what streaming can reach; at
   223722 baud (about 20000 bytes a second) a quarter of the CPU is free.
   Both are well past the 3500 this entry started from.

   **Investigated, built into the jukebox, and heard on a real NES.** Of
   the ways to make sampled sound on a stock cartridge:
   - *Raw PCM through `$4011`* is the one built. The write costs less than
     the store a receive loop already does (`sta $4011` and a branch are 6
     or 7 cycles; storing and counting a byte is 9 to 11), so it fits at
     every rate. A byte is a sample, the host sends each already scrambled
     the way the fast receiver unscrambles it, and bit 7, which `$4011`
     ignores, marks the end. The host's UART is the clock, so there is
     nothing to keep in step.
   - *The DMC playing DPCM* can only fetch from `$8000-$FFFF`, so it
     cannot play streamed data from RAM. A trick would work on plain NROM:
     pin byte n at `$C000 + 64n`, loop a 1-byte sample, and write each
     received byte to `$4012`, which the DMC reloads at every fetch. It is
     not worth building: 1-bit deltas at 33 kHz reach full level only up
     to about 170 Hz, the DMC eats bytes on the console's clock while the
     host sends on its own, and its fetches take cycles from the receiver.
   - *The pulse channels' volume* is a 4-bit DAC gated by a duty sequencer
     that cannot be stopped: 31 levels from both, for two writes a sample.
     *The noise channel's* is gated by a random bit. Neither is of use.

   A sound is a track in the playlist (`docs/PROTOCOL.md`, part 4). Its
   place in the stream is a sound record; when the NES plays it, it asks
   for the sound, the host answers with a go burst, and from there the
   NES turns its NMI off and writes each byte to `$4011` as it arrives,
   at one of six rates from 7748 to 20338 samples a second, until a byte
   marked as the last. `tools/wav2pcm.py` and `tools/mp32pcm.py` make the
   files, both hosts play them, and `tools/pcm_preview.py` renders what
   the console's DAC would put out.
   - In simulation: every sample reaches the DAC at every start-bit phase
     and with the host's clock 1% off; the music on either side of a sound
     stays frame-exact; a go burst that is lost, damaged or cut short is
     asked for again and the sound plays once; a console that cannot play
     a sound says so and is sent past it; and a console left in a sound
     is freed by the next host to start.
   - A full-scale tone has its noise 41 to 46 dB down in band.
   - While a sound plays the console does nothing else: no screen
     updates, no controller, no clock.

   **On a real NES with the Plus2:** a 30-second clip from an MP3, at
   10169 samples a second, sounded right. So MicroPython keeps the UART
   fed from flash at 10 KB a second, and the go burst, the change of rate
   and the way back to the music all work there. The same clip at 20338
   samples a second, the fastest rate, played correctly and sounded good
   too, so the Stick finds 20 KB a second as well.

   **Still to try on hardware:** the four rates not yet heard; the Stick's
   buttons during a sound; the desktop host, and whether an FTDI cable
   takes these baud rates; and the S3.

   **Looked at and left out, this being a prototype:** a running clock
   and the controller during a sound. Both are possible at the three
   slower rates (21, 16 and 14 cycles a bit), where the gaps between a
   byte's samples are 8 cycles or more: the stream routine would poll
   `$2002` for vblank once a byte, and in the vblanks it finds count
   frames, read controller 1, and write the clock's digits, a fixed-length
   step to a gap, with X and Y only, since A holds the byte. A press would
   have the NES leave the sound by itself and send something the host
   cannot miss, as the host is not listening at 38400. At 12 cycles a bit
   and under the gaps are too short. Button A alone can be read with OUT0
   at rest, in 8 cycles, at four of the six rates. A clock on the Stick's
   own screen would cost next to nothing.
6. **Polish, including the user interface.** UI enhancements were
   deliberately deferred until the link works, because screen updates must
   fit around the receive window that phase 3 defines. Planned: a
   title/metadata screen with the track name, track number and position,
   controller navigation (next, previous, pause), and link and buffer
   status (underruns, CRC retries). Also fade-out by scaling envelope
   volumes on the StickS3.

   **Done: the screen and the controller.** Built, tested in simulation,
   and seen working on hardware: the screen, the clocks, the controller
   and the Stick's buttons all do what they should.
   - Both ROMs show the title, the game's name and the track's name on a
     line each, a clock (position / length), a status line (waiting for
     the link, press Start, loading; blank once a track is on the screen),
     and 28 bars that follow the music. While the music is paused or
     stopped the clock flashes. Under the title, in a 3 x 5 font, is a
     credit line. `tools/gen_ui.py` makes the tiles, the nametable and the
     tables, and can write the screen as a PNG.
   - The names and the length arrive in the stream: three control records
     (`$80 $03`, `$02`, `$04`), which the hosts put ahead of each track.
     They are drawn as the track's first notes play, so they are right
     however much the NES had buffered. Nothing changed in the `.jbs`
     files. The NES's clock counts the frames it plays from the length
     record on.
   - The Stick shows the same clock. The NES does not report its position,
     so the Stick works it out: the NES plays a frame per vblank from the
     moment its buffer reached the prefill. Its screen lost the NES
     counters row (they stay in the USB log) and says plain `STOPPED`.
   - The bars are drawn from the stream's APU writes, not from sound. Each
     channel lights the bar for its pitch to its volume, and bars fall by
     themselves. Length counters, envelopes, the triangle's linear counter
     and `$4015` are followed, so a note the console stops is stopped on
     the screen. Sweeps are not followed.
   - Controller 1: Right and Left change the track, Start or A pauses and
     resumes (a *pause burst*, `$3C`: the NES holds the music and keeps
     its buffer, so it goes on from the same frame). The Stick's buttons
     now do the same three things: A pauses, B is previous, power is next. The NES sends a button request (`$42`) and the host acts on
     it, the desktop host and the Stick alike. On the standalone ROM Start
     pauses.
   - Reading the controller means pulling OUT0 low, which is the serial
     line. The read is one low pulse of 94 cycles at the start of the NMI;
     the host's UART receives it as `$FE` once a frame, and both decoders
     pass over it without counting noise. In the simulation it never comes
     within 12 bit times of a request, and decodes cleanly at ±3% baud.

   **What the screen costs the link.** All of it runs in the NMI, before
   the main loop's request: the PPU writes must be in vblank, and nothing
   may run during a burst. Measured on py65 over the five rips: the NMI's
   median went from about 0.2 ms to 1.1 ms (2000 cycles) and its 99th
   percentile from 1 ms to about 2 ms; a track's opening frame, which also
   copies the title, runs to 4.4 ms. PPU writes end at most 1200 cycles
   into the 2273 of vblank. A frame draws the title, or the status line,
   or the changed bars of one half of the display, which is what keeps
   that bounded.

   The host's reply budget fell from 6.5 ms to 5.5 ms. (The earlier 6.0 ms
   figure came from a harness that started each frame when the NMI handler
   returned, which hid the handler's time; it now starts frames a fixed
   period apart.) The Stick's replies measured 0.9 ms on average and
   3.9 ms at worst, so there is room, but less. `CREDIT_MAX` 20 in place
   of 24 would give 7 ms, at the cost of a prefill of 38 frames for 32.

   **Not yet measured on hardware:** the resend share and the NES's
   counters with the screen running, to compare with phase 5's figures;
   whether the hosts' noise counts stay still with a `$FE` arriving every
   frame; and how far the Stick's clock drifts from the NES's.

   **Still to do here:** the track's number, the link's counters on the
   screen, and fade-out.
7. **Optional: preload and DPCM.** Target a board with 8 KB PRG-RAM, or a
   flash cart that provides it, for a larger buffer or whole-loop preload
   with LZ-compressed `.jbs`. For DPCM: a cartridge with RAM or writable
   flash in `$C000-$FFFF` to load sample blocks (VGM data block type `0xC2`),
   then re-verify receive timing, because DMC DMA takes cycles from the CPU.
8. **Music from Zophar's Domain, as NSF.** Phases 1 to 6 done, phase 7
   (hardware) under way since 2026-11-29. See the next section, and its
   "Where it stands" first.

## Planned: music from Zophar's Domain (NSF)

Today a track reaches the nesp32 as a file: copied to a StickS3 lent as a
drive through the setup ROM, or written from a computer with
`tools/put_files.py`, which a StickC Plus2 needs and which needs ESP-IDF.
This plan has the console search for a game's music on
[Zophar's Domain](https://www.zophar.net/music/nintendo-nes-nsf), and the
nesp32 fetch it and play it, with nothing kept in flash.

### Where it stands (2026-11-30), for whoever picks it up

On nesp32's branch `jukebox-nsf` (worktree `agent3`), not pushed, no pull
request and so no CHANGELOG line yet. Phases 1 to 6 below are done and
tested on a computer; phase 7 is under way: both boards run the branch's
firmware, and the search, a game opened and its tracks played have been
tried on a StickC Plus2 with the MiSTer and SNAC, on a StickS3 with a
Bluetooth keyboard connected, and on a real NES with a StickS3. A game's
track begins 2 to 3 s after A.

What the console does: the files' menu begins with `[SEARCH INTERNET]`;
A there is the search screen (`SEARCH BY GAME`, NESpedia's keyboard,
Select back); Start has the nesp32 search Zophar's; the results are the
menu (a name Zophar's has twice is numbered, `Metroid (2)`); A opens a
game and its tracks are the menu; B goes back a list. The foot says what
A does on the row the cursor is on.

Still to do, in about this order:

1. ~~Phase 7's rest.~~ Done 2026-11-30: a real NES with a StickS3, the
   search, a game opened and its tracks, files' tracks and PCM files all
   played; a game's tracks about 3 s after A, a track's first note 2 to
   3 s after A, as on the MiSTer. The credit over the results' foot
   was read on a TV. A StickC Plus2 on a real NES is the one pairing not tried.
2. ~~An OPEN given up with B still opens the game.~~ Fixed 2026-11-29, and
   tried on hardware 2026-11-30: the nesp32 still takes the game in tick when its zip
   comes (the maker may have to be stopped), but it is the menu only in
   the reply to an OPEN, as a search's results are in SEARCH's. A on it
   again has its tracks with no fetch. Tested in `tests/test_search.py`.
3. **One slow reply after a nesp32 starts** (3.5 to 7.4 ms, most boots):
   nesp32's `docs/TODO.md`.
4. **The pull request**: push the branch, open it, add its CHANGELOG line
   (`docs/RELEASING.md`, "The changelog"). Run `make test` and
   `make test-apps APPS="jukebox wiki npr"` first: the keyboard is shared
   with NESpedia, and the sound routines with NESradio.
5. **Not settled yet** below, the first of which is the user's to settle:
   whether Zophar's minds the asking.

To try it without hardware: `host/mesen/nesp32.lua` from this worktree in
Mesen's Script Window, with `apps/jukebox/build/jukebox_link.nes` (its
bridge is this worktree's code once `make host` has run). A bridge already
answering on port 7878 from another checkout is used instead, and has no
SEARCH: stop it, or set `BRIDGE_PORT` in the script. On the boards:
`firmware/deploy.sh` (ask first), and `firmware/deploy.sh watch` for the
log, whose report line every 10 s has the slowest reply and the free RAM.

### What was looked at, and why NSF from Zophar's

Looked at on 2026-11-28, from a computer, with the User-Agent
`esp-http-client` that nesp32's fetch sends:

- **vgmrips.net** has the rips the jukebox plays now, but its search stops
  at 20 results with no next page, across every system (`konami`: 20
  packs, 3 of them NES), and its whole NES list is 28 pages of about
  60 KB. A pack is 156 KB for Dr. Mario. It turns away browser-like
  clients with a challenge page.
- **Zophar's Domain** has each game as an NSF, the game's own sound
  driver, in a zip with an `.m3u`. Its search can be kept to NES
  (`search_consoleid=1`) and has no cap: `the` gives 192 games in
  103 KB, `mega man` 11 in 15 KB. Dr. Mario's zip is 10 KB.
- **nsf.joshw.info** has the same sets in `.7z`, which wants an LZMA
  decoder, in a directory listing with no search. Zophar's zips look to
  be these sets: the same file names and the same `.m3u` lines.
- **Emu-Land** has the TOSEC NSFs, music only, by letter, with no search
  and no names or lengths of tracks. It would do as a second source.
- **MrNorbert1994's archive** is gone (its host says the page is
  inactive), and **Halley's Comet Software** is not an archive.

An NSF cannot be played by the console itself: it is code and data for
`$8000-$FFFF`, where the jukebox's own ROM is, and the console has 2 KB of
RAM. So the nesp32 runs it: a 6502 calls the driver's INIT once and its
PLAY every frame, and its writes to `$4000-$4017` are what a VGM rip
would have held. From there it is the converter's second half (`vgm.c`)
and the stream the console already plays.

A 6502 of the 151 official opcodes with an NSF's memory around it (2 KB
of RAM, 8 KB at `$6000`, bank switching at `$5FF8-$5FFF`), written to
measure this, is 5194 bytes of code built for the ESP32 at `-O2` with the
firmware's compiler (esp-14.2.0), and 5158 for the ESP32-S3; `vgm.c` is
5769. On a computer it played Dr. Mario's NSF, from Zophar's zip, three
songs for a minute each: every channel written, no PLAY over its frame,
1250 to 1475 cycles of 6502 a frame on average and 3443 at worst. Its
writes have not been checked against a reference, and its time on an
ESP32 is not measured.

### Decided

- **In the jukebox**, not a program of its own: one ROM, whose menu keeps
  the tracks in flash and gains a row that opens the search.
- **Nothing is kept.** The game being played is in memory, and goes when
  another is opened or the nesp32 is switched off. The files are the
  user's own music, and 3968 KB is not much to share.
- **A track plays for its length, then fades.** The length and fade are
  the `.m3u`'s; where it gives no fade, a few seconds. Where there is no
  `.m3u`, the track ends at silence, or at a limit with the same fade.
- **An NSF with an expansion chip is refused**: VRC6, VRC7, FDS, MMC5,
  N163 or Sunsoft 5B (the header's byte `$7B`). The screen says which,
  `NEEDS VRC6`, and stays on the results. There is often another version
  that plays: Zophar's has Castlevania III's American NSF (chips `$00`)
  beside the Japanese (`$01`, VRC6).
- **Searching is Zophar's own**, asked each time. No index is kept.

### How it goes, from the console

1. The menu's first row is `SEARCH`. A there opens the
   search screen: NESpedia's keyboard, and a Bluetooth keyboard through
   KBD, which the jukebox already asks for at hello.
2. Start sends the words. The nesp32 fetches
   `https://www.zophar.net/music/search?search=<words>&search_consoleid=1`
   and reads each row as it arrives: the link to the game's page, its
   name, the year and the company. The console shows `SEARCHING`.
3. The results are the menu: a game a row, its name, and the year and
   company on the line below. As many as LIST can count, 255.
4. A on a game opens it, `LOADING`: the nesp32 fetches the game's page
   (about 30 to 40 KB), takes from it the link to the zip whose name says
   `(EMU)` on `fi.zophar.net` and the page's list of track names, then
   fetches the zip (10 to 34 KB for the games looked at) and reads the
   NSF and `.m3u` from it.
5. The game's tracks are the menu, and play as the menu's tracks do now:
   Left and Right, pause, the nesp32's buttons, one after another. B goes
   back to the results, and B again to the search.

The tracks are the `.m3u`'s, in its order: it lists the music and leaves
out the sound effects (Dr. Mario's NSF has 34 songs, its `.m3u` 11). Some
zips have none (Super Mario Bros. 3's, and the second of Zophar's two
Mega Man 2s); then the tracks are all the NSF's songs, named from the
game's page, whose list had as many rows as the NSF has songs in all
three games looked at. The lengths on that page are those of Zophar's MP3s
(Dr. Mario's title theme 3:00 there, 1:55 in the `.m3u`) and are not used.

An NSFe instead of an NSF has its names, lengths and fades in its own
chunks (`tlbl`, `time`, `fade`, `plst`), and is read the same way. None
of the zips looked at had one.

### On the nesp32

- **NSF** (`nsf.c`, new): the 6502 and the NSF's memory; INIT with the
  song and A, X as the format says; PLAY at the header's rate. Each write
  to `$4000-$4017` goes out with the frame it fell in. Writes to `$4010`
  to `$4013` and `$4011` are dropped as the converter drops them now, so
  the DMC is not heard, as it is not in a rip. An INIT or PLAY that runs
  past its limit (a second, a frame) ends the track, as one the nesp32
  cannot play.
- **The converter's second half, shared** (`vgm.c`): today it reads a
  VGM, puts the writes on a grid of frames and makes each frame's
  records. The grid and the records become functions of their own that
  take a frame's writes, which both the VGM reader and the NSF call.
- **The fade** is the NSF's own (`nsf.c`, `nsf2jbs.py`): in its last
  seconds the pulse and noise channels are written at a constant volume,
  the level they are at scaled down to nothing. A note on an envelope
  has no volume to scale, so its level is followed (`apu_level.py`, and
  its like in `nsf.c`: envelopes, length counters and the triangle's
  linear counter) and written as a constant volume. The triangle, which
  has no volume, is switched off half way through, so that a loud bass
  line does not stand alone to the end.
- **A track's length**, which a `.jbs` header carries, is the `.m3u`'s.
  Without one it is the limit, and a track that falls silent sooner ends
  there, early. To know the length before the first frame goes to the
  console, the song is run to its end once first, with nothing encoded.
- **A track that is made as it plays** (`nsf.c`'s maker, and `juke.c`):
  JUKE reads a track through the hal, a file's bytes from an offset. A
  track of an NSF has no file: its `.jbs` is made a frame at a time into
  a ring of 2 KB, and the hal's `track_ready` says how much of it there
  is, so that JUKE reads that and comes back for the rest rather than
  taking the track for ended. Its header is whole from the start: the
  maker runs the track once to its end first, encoding and keeping
  nothing, for its frames and its bytes. Making it is another task's
  work, on the other core, so that the 6502 never lengthens a reply. A
  track starts once that first pass is done and its first bytes are made:
  there is no wait for a whole game, but there is for the first pass.
  A maker is 20.7 KB (12.9 of them the NSF's 6502 and its RAM), so there
  is one, for the track playing.
- **Zophar's** (`zophar.c`, new): the search, the game's page and the
  zip, one fetch at a time through `hal->fetch`, the pages read as they
  arrive, as WIKI reads Wikipedia's reply. A game's page read, the link's
  task fetches its zip, as WEATHER's fetches its second. The zip is held
  whole, up to a megabyte, and unpacked by `zip.c`, the firmware's own:
  the entries from its central directory, each stored or deflated, and an
  inflater of its own rather than the ESP32 ROM's miniz, which the host
  has no copy of, so that the tests run what a nesp32 does. The
  User-Agent names nesp32 and its address, as TUNER's does, so that
  Zophar's can tell what is asking.
- **The playlist** (`juke.c`; planned for `store.c` and the hal, and
  done otherwise in phase 5): today it is the files,
  listed at start. JUKE gains a second playlist, the game's tracks,
  which it plays while a game is open, and goes back to the files when
  the console goes back to them. JUKE reads every track's header, for
  the menu's names as well as to play it, and a track's real header is
  its first pass's. So a track that is not playing has a header made
  from its playlist: its name, and its length and fade for its frames.
  When it is played the maker begins on it, and JUKE, which reads the
  header again then, has the real one.

What the menu shows is one of three lists: the files, the results, a
game's tracks. LIST and CHOOSE stay as they are, on whichever is shown.
JUKE gains, as WIKI has:

| `OP` | Name | Request | Reply |
|---|---|---|---|
| `$05` | SEARCH | `ID`, then the words: 1 to 30 characters | `STATE`, `ID`, and with an error 28 characters for the screen |
| `$06` | OPEN | `ID`, `INDEX` of a result | `STATE`, `ID`, and with an error 28 characters |
| `$07` | BACK | | `STATE` |

SEARCH is both "search for this" and "how is it going", as WIKI's is:
sent again unchanged until it says the results are in. OPEN likewise,
until the game's tracks are. LIST's `STATE` says which list it is
counting. JUKE goes to version 3, so a firmware without these is
`UPDATE NESP32` on the console, as it is now for one without JUKE.

The screen's messages, all 28 characters at most: `NO WI-FI`,
`NOTHING FOUND`, `THE SITE SAID 503`, `NEEDS VRC6` (and the others),
`NOT AN NSF`, `NOT ENOUGH MEMORY`.

Memory, by estimate: about 10 KB for the 6502's RAM, in the ESP32's own
memory for speed; the zip and the NSF in PSRAM (36 KB for Super Mario
Bros. 3's, 53 KB for Castlevania III's); the results at 128 bytes each,
32 KB for 255; the ring, 8 KB. Code: the 6502 about 5 KB, the rest
perhaps 10 to 15 KB. The StickC Plus2's firmware is 1.24 MB of its
2 MB slot and the StickS3's 1.61 MB.

### On the console

- The search screen is NESpedia's (`apps/wiki/nes/keyboard.inc`), moved to
  where both ROMs can include it rather than copied.
- The menu is the jukebox's, with the line under a row free for the year
  and company, and the foot of the screen saying what B does in each
  list.
- `jukebox_link.nes` has about 6.8 KB of its 16 KB bank free (its RXTX
  ends at `$E566`). If the keyboard and its tiles do not fit in that and
  the 8 KB of CHR, the jukebox becomes a 32 KB program on nesp32's
  cartridge, which `nes/cart/gen_cart.py` allows (`banks=2`); that moves
  the programs after it.

### What it does not replace

Nothing in place now becomes unused. Each of these still has work the
search cannot do:

- **The tracks in flash, and converting a rip there at start** (`store.c`,
  the VGM reader in `vgm.c`, `Converting 3/12` on the nesp32's screen).
  They play with no Wi-Fi, and play what Zophar's does not have: vgmrips's
  rips, with their loop points, and anyone's own. The converter's second
  half is shared with the NSF, so only its VGM reader is the rips' alone.
- **Sampled sound** (`.pcm`, RAW, `mp32pcm.py`, `wav2pcm.py`,
  `pcm_preview.py`). An NSF is the sound chip's music only.
- **`tools/deploy.py`, `tools/pack_tracks.py` and nesp32's
  `tools/put_files.py`**: the only way a StickC Plus2 gets files, rips
  and sound alike.
- **The setup ROM's USB drive** (`usb.c`): a StickS3's way to the same
  files, and to Family BASIC's (TAPE, in `/files/basic`).
- **The standalone ROM and its built-in song** (`embed_song.py`,
  `demo_song.py`): for an emulator, which has no nesp32.
- **The Python converter** (`vgm.py`, `vgm2jbs.py`, `jbs.py`,
  `apu_model.py`): what `vgm.c` is tested against, and what the tools
  above use.

### Phases

1. **The NSF on a computer.** `tools/nsf2jbs.py`, in Python on py65 (a
   test dependency already), and the C 6502 and NSF beside it, held to
   the same bytes, as `vgm.c` is held to `vgm2jbs.py`. Tests build small
   NSFs in code (ca65 is there), as the VGM tests build VGMs: bank
   switching, a PLAY that runs long, every opcode. By hand, with rips
   kept in `music/`: the NSF and vgmrips's rip of the same game, frame
   for frame, for a few games.

   **Done on a computer, 2026-11-28.** `tools/nsf.py` runs an NSF on py65, `tools/nsf2jbs.py`
   makes a song of it a `.jbs`, and nesp32's `nsf.c` does the same with a
   6502 of its own. `vgm.c` lends it its second half as
   `nesp_jbs_begin`, `nesp_jbs_frame` and `nesp_jbs_end`, and
   `vgm2jbs.clean_frame` is the same rules in Python. nesp32's
   `tests/test_nsf.py` holds the two to the same writes, frame by frame,
   and the same bytes: over NSFs written in its tests in assembly (py65's
   assembler) for each thing the player does, and over 300 programs made
   at random, all of which run to their end. Over Dr. Mario's NSF from
   Zophar's, songs 1, 3, 4 and 11 for 1200 frames each, the two agree too.
   py65 makes 20 seconds of a song in about 1.5 s. Built for the ESP32,
   `nsf.c` is 6386 bytes of code and `vgm.c` 6210 (5769 before); neither
   is linked into the firmware until something calls it.

   Against a rip: Super Mario Bros.'s NSF, song 1, and vgmrips's
   `01 Running About.vgz` of it, both through what the stream carries
   (`vgm2jbs`), have the same 7757 writes that change something, in the
   same order, over the rip's 5320 frames. What differs is which frame a
   write is in, and what the rip's logger left out:
   - the rip's first frame is the NSF's second, its first PLAY's, and
     the rip then falls behind a frame about every 530: its grid is
     1/60 s, and the game's frames are the console's, 60.0988 a second.
     The NSF is on the console's frames, which the jukebox plays at;
   - the driver writes `$4015` and `$4017` again every frame, and some
     registers twice in a frame with the same value. The rip has none of
     these repeats. Of `$4015` they change nothing; of `$4017` they
     start the APU's frame sequencer again, so there the NSF is the
     nearer of the two to the game.

   The `.m3u` beside that NSF is an older form than Zophar's: a song's
   length, loop and fade in seconds (`NSF,01,Running About,88,87,7`), where
   Zophar's have `h:mm:ss` and an empty loop. Phase 2 reads both.
2. **Lengths and fade.** The `.m3u`'s and an NSFe's; silence and the
   limit for a track that has neither. Listened to in Mesen 2 from the
   standalone ROM (`make SONG=` takes a `.jbs`).

   **Done on a computer, 2026-11-28; not yet listened to.**
   - `tools/m3u.py` reads both forms of playlist (lengths in seconds or
     `h:mm:ss.fff`, `\,` in a title, a song's number in decimal or `$`
     hex); `nsf.py` reads an NSFe, its program and its `tlbl`, `time`,
     `fade`, `plst` and `auth`.
   - A track plays its length, then fades; with no length it is 150 s,
     with no fade 3 s. Two seconds with nothing to hear end it half a
     second into them: Super Mario Bros.'s "You Have Died", 4 s in its
     playlist, is 3.1 s, and "Into the Pipe", 3 s, is 2.4.
   - `nsf.c` does the same, held to the same tracks and bytes by
     `tests/test_nsf.py`: playlists written there for each form and 300
     made at random, NSFes, and 150 random programs as tracks of random
     lengths and fades. Over the 18 tracks of Super Mario Bros.'s
     playlist the two make the same 18 files. Built for the ESP32, `nsf.c`
     is now 10454 bytes of code (6386 after phase 1), still linked into
     neither firmware.
3. **A track made as it plays**, in JUKE and the hal, from an NSF given
   from a test: tested over the cycle-exact line as the jukebox's link
   tests are, with the ring run dry on purpose.

   **Done on a computer, 2026-11-28.** `nsf.c`'s maker
   (`nesp_nsf_maker_*`), `vgm.c`'s `nesp_jbs_take` and `nesp_jbs_flush`
   for a stream taken as it is made, the hal's `track_ready`, and in
   `juke.c` its one use. The host's hal takes tracks of NSFs
   (`Stick.add_nsf_track`) and makes them at a pace a test sets, or holds
   them. Tested:
   - nesp32's `tests/test_nsf.py`: the maker's file is
     `nesp_nsf_to_jbs`'s byte for byte, read 1, 7, 48 or 500 bytes at a
     time, started again part way (before the ring moves on and after),
     and over 60 random programs; also over four of Super Mario Bros.'s
     tracks, by hand.
   - the jukebox's `tests/test_nsf_link.py`, the link ROM over the
     cycle-exact line, with a tune of three songs written there in
     assembly: a track frame-exact; tracks of NSFs and a file one after
     another, twice round, each NSF's made again from its start; made a
     frame at a time, keeping up; held until the console has run dry 20
     frames, and the music going on right after; the same bytes at
     every pace.

   Not done here, and part of phase 5, where the playlist is: the
   firmware's making task on the other core, its one maker, and the
   headers of the tracks not playing. The firmware's hal has no
   `track_ready` yet, so nothing changes on a nesp32. How long the first
   pass takes on an ESP32, which is the wait before a track begins, is
   phase 7's to measure.
4. **Zophar's.** The search, the page and the zip, each read from
   pieces of made-up HTML in the tests (not Zophar's own pages, which are
   theirs), and `tools/zophar_probe.py`, run by hand, which asks the real
   site and says whether what the parser looks for is still there.

   **Done on a computer, 2026-11-28.** `zip.c` (`nesp_inflate`,
   `nesp_zip_entries`, `nesp_zip_unpack`) and `zophar.c`: the pages'
   reader (`nesp_zophar_page_*`), the addresses, and the client
   (`nesp_zophar_search`, `_open`, `_tick`, `_state`, `_take`), which hands
   an opened game's NSF and tracks to whoever takes them. Tested:
   - nesp32's `tests/test_zip.py`: the inflater against Python's zlib, at
     every level and strategy, over 60 sets of data made at random, and
     never past its ends on 200 damaged ones; zips from Python's
     zipfile, stored and deflated, with comments, and 150 damaged.
   - `tests/test_zophar.py`: pages made in Zophar's shape, read the same
     in pieces of one byte or 64 KB; entities, UTF-8, comments, scripts,
     cells written otherwise, what is too long; the client with the test
     as the Internet: a playlist's tracks, the page's names for a zip
     with none, an NSFe's own, a VRC6 or FDS NSF refused by name, a zip
     damaged or too big or with no NSF, a 404 and a 503, no Wi-Fi, a
     reply to a search no longer wanted.
   - `tools/zophar_probe.py`, by hand, against the site: "dr mario" (one
     game, its 11 tracks with their lengths), "castlevania" (five games:
     three opened, the Japanese Castlevania III refused as VRC6 and the
     Famicom Disk System's Castlevania II as FDS), "super mario bros 3"
     (no playlist: its 60 songs named by its page).

   Found on the way: a game's page lists every song, the sound effects
   too, after the music, in rows without the class "trackrow"; so its
   rows are the NSF's songs in order (34 for Dr. Mario's 34, 60 for
   Super Mario Bros. 3's 60).
5. **SEARCH, OPEN and BACK**, in `proto/nesp.toml`, `docs/PROTOCOL.md`
   and this app's `docs/PROTOCOL.md`, tested over the line.

   **Done on a computer, 2026-11-28; built for both Sticks, not run on
   one.** What differs from the plan above:
   - The three lists are JUKE's, not the hal's: `juke.c` holds the
     search (`nesp_zophar_t`) and the opened game (its NSF and tracks), and
     reads a track of the list the menu is, a file through the hal's
     `track_*` or a game's through the hal's `make_*`. A game's track that
     is not playing has a header made in `juke.c` from its playlist. So the
     lists, and what is made of them, are the same code on a computer and
     on a nesp32, and only the making on the other core is the
     firmware's.
   - The hal makes one track at a time (`make_begin`, `make_stop`,
     `make_state`, `make_size`, `make_ready`, `make_read`). In the firmware
     that is `firmware/main/make.c`: a task at the idle task's priority on
     Wi-Fi's core, a mutex round the maker and a spinlock round the order.
     A pass no longer wanted is called off within a frame of the 6502's
     (nesp_nsf_t's `stop`, new), so a press of Next does not wait for the
     last track's first pass.
   - OPEN has an id, as SEARCH has, so that the same game can be asked
     for again after it failed (a 503). The game opened last, opened again
     from the same results, is not fetched again.
   - LIST's state says the list in bits 4 and 5 (`LIST_BITS`); BACK's
     reply is the list. Moving to another list stops the music.
   - Nothing found is FAILED, `NOTHING FOUND`, and the menu stays.

   Tested (`tests/test_juke_find.py`, 26 tests): a search and its results
   as the menu, asked again as "how is it going", nothing found, no Wi-Fi,
   a 503; a game opened as its tracks, with a playlist and without, a VRC6
   NSF refused; a game's tracks played, the stream as `nsf.c` makes each
   whole, one after another and round again, with the first pass held and
   made a frame at a time; Next and Previous; a song that cannot be
   played passed over; BACK through the lists back to the files' track;
   the game opened again with no fetch, another opened in its place and
   the last let go; a hello letting go of everything.

   With JUKE now calling them, `nsf.c`, `zip.c` and `zophar.c` are
   linked into the firmware: the StickS3's image is 1.64 MB of its 2 MB
   slot (1.61 before) and the StickC Plus2's 1.26 MB (1.24).

   Not done: the firmware's `make.c` has not run on a board, so how long
   a first pass takes on an ESP32 is still phase 7's to measure.
6. **The console's search and menus**, tested on py65 against the
   service, as NESpedia's are.

   **Done on a computer, 2026-11-28.** The link ROM, still 16 KB (its PRG
   now ends at `$F266`, 3.4 KB short of the vectors):
   - NESpedia's keyboard is shared, as planned: `keyboard.inc` is nesp32's
     `nes/lib/keyboard.inc`, and its layout and font `nes/lib/keyboard.py`,
     which NESpedia's `gen_screen.py` and the jukebox's `gen_ui.py` both
     lay out with. What is NESpedia's own stayed there: its status texts
     and what Start does (`kb_search`). With only the numbers moved,
     NESpedia's ROMs were byte for byte as before; its 88 tests pass.
   - The search screen is in nametable 2 (the ROM mirrors horizontally),
     with tiles of its own in the CHR's second 4 KB, which the player left
     empty: so the 8 KB of CHR were enough, and the jukebox did not have
     to become a 32 KB program. The NMI writes what the keyboard stages,
     and PPUCTRL picks the screen. The cursor's pulse borrows the yellow
     bars' palette, given back when the menu is up again.
   - The three buffers the search needs (the field, the nesp32's words, the
     keyboard's staging) are at `$0100-$0159`, the bottom of the stack
     page: BSS was full, and the stack goes down from `$01FF` a few dozen
     bytes at most.
   - The files' menu's first row is `SEARCH`. The results and a game's
     tracks are the same menu, of whichever list LIST says. SEARCH and OPEN
     are asked every eighth frame until they have ended; BACK is sent
     until answered, as BUTTON is. Select on the search screen is the
     files' menu again (at first B with the field empty was; changed
     2026-11-29). The hello says version 3.
   - What differs from the plan: the cursor's lines carry a result's year
     and maker, rather than a second line under each row, which the menu
     has no room for; and an OPEN that failed puts its words where the
     cursor's name goes, until the cursor moves.

   Tested (`tests/test_search.py`, 12 tests, the ROM on py65 joined to
   nesp32's firmware code over the cycle-exact line, made-up pages as the
   Internet): SEARCH as the files' first row and A on it; Start searching
   and the results as the menu, with their years and makers; the search
   asked every eighth frame and fetched once; nothing found, no Wi-Fi; B
   with the field empty; words typed on a Bluetooth keyboard and Enter; a
   game opened and its tracks the menu; a track of it played (the tune's
   writes heard); a VRC6 NSF refused by name; B from a game to the results
   to the search screen with its words; the search screen's PPU writes
   inside vblank. The menu's tests were brought to the SEARCH row.

   Not tested: a firmware from before the search answering SEARCH with
   NO_OP (`UPDATE NESP32`), which the computer's nesp32 cannot be made to
   be, since it has the op.
7. **On hardware**: a StickS3 and a StickC Plus2, a real NES and the
   MiSTer with SNAC, each told apart in the README. The time the 6502
   takes on each board, and how long from A on a game to its first note.

   **Begun 2026-11-29.** Both boards flashed with phases 1 to 6. First
   figures, the StickC Plus2 on the MiSTer with SNAC, Contra Force's
   music, counted in seconds by hand: about 3 s from A on a game to its
   tracks on the menu (its page and zip, over HTTPS), and 7 to 11 s from A
   on a track to its first note, longer for a longer track. That was two
   runs of the song through the 6502 before the first byte (one for its
   end, one to count its bytes), by a task at the idle task's priority,
   which shared its core with it half and half. Changed the same day, and
   tried on the same StickC Plus2, MiSTer and game: a track now begins 2
   to 3 s after A, where it took 7 to 11. The log said the page and the
   zip took about 1.0 and 1.55 s to fetch, and the 6502's 21 KB came from
   the chip's own RAM, which had 69 KB still free. The changes:
   - one run: a made track's header gives its frames, from the run for
     its end, and its length as not known (`NESP_NSF_STREAM_UNKNOWN`);
     JUKE finds its end as a file's, a read that brings nothing. On a
     computer that is a third of what the two runs took;
   - the task a priority above the idle task, resting a tick every 200 ms
     (the 6502 calls back every 64 frames), for the idle task's watchdog;
   - the 6502's 21 KB given back when the making stops (a hello, another
     game), and in PSRAM unless 32 KB of the chip's own RAM would be left.

   Found on hardware: Mega Man II's tracks all of one name. Its playlist's
   titles are "Mega Man II - Ogeretsu Kun\, Manami Matsumae\, Yoshihiro
   Sakaguchi - Introduction", longer than the 63 bytes a title was given,
   so each was cut before its own name. Now a title is 127 bytes, and what
   every title of a playlist begins with, to a " - ", is taken off (in
   `m3u.py` and `nsf.c` alike); `tools/zophar_probe.py "mega man 2"` reads
   them "Introduction", "Title Screen" and so on. Also found: no title,
   status line or clock while a game's track played, which was not seen
   again after the changes above (its cause not found). On a StickS3 with a Bluetooth keyboard paired every HTTPS
   fetch failed, the search's too, for want of the chip's own RAM (27 KB
   free); with mbedTLS's memory in PSRAM, tried the same day on a StickS3
   with an MX Keys S connected: a search (its results in 1.15 s), a game's
   page and zip, and a track of it played, its 6502 in PSRAM.

### Not settled yet

- Whether Zophar's minds being asked by a few hundred consoles. Its
  "Legal Stuff" page (read 2026-11-28) says nothing of automated asking;
  it names its operator, SIA "khinsider", and a contact form, which is
  where to ask. Nothing is fetched but what a person asks for, one fetch
  at a time, and the User-Agent says what is asking.
- Whether a game page's rows are always the NSF's songs in order: they
  were for Dr. Mario and Super Mario Bros. 3, sound effects included.
- The undocumented opcodes other than the NOPs: a song that runs one
  cannot be played. The common ones (LAX, SAX, DCP, ISC and the rest)
  would cost a few hundred bytes if a game's driver turns out to need
  them.
- A PAL console: the jukebox plays NTSC rips at 5/6 there
  ([`docs/PAL.md`](../../docs/PAL.md)). An NSF could do better, PLAY at
  50 a second with INIT told PAL, where its driver knows PAL; that is
  left for later.
- What is lost against a rip: loop points (a track ends at its length),
  and in the games looked at nothing else, but a driver that needs IRQs
  or plays speech through `$4011` in INIT will not play.
- If Zophar's changes its pages, the search stops working until the
  firmware is updated. Emu-Land's NSFs, which have no names, would be the
  fallback.

## Future enhancement: clocked link (controller emulation)

This is not scheduled. Revisit it after phase 3 if the UART link is
marginal or more bandwidth is wanted.

Every `$4017` read pulses port 2's CLK pin, which is what a controller's 4021
shift register uses to present its next bit. If the host watches CLK and puts
the next bit on D0 after each pulse, it behaves like a controller, and the NES
sets the pace:

- No baud rate and no cycle counting. An NMI or DMA in the middle only pauses
  the transfer, it doesn't corrupt it.
- About 8-12 cycles per bit in a read loop, roughly 150-200 kbps. D3 and D4 on
  port 2 could carry 2 more bits per read. (The throughput test later got
  the UART link itself to 6 cycles per bit, 298 kbps on the wire, so on
  rate alone this is no longer ahead; what it still offers is that an NMI
  only pauses a transfer.)
- Wiring: add CLK on pin 2, with another level-shifting stage. Suggested
  roles: OUT0 as select, CLK as clock, D0 (and D3/D4) as data.
- The host must have the next bit ready within a few microseconds of each
  CLK pulse. That rules out MicroPython (its ESP32 SPI is master-only) and
  the FTDI cable. Candidates are an ESP32 hardware SPI slave written in
  ESP-IDF or Arduino, or an RP2040, whose PIO state machines can emulate a
  4021 exactly.
- NES-to-host requests need a new path, because OUT0 becomes the select
  line. Options are OUT0 pulse patterns, or UART only between transfers.

The stream format, ring buffer, NMI player and converter carry over
unchanged. Only the link layer changes.

## Risks and open decisions

- **Host turnaround (`T_turn`)** is the biggest unknown, especially under
  MicroPython. Phase 3 measures it before anything depends on it.
- **Receive margin at 38400:** 9 cycles of hunt jitter against a 46.6-cycle
  bit, and the ESP32's baud accuracy. The loopback spike's error rate is the
  test.
- **VGM coverage:** some rips update the APU more than once per frame. The
  quantization report flags these.
- **License:** code adapted from nes-radar (the TX technique, the CRC, and
  the host decoder) is GPL-3.0 there. Settled: the jukebox is GPL-3.0, as
  all of nesp32 is.
- **Validation boundary:** as in nes-radar, offline tests prove instruction
  timing and byte formats only. Voltage levels, USB latency and real sampling
  margin need real-console acceptance, recorded per host.
