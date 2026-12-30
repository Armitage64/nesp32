# The nesp32's firmware

ESP-IDF 5.x and M5Unified, for an M5StickC Plus2 (`esp32`) or an M5StickS3
(`esp32s3`). One image serves every ROM: the ROM says which services it
needs (`../docs/PROTOCOL.md`).

**Status: working on a StickS3 and on a StickC Plus2**, on the MiSTer's
NES core through a SNAC adapter and on a real NES: the cartridge
(`../docs/DEVELOPMENT.md`), its menu and the programs on it, the
jukebox's files written over USB and copied to a StickS3 as a drive, a
radio station played for long runs, and network games between two
consoles. Each program's README has what was seen with it. What is still
to do is in [`../docs/TODO.md`](../docs/TODO.md).

With ESP-IDF 5.5.5 the image is about 1.78 MB of the 2 MB slot for a
StickS3 (1,868,048 bytes, 2026-12-15), Bluetooth and NESterm's SSH
included, and 1.26 MB for a StickC Plus2, with no warnings from this
project's code. SSH is some 180 KB of the S3's: wolfCrypt about 114 KB,
wolfSSH about 56 KB. With ESP-IDF 6.0.3 the S3's was about 47 KB more
(1,913,456 bytes, before the SSH log's additions).

The S3's builds need the wolfSSL and wolfSSH submodules
(`git submodule update --init third_party/wolfssl third_party/wolfssh`).

Building it needs [ESP-IDF](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/get-started/)
5.1 or later, installed for both chips (`install.sh esp32,esp32s3`; the
core tools are enough, without `--enable-pytest` or the others).
`deploy.sh` uses the ESP-IDF that `IDF_PATH` points to or, with it not
set, `~/esp/esp-idf`, or else the latest of `~/.espressif/v*/esp-idf`,
where Espressif's installer puts it. With two copies, as for trying a new
release, `IDF_PATH` says which one.

Each board has its own build directory, since the two have different chips:

```sh
. ~/esp/esp-idf/export.sh          # or ~/.espressif/v<version>/esp-idf/export.sh
# a StickC Plus2
idf.py -B build-esp32 -D SDKCONFIG=build-esp32/sdkconfig -D IDF_TARGET=esp32 build
idf.py -B build-esp32 -p /dev/cu.usbserial-XXXX flash monitor
# a StickS3
idf.py -B build-esp32s3 -D SDKCONFIG=build-esp32s3/sdkconfig -D IDF_TARGET=esp32s3 build
# an ESP32-S3 board wired with three resistors (a link that does not invert)
idf.py -B build-esp32s3-generic -D SDKCONFIG=build-esp32s3-generic/sdkconfig -D IDF_TARGET=esp32s3 \
       -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.defaults.generic" build
```

The generic ESP32-S3 firmware is the StickS3's with
`CONFIG_NESP_LINK_INVERTED` off, for the resistors in
[`../docs/WIRING.md`](../docs/WIRING.md), on the same pins (G1 and G8). It
calls itself an ESP32-S3, and needs 8 MB of flash or more and 8 MB of
octal PSRAM, as the StickS3 has.

A StickS3 build directory made before the nesp32 had Bluetooth has an
`sdkconfig` with it off, which the defaults do not change: the build stops
and says to delete `build-esp32s3/sdkconfig`, after which it is made
afresh with Bluetooth on (and with the screen the way up the build's
defaults have it).

`firmware/deploy.sh` does both for whichever boards are on this computer's
USB, telling a StickS3 from a StickC Plus2 by the name of its port, and
`firmware/deploy.sh watch` prints their logs without restarting them. An
ESP32-S3 board's port looks like a StickS3's: `firmware/deploy.sh
--generic` flashes it the generic firmware instead.

The screen is drawn upside down from M5Stack's landscape. Flip LCD in
[Setup](../apps/setup)'s menu turns it the other way up, and the nesp32
keeps the choice when it is switched off (SYS SCREEN). Until one is
chosen the build's is used: to build it M5Stack's way up, turn off "Turn
the screen upside down" under nesp32 in `idf.py -B build-esp32s3
menuconfig` (or the board's own build directory), or put
`CONFIG_NESP_DISPLAY_FLIPPED=n` in that board's `sdkconfig`.

Flashing replaces whatever is on the Stick, UIFlow included; M5Burner
brings UIFlow back. A Stick that ships with UIFlow has to be flashed once
over USB.

M5Unified, and for a StickS3 TinyUSB (`espressif/esp_tinyusb`), are fetched
by the component manager on the first build (`main/idf_component.yml`).
M5Unified and M5GFX are pinned there, to the pair the 0.2.0 release was
built with: `dependencies.lock` is not kept, and unpinned they took
whatever was newest. M5GFX 0.3.0 broke the StickS3's build (it includes
`esp_psram.h` without asking for the component that has it), and M5GFX
pinned alone took M5Unified back to 0.2.25, whose StickS3 crashed as it
started (November 2026). Move the two together, and try both boards. A
change of their version can leave the old objects in a build directory,
since the component manager keeps the sources' dates: delete
`build-*/esp-idf/m5stack__*` before building.

| Path | Purpose |
|---|---|
| `components/nesp_core` | frames, the CRC, the services' registry, who is asked what. No hardware; also built for the tests |
| `components/nesp_services` | SYS, NET (Wi-Fi), DIAG, KBD, HTTP, WIKI, RAW, JUKE, PEER, RADAR, TUNER, WEATHER and TAPE, the text code, the MP3 decoder (`mp3.c`, which is minimp3 from `../third_party`), and `nesp_hal_t`, what they ask of the hardware |
| `main/link.c` | the UART and the one task that answers the console, on a core of its own; the UART with framing off, for RAW |
| `main/store.c` | the files: a FAT filing system in the `storage` partition, the jukebox's tracks in it, and Family BASIC's programs (TAPE) in `basic` |
| `main/work.c` | a task for a service's long work: the jukebox's decoding of an MP3 file (`nesp_services/song.c`), made when one is played |
| `main/usb.c` | a StickS3 as a USB drive of those files, when the setup ROM asks |
| `main/wear.c` | those files' reads and writes, split where ESP-IDF's wear levelling would lose part of one |
| `main/keyboard.c` | a StickS3's Bluetooth keyboard, under KBD: on while a ROM uses it, pairing, and what is typed ("A Bluetooth keyboard", below) |
| `components/esp_hid` | ESP-IDF's HID host, with a fix to it from ESP-IDF's master that the keyboard needs ([its README](components/esp_hid/README.md)) |
| `main/radio.c` | Wi-Fi, its worker task, and the hardware as the services see it |
| `main/fetch.c` | one HTTPS GET at a time, in a task of its own, handed to a service as it arrives |
| `main/spike.c` | not part of the firmware: a measurement of decoding a radio station, built with `-D NESP_SPIKE=1` ("The radio", below) |
| `main/conn.c` | one connection to another nesp32, as datagrams, in a task of its own: PEER's, for two consoles |
| `main/client.c` | one TCP connection to a server by name, in a task of its own: NESterm's to a BBS; on the S3's, an SSH session on it (nesp_ssh), the task's stack in PSRAM |
| `components/nesp_ssh` | NESterm's SSH client: a session on a socket, on wolfSSH, the server's key checked against the one trusted. Plain C, also built for the tests (`tests/test_ssh.py`). S3 builds only |
| `components/wolfssl`, `components/wolfssh` | wolfCrypt and wolfSSH's client, from the submodules in `../third_party`, with nesp32's settings (`wolfssl/include/user_settings.h`; wolfSSH's terminal type from `TERM`, `wolfssh/nesp_wolfssh_port.h`). S3 builds only |
| `main/main.cpp` | M5Unified: the screen, the buttons, the battery, power off |
| `main/board.h` | the link's pins on each board |
| `partitions.csv` | two slots for the firmware, and the rest for files |

## How it keeps time

The console listens for a reply only until its next vblank, so the reply
has to begin within a few milliseconds of the request, every time.

- The link task is the only thing on core 1 at its priority. It sleeps on
  the UART driver's queue, with the receive interrupt set to fire on every
  byte, and wakes when a request's last byte is in.
- Services never wait. A scan or a join is an order left for the worker
  task in `radio.c`, and a fetch one left for the task in `fetch.c`, which
  makes the TLS connection and reads the reply on the other core. What the
  services read is kept under a spinlock, held for a few instructions.
  The connection to another nesp32 is the task's in `conn.c`: the link
  task leaves it bytes to send and takes the bytes that have come.
- What takes time and is the link task's own to do is done after the
  reply has gone: the services' `tick`. The jukebox reads its files there,
  a few dozen bytes at a time, when the console cannot ask again before
  its next vblank; a run of RAW's is fed from there every 2 ms.
- Nothing is logged between a request and its reply. Every ten seconds the
  main task logs the link's counters, what the link and fetch tasks have
  ever had left of their stacks, and the free memory.
- A reply goes out no sooner than 50 microseconds after the request, which
  is how long the console takes to turn from sending to listening.
- The time from the last byte to the reply is measured for every request,
  and the setup ROM's link test shows the last and the slowest.

## Bringing it up

In the order nes-jukebox's Stick was, each step isolating one thing:

1. **Build and flash**, with no hat on. The screen should say `NESP32`,
   `NES: waiting`, and `Wi-Fi: not set up`.
2. **Boot check with the hat on** and the console on: power-cycle the
   nesp32. A black screen with the hat on and a normal start with it off
   means something reaches G0.
3. **The setup ROM** (`build/setup.nes`, from `make` at the top) on the
   console. Its status screen should go from `NOT FOUND` to `CONNECTED`
   within a second, and the nesp32's to `NES: SETP v1`.
4. **The link test** (B on the status screen). Record after a minute:
   REQUESTS against GOOD, NO REPLY, WRONG, and the nesp32's reply times. The
   target is a slowest reply under 500 microseconds and nothing but GOOD.
5. **Wi-Fi from the controller** (A on the status screen), with no USB
   cable on the nesp32. Then power-cycle it and see that it joins by
   itself.

## On hardware

A StickS3 with the NPN hat (TX on G8, RX on G1), on controller port 2 of a
MiSTer's NES core through a SNAC adapter, with firmware 0.1.0 and the setup
ROM:

| | |
|---|---|
| The nesp32 is found, and its status shown | yes |
| A network joined from the controller | yes |
| Joined again by itself after a power cycle, with no USB | yes |
| Link test | 6000 requests, 6000 good, none unanswered, none wrong |
| The nesp32's time to reply | 74 microseconds for the last, 215 for the slowest |

The slowest reply is under half of the 500 microsecond target, and a
twenty-fifth of the 5.75 ms the setup ROM's longest exchange allows
(`../docs/PROTOCOL.md`, "Timing"). Against the 0.9 ms average and 3.9 ms
worst that the MicroPython firmware of nes-jukebox measured on a Plus2, an
application has about 3.5 ms more of every frame for its reply, which at
this rate is some 27 bytes.

NESpedia's ROM (`../apps/wiki`) has since run on the same StickS3 and
adapter: a search is fetched from Wikipedia over HTTPS, with the server's
certificate checked, and the article read from the 8 MB of PSRAM the board
reports. No figures were taken from that run.

What these runs do not show: the link test's figures from a real NES,
whose port is electrically not the SNAC adapter's
([`docs/WIRING.md`](../docs/WIRING.md) has what differed before), though
every program has since worked on one; and how long the nesp32's replies
took while it was making a TLS connection, which the log's report every
ten seconds would say.

## The jukebox

On the same StickS3 and MiSTer, with nes-jukebox's link ROM and tracks put
there by `tools/put_files.py`:

| | |
|---|---|
| Tracks written over USB are found and played | yes |
| Music: three tracks, changed from the controller and from the nesp32, and following one another | sounded right |
| Sampled sound, at 20338 samples a second (223722 baud) | sounded right; it ended by itself, and the next track followed |
| A button on the nesp32 during a sound | ends it and changes the track |
| Requests | about 15000, none answered twice; the console's buffer never ran dry |
| The nesp32's time to reply | about 70 microseconds, 474 for the slowest |
| The link task's stack | 9124 bytes of 12288 never used |

MP3 files, which the nesp32 decodes as they play (`main/work.c`), are the way
to play a recording. On a StickC Plus2 on the MiSTer (2026-12-23), a 48 kbps
file:

| | |
|---|---|
| Sound, at 23244 samples a second (255682 baud) | sounded right, and paused and played on |
| Decoding | 20 to 22% of a core; 33% over the first ten seconds, which fill the ring |
| The slowest step of it | 12.6 ms |
| A song of 4:49, to its end | the ring never ran dry (`dry 0`) |
| The link task's slowest tick, some four minutes in | 5 ms; 12 before `store.c` left out the seek to where the file already was |
| The decoder's stack | 3060 bytes of 20480 never used |

With a StickS3 on the MiSTer the same song, copied to it as a USB drive,
sounded right and played to its end with `dry 0`. Decoding took 18 to 19% of
a core, and 38% over the first ten seconds, with one step of 54 ms there.
MP3 files have not been tried on a real NES.

So the file reads do not land on the way to a reply, and the UART's change
of rate and back works with the driver installed. Not tried: the five
slower rates of sound, and a long run.

RAW's runs of the test pattern have since run there, with nes-throughput's
test ROM: 298296 baud to the console, the last rate its CPU can
do, and 223722 from it. The first try heard 194 of every 256 bytes from
the console, at any rate. The UART's stop bits are one setting for both
ways, two for what the console is sent, and the StickS3's receiver then
waits for two, where a run from the console has one and nothing after it.
The UART is now set for one while such a run is heard (`link_line_hear`).

The steps it was brought up by, for another board or after a change, each
isolating one thing:

1. **The files.** Flash this firmware; its log should say `store: 0
   tracks` (the first start formats the partition, which takes a few
   seconds). Then `tools/put_files.py` with a directory of tracks, from
   the top of the tree (nes-jukebox's `tools/deploy.py` makes one and calls
   it). The log should then count them. If it says 0, or the partition is
   formatted again at every start, the image is not one this firmware's
   FAT and wear levelling mount. A StickS3 can instead be given the tracks
   as a USB drive, from the setup ROM.
2. **Music.** nes-jukebox's `build/jukebox_link.nes` on the console. The
   nesp32's screen should say `NES: JUKE v2`, the track, and `STOPPED`; the
   console's, `PRESS START`. Start, or the nesp32's button A, plays. On
   the nesp32's screen `again` counts replies it had to send twice and
   `dry` frames the console had nothing to play: both should stay at 0,
   and the reply times where the setup ROM's link test had them. The file
   reads are what is new here: a slowest reply of more than a millisecond
   or two would be one of them landing where it should not.
3. **Sound.** A playlist with an MP3 file, at 48 kbps and mono. The nesp32's screen says
   `SOUND` while it plays. What this leans on: `uart_set_baudrate` to the
   sound's rate and back with the driver installed, the transmit buffer's
   free size as the pump reads it (`link_line_write`), and
   `uart_wait_tx_done` as the sign that the last sample has left
   (`link_line_idle`). A sound that drags is the pump not keeping up; one
   after which the console says `WAITING FOR LINK` is the rate not having
   gone back.
4. **The buttons**, the nesp32's and the controller's, during music and
   during a sound.

## A Bluetooth keyboard

A StickS3 can have a Bluetooth keyboard, for the ROMs that take text:
issue #9, [Setup](../apps/setup) to pair one,
[NESpedia](../apps/wiki) to type a search on it and
[Weather](../apps/weather) a place. Its chip has Bluetooth LE
and no Classic, so only an LE keyboard pairs; a StickC Plus2's firmware
has none, and its KBD says so.

Bluetooth is on only while a ROM has KBD in use, and off 2 s after (a
hello that asks for it again keeps it on), and with no keyboard paired it
is not on at all until Setup looks for one. It shares the radio with
Wi-Fi, and it takes about 75 KB of the chip's own memory while it is on:
with a keyboard connected the log's report had 67 KB free, where the
firmware without it had 142 KB. That was measured with Bluetooth on all
the time, in a spike of `keyboard.c`, on a StickS3 with a Logitech MX
Keys S:

- the controller-port link was as fast as it has ever been
  ([nes-throughput](../apps/throughput)): 298296 baud to the console and
  223722 from it;
- NESpedia fetched and read several large articles over HTTPS while the
  keyboard was connected;
- the keyboard paired with no code to type, connected again after the
  nesp32 was switched off and on when a key was pressed on it, and every
  key came through as the character it is, Shift and Caps Lock included.

The firmware itself, with Bluetooth on only for KBD, has since run on the
same StickS3: the keyboard paired from Setup's screen, typed NESpedia's
searches and Weather's zip codes, and paged through NESpedia's articles.
Going from one program on the cartridge to another by its menu keeps the
keyboard connected, since the menu's hello asks for KBD and every program
on it but NESradio does, whether or not it takes keys.

A keyboard that has gone to sleep, or one met with Bluetooth just turned
on, connects again when a key is pressed on it, and types about half a
second after it connects. Measured on a StickS3 with the MX Keys S
(2026-12-16), from the log's own times: encrypted 0.12 to 0.16 s after it
connected, and its keys on at 0.48 to 0.54 s. It had been about 10 s,
3.3 to 3.5 of them reading the keyboard's services afresh, which the
keyboard sends 22 bytes at a time (an MTU of 23). What does it
(`components/esp_hid`, [its README](components/esp_hid/README.md)):

- the keyboard's layout (report maps, reports and their handles) is kept
  in NVS from its first connection, and not read again; forgetting the
  keyboard forgets it;
- a paired keyboard is connected to at a 7.5 to 15 ms interval, one being
  paired is switched to it at once, and either goes back to 30 to 50 ms,
  for Wi-Fi, once its reports are on;
- for 10 s after Bluetooth turns on, a sleeping keyboard is looked for
  half the time, and then 10% of it, as before.

A keyboard that asks for a shorter interval than 30 to 50 ms after its
reports are on, by L2CAP or by the Link-Layer procedure, has 30 to 50 ms,
with its latency lowered to what a 32 s supervision timeout allows where it
asked for more. The Link-Layer procedure and a latency above what 32 s
allows are held only by a host test against models of NimBLE
(`tests/test_firmware_l2cap_update.py`), and were not run on a keyboard (the
one above asks by L2CAP).

The log says how long each step took: looking for the keyboard, reading
its services or using the layout kept, turning its reports on, and the
first report after.

**Pairing an MX Keys S often fails**, on a StickS3. On 2026-12-16 it
failed every other time through many rounds, each failure the pairing
after one the nesp32 had forgotten, and the next after a failure worked;
later the same day, with the firmware as it is, the first of four failed
and the three after it, each after a forget, worked, and in the round
after that the second failed again. The keyboard takes the
connection, NimBLE never hears that it was made, and the keyboard is not
heard again until it is put in pairing mode once more. None of these
changed it: Wi-Fi in modem sleep, or off its network; a new random address
of the nesp32's own for each pairing; restarting the keyboard, or the
nesp32, between forgetting and pairing; asking the controller to drop
connections the host did not know of; trying again, or waiting up to 30
s for the keyboard to advertise again and trying then. So a pairing is
one try of 5 s, where it had 30: one that fails says so at once, and the
next, from Setup's scan again, has always worked.

ESP-IDF 5.5.5's NimBLE HID host (and 6.0.3's) never turned on a
keyboard's reports, so nothing typed arrived: `components/esp_hid` has
ESP-IDF master's fix. Its open waits for each step with no end, so
`keyboard.c` gives the wait for a sleeping keyboard to the main task's
poll to call off. A keyboard's report is read as its modifiers, an
unused byte if the report is 8 bytes long (the boot report's layout), and
the keys down; the MX Keys S's is 7 bytes, with no unused byte. One that
lays its report out otherwise would type wrong letters or none, and its
report map would have to be read for where the keys are.

A key held down is typed again after 500 ms and every 40 ms from then
on, as a computer does it, since a keyboard says only which keys are down
(an esp_timer, `REPEAT_DELAY_MS` and `REPEAT_EVERY_MS`). Only the last key
to go down repeats, and Enter and Escape never do. A repeat is kept only
once the console has taken everything typed before it, so a ROM that
takes keys more slowly than they repeat ([Family BASIC](../apps/family-basic)'s,
15 a second) is not left typing a run of them after the key is let go. Besides printable
ASCII, KBD sends Backspace, Tab, Enter, Escape, the arrows, and Page Up
and Page Down, and Ctrl with Enter or Escape as Start and Select, which
the cartridge's programs take as the controller's. KEYS_ALL, which only
Family BASIC asks for, has besides F1 to F8, F12, Home (and with Shift),
Insert and Delete, and a key with Ctrl or Alt after a code that says so,
for the Famicom keyboard's CTR and GRPH (`docs/PROTOCOL.md`).

What is typed is logged only at the debug level, as it may be a password.
The log's report ends with how the keyboard stands: off, unpaired,
waiting (paired and not connected), connected, scanning, scanned,
pairing or failed.

## The radio

TUNER plays a radio station on the console ([NPR](../apps/npr)'s ROM): the
fetch task decodes the station's MP3 as it arrives, which is the first
thing this firmware does that is heavy and never stops. **It works on a StickS3**, and for long runs: the station plays with
clear speech, and the ring does not run dry. With it the StickS3's image is 1.30 MB, 29 KB more than
before: 20 KB of that is the decoder. The fetch task's stack went from 12
to 32 KB, since the decoder keeps 16 KB there while it works, and the
ring of samples is 256 KB of PSRAM. On an ESP32-S3 that stack is in PSRAM
too: in the chip's own RAM it left the AES unit too little for HTTPS. So
built, a StickS3 on a console played five stations, at both rates, one of
them for three minutes with 10 seconds held and `dry 0` (2026-12-24). The
figures below are from before, with the stack in the chip's own RAM.

Whether a nesp32 decodes fast enough can be measured with no console and
no hat:

```sh
idf.py -B build-spike -D SDKCONFIG=build-spike/sdkconfig -D IDF_TARGET=esp32s3 \
       -D NESP_SPIKE=1 build
idf.py -B build-spike -p /dev/cu.usbmodemXXXX flash monitor
```

Once the nesp32 has joined its network it fetches the station, decodes
it, throws the samples away, and logs every ten seconds: how much sound
came in how long, the share of a core the decoding took, the slowest
piece, and what the fetch task's stack has left.

On a StickS3, over 70 seconds of NPR's stream (32 kHz, two channels, 96
kbps), with the CPU at its default 160 MHz and the decoder's memory in
PSRAM:

| | |
|---|---|
| Decoding | 11.5% of a core: a second of sound in 115 ms |
| The slowest piece of the stream (1 KB, two or three frames) | 15.3 ms |
| The fetch task's stack | 14952 bytes of 32768 never used |
| On connecting | 14 seconds of sound in the first 10: the station sends some four seconds at once |
| Frames decoded, and bytes that were no frame's | 2074, and none |
| Free memory | 113 KB internal, 8.3 MB of PSRAM |

## Two consoles

Network games of nes-drmario's netplay ROM have been hosted, joined and
played on hardware with this firmware, a StickS3 on the console that
hosted and a StickC Plus2 on the one that joined, one of them for 35
minutes. That ROM's README has what the logs counted: a delay of 1 tick
for most of every game, about one frame in a hundred waiting for buttons,
and next to no reply misheard. Under the tests the service runs
against that ROM on two simulated consoles; `conn.c` runs only on a
nesp32. What to look for, with that ROM (`../apps/drmario`,
`build/drmario_net.nes`) on each console:

1. **One console, no other.** A computer on the cable in place of a
   nesp32, `host/serial_host.py <port> --idle`: HOST GAME starts a game at
   once against an opponent who never presses a button. This tries the ROM
   and the link, and nothing of `conn.c`.
2. **One nesp32.** Its screen should say `NES: DRMA v2` once the ROM's
   menu is open (2 PLAYER GAME on the title), and the menu the nesp32's
   address. HOST GAME: the nesp32's screen says `Waiting for player 2` and
   the address again. The log says if it could not listen.
3. **Two ends.** The other console with a nesp32, or with a computer on
   the cable (`host/serial_host.py <port> --game`): JOIN GAME there, the
   first one's address, Start. Both screens say which player they are,
   and the game starts on both. In play `waiting` on a nesp32's screen
   counts frames in which its console brought it no new buttons, which is
   a game standing still for a frame; on one network it should grow
   slowly, and the reply times stay where the setup ROM's link test had
   them.
4. **One end switched off**, and the other console back at its title
   within a few seconds.

A session's line at its own rate (PEER's RATE): the log says when it
changes and why (`peer: line at 14 cycles a bit: the session's, as its
console asked`, and back to 21 when nothing is heard at it, or at the
session's end), and each `peer:` line has `line 14` or `line 21`. Jackal's
netplay ROM asks for 14: on a StickS3 and on a StickC Plus2, sessions
with the music playing stayed at 14 throughout, with 0.6% to 0.7% of
their replies misheard and asked for again (November 2026).

A game's save (PEER's SAVE ops, `docs/PROTOCOL.md`, "A game's save"):
Tecmo Super Bowl's netplay ROM (`../apps/superbowl`) copies the console
that hosts' save to the other's before a session, about 6.6 KB, when the
two differ and player 2 says yes. It has been tried only in the
simulation. On hardware, look for the copy's time across the network
(`arq.c` sends more than a datagram's worth as a window of 2 KB, some
0.2-0.5 s for the save in `tests/test_arq.py` at 5-60 ms each way), and
that the ticks that follow it are numbered from the first byte after it.

A desync's dump (PEER's DUMP, `docs/PROTOCOL.md`): the log has it at
once, a heading naming the ROM and the tick, 32 lines of hex and `dump
end`, and the nesp32 keeps the last one in NVS (`dumphead`, `dumpram`,
written once a dump by the worker in `radio.c`) and says it again a second
after it starts or a ROM says hello, then each minute, five times. Flashed
on a StickS3 and a StickC Plus2 (November 2026); the web site's log page
(`web/log/`, pull request #105) recorded a kept dump from earlier with its
Restart button. A ROM's hello is in the log too (`radio: app TSBO version
1`).

A console that freezes sends no dump, and its nesp32's log goes quiet
with the games alike to the last digest; the other's says the session
ended (`OTHER STOPPED` on its console). Nothing on the nesp32 can tell
more. For Tecmo Super Bowl, its debug build (`superbowl_net_debug.nes`,
`NET_DEBUG`) keeps what the console last did in its own save RAM and
shows it on NETWORK GAME after a Reset: `docs/DEVELOPMENT.md`, "Logs and
crash dumps". That found the freeze of November 2026, which followed the
StickC Plus2 though nothing in either nesp32's log was amiss.

What `conn.c` leans on: lwIP's sockets from a task on the Wi-Fi's core, a
non-blocking `connect` waited for with `select`, and a look for received
bytes once a millisecond, with at most one datagram sent each time.
