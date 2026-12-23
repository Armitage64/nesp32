# NES Jukebox

Stream music from NES `.vgm` rips to a real NES over the controller-2
serial link first made for [nes-radar](https://github.com/k6lcm/nes-radar),
and play it on the console's own APU.

The link ROM's host is a [nesp32](../..): one firmware for every NES
application that uses the hat on controller port 2. The jukebox is this ROM
and nesp32's JUKE service, with its RAW service for sampled sound; there is
no firmware of its own here any more.

A proof of concept, and work in progress. See [`PLAN.md`](PLAN.md) for the
design and phases, and [`docs/PROTOCOL.md`](docs/PROTOCOL.md) for the
stream format and how the ROM uses the link.

## Status

**The link ROM plays from nesp32's firmware on hardware**: an M5StickS3 on
the MiSTer's NES core. Three tracks of music and one of sampled sound, at
20338 samples a second, sounded right; tracks changed from the controller
and from the nesp32's buttons, also in the middle of a sound, and followed
one another by themselves. In about 15000 requests the nesp32 sent no reply
twice, the console's buffer never ran dry, and the nesp32's slowest reply
took 474 microseconds. On the simulated console the same ROM and firmware
come out frame for frame and sample for sample, over a line that models
every bit, whatever is lost or damaged on the way. **Sampled sound has
played on a real NES from a StickC Plus2**, with the hat on its PCB, at
10169, 11622 and 20338 samples a second, and pausing a sound with A and
playing it on works there; and at 16271 on the hat with its 3.3 kΩ TX
pull-up. Later runs on that hat did not play 20338: the routine at 8
cycles a bit hunted for each start bit, and on a real NES that hunt lost
bytes where the throughput test's tracking receiver lost none at 8, 7 and
6 cycles. The two fastest rates, 20338 and 23244 (new), have a tracking
routine now, and **both play correctly on a real NES** from the hat.
Still untried with a nesp32: a long run, and sound at 7748 and 13559.

| Part | State |
|---|---|
| Converter from `.vgm`/`.vgz` to the `.jbs` stream, and from WAV and MP3 to `.pcm`, which MP3 files have taken the place of | done |
| Player ROM, with a song built in (`build/jukebox.nes`) | tested on py65, where every song plays frame-exact; confirmed by ear in Mesen 2 and on a real NES |
| The screen and the controller, on both ROMs | tested on py65; they worked on a real NES before the link changed, and are unchanged |
| Link ROM (`build/jukebox_link.nes`): the ROM on nesp32's library, and nesp32's JUKE and RAW services | working on a StickS3 with the MiSTer's NES core, at 85227 baud; tested together over a cycle-exact simulated line |
| MP3 files, played as they are | the way to play recordings. Working on the MiSTer's NES core with a StickC Plus2 (2026-12-23): a 48 kbps file, with pause and resume; tested on py65 against nesp32's own firmware code. Not yet tried on a real NES, or with a StickS3 |
| Sampled sound through `$4011`, at 7748 to 23244 samples a second | heard from a nesp32 on the MiSTer at 20338, and on a real NES at 10169, 11622, 16271, 20338 and 23244; all seven rates are tested on the simulated line |
| Music from Zophar's Domain: the search, a game's tracks, a track played | working on a real NES with a StickS3, and on the MiSTer with SNAC with a StickC Plus2 and with a StickS3 with a Bluetooth keyboard (2026-11-29 and 30); tested on py65 against nesp32's code |

Until October 2026 the jukebox had a link protocol of its own, at 38400
baud, a MicroPython firmware for the Stick, and a desktop streamer for an
FTDI cable. **That is what played on a real NES**: music from a StickC
Plus2 with no resends, and a 30-second clip of sampled sound at 10169 and
at 20338 samples a second. All of it is in this repository's history, and
what bringing it up found is in [`PLAN.md`](PLAN.md). The sound routines,
the player, the screen and the stream format are unchanged from then; the
link under them is nesp32's.

## Building the ROM

Needs [cc65](https://cc65.github.io/) (`ca65`, `ld65`), a C compiler,
Python 3, and [nesp32](../..), the top of this repository (or
`NESP32=`). The link's library for the console comes from it, and its
firmware's link and services are built for this computer, for the tests to
run the link ROM against.

```sh
make                                      # original demo tune
make SONG="music/01 Running About.vgz"    # any rip, or a .jbs
```

`make` builds two ROMs: `build/jukebox.nes` with the song built in, and
`build/jukebox_link.nes`, which asks a nesp32 on controller port 2 for
its music. It says hello to nesp32's firmware as `JUKE` and asks for the
JUKE and RAW services.

The standalone ROM is `build/jukebox.nes` (NROM-256, mapper 0, for its
song; the link ROM, with none, is an NROM-128). Open it in an emulator
such as Mesen, or copy it to a flash cart. A song can be up to 24 KB of
stream, which covers every rip tried so far (6-14 KB).

## The screen

![The menu of the tracks](docs/screen-menu.png)
![The screen while a track plays](docs/screen.png)

Both ROMs show the same screen: the title, the game a track came from and
the track's name on a line each, a clock with the position and the track's
length, a status line, and 28 bars that follow the music. The clock counts
the frames the console has played, so it stops when the music does.

The bars are not a spectrum of the sound, which the console cannot hear.
They are drawn from what the stream writes to the APU: each channel lights
the bar for its pitch (four bars to the octave, C1 at the left) to the
height of its volume, and the bars then fall by themselves. The noise
channel sits on the right by its period.

The link ROM begins with a menu of the nesp32's tracks, a row each where
the bars go, and the game and name of the one the cursor is on above it.
It is the menu whenever the music is stopped, with the cursor on the
track it was at. The foot of the screen says what the buttons do: on the
menu, what A does on the row the cursor is on (`A : SEARCH` on the first,
`A : PLAY` on a track; `A : OPEN   B : BACK` in a search's results,
`A : PLAY   B : BACK` in a game's tracks), and on the files' menu on the
cartridge `SELECT : MENU`; with the music playing, a picture each for play
and pause, and `B : BACK`.

Controller 1:

| Button | Link ROM, menu | Link ROM, playing | Standalone ROM |
|---|---|---|---|
| **Up**, **Down** | the track before or after; from the first round to the last | | |
| **Left**, **Right** | a page of eight up or down | previous or next track, and play it | |
| **Start** or **A** | play the track the cursor is on, from its start | pause, resume. During sampled sound only **A** is looked at, and pauses | pause, resume |
| **B** | nothing | stop, and back to the menu. Not during sampled sound, until **A** has paused it | |
| **Select** | on nesp32's cartridge, back to its menu; built by itself, nothing | the same. Not during sampled sound, until **A** has paused it | |

While the music is paused the clock flashes. Sampled sound has no clock:
its line shows its length alone, and paused, the status line says
`PAUSED`.

On the link ROM the controller only asks: the press goes to the nesp32 as
a button request, and the nesp32 changes the track as it does for its own
buttons, so the name on the screen changes when the new track's first
frame plays, about a quarter of a second later. A press is sent until it
is answered and done once, however noisy the line.

### Music from Zophar's Domain

The files' menu begins with a row of its own, `[SEARCH INTERNET]`. A there is the
search screen: NESpedia's keyboard, shared with it (nesp32's
`nes/lib/keyboard.inc`), and a Bluetooth keyboard paired with the nesp32
types as it does there. Start, or Enter, has the nesp32 search Zophar's
Domain's NES music for the words, and the results are then the menu, a
game a row, with its year and who made it where a track's name goes;
over the foot, in a small grey font as the weather credits Open-Meteo,
`MUSIC FILES: ZOPHAR'S DOMAIN`. Zophar's has some games twice under one name, alike in every column
(Metroid: the NES's, and the Famicom Disk System's, which needs its sound
chip): the second is `Metroid (2)`. The search screen has NESpedia's
colours, which it puts up in place of the player's while it is shown. A
opens a game: the nesp32 fetches its NSF, and its tracks are the menu,
which play as the files do. A game given up with B while it is being
opened is not the menu when it comes, and A on it again has its tracks at
once. B goes back a list: from a game to
the results, and from the results to the search screen, which keeps the
words; there, Select is the files again, and gives up a search under way.
On the files' menu the cursor on `[SEARCH INTERNET]` shows `SEARCH BY GAME` where a
track's name goes. What went wrong is
said in the nesp32's own words: on the search screen's status line
(`NOTHING FOUND`, `THE NESP32 HAS NO WI-FI`, `UPDATE NESP32` for a firmware
from before the search), or, for a game, where the cursor's names go
(`NEEDS VRC6`). Nothing is kept on the nesp32: a reset of the console
lets go of it. Tested on py65 against nesp32's own firmware code
(`tests/test_search.py`).

On a real NES with a StickS3 (2026-11-30), timed by hand: a game's tracks
on the menu about 3 s after A on it, most of that its page and its zip
fetched over HTTPS, and a track's first note 2 to 3 s after A on it, while
the nesp32 runs the song through once for its length. The same on the
MiSTer with SNAC, with a StickC Plus2 and with a StickS3 with a Bluetooth
keyboard connected (2026-11-29). A StickC Plus2 has not been timed on a
real NES.

| Button | Search screen | Results | A game's tracks |
|---|---|---|---|
| **D-pad** | over the keys | the game before or after, a page | the track before or after, a page |
| **A** | type the key; on the arrow, small letters or capitals | open the game | play the track |
| **B** | delete a character | back to the search screen | back to the results |
| **Start** | search | open the game | play the track |
| **Select** | back to the files, also on nesp32's cartridge; a search under way is given up | on nesp32's cartridge, back to its menu | the same |

The search screen is in nametable 2, with tiles of its own in the CHR's
second 4 KB, which the player's screen leaves empty; `tools/gen_ui.py
build --search-preview search.png` draws it.

The link ROM's status line also says what is wrong with the other end:
`WAITING FOR LINK` when nothing answers, `UPDATE NESP32` when the firmware
there has no jukebox in it, and `NO MUSIC FOUND` when it has no tracks.

The tiles, the screen's layout and the lookup tables all come from
`tools/gen_ui.py`, which `make` runs. `tools/gen_ui.py build --preview
screen.png` writes the still screen as a picture, to check a change to the
layout without a console.

For debugging, [Mesen 2](https://www.mesen.ca/) can import
`build/jukebox.dbg` (cc65 debug info), so its debugger, memory viewer and
watch list show the ROM's labels, such as `head`, `tail`, `underruns` and
`stream_error`. A write breakpoint on `$4000-$4017` stops at each frame's APU
writes.

## Music on a nesp32

The tracks are files in the nesp32's flash, in a folder called `tracks`,
and are played in the order of their names. Rips of NES games' music go
there as they are, `.vgm` or `.vgz`: the next time the nesp32 starts it
makes each into the stream the console plays, which its screen shows as
`Converting 3/12`, and puts that in the rip's place as a `.jbs` file of the
same name. So each is converted once, and the `.jbs` files on the drive are
the music it has. A rip still there after a start is one that could not be
played. There are 3968 KB for them, and a track is a few kilobytes.

**A StickS3** is given them as any USB drive is. Run
[the setup ROM](../setup) with the StickS3 on controller port 2, choose
Enable USB Drive on its status screen, and plug the StickS3 into a
computer: a drive called `NESP32` appears. Copy the music into its `tracks`
folder and eject the drive, and the nesp32 restarts with the music. (B on
the console, or the nesp32's front button, also ends it; eject first.)
While it is a drive its USB port is not the serial port it is flashed
through, which comes back with the restart.

**A StickC Plus2** cannot be a drive: its USB port is a serial port and
nothing else. Its music is written from a computer, over that port, by
nesp32's `tools/put_files.py`, which builds the whole filing system on the
computer and writes it over whatever tracks the nesp32 had, so the files
named are the playlist. It works for a StickS3 too, and needs ESP-IDF (the
firmware's own build) to make the filing system. `tools/deploy.py` here
calls it, after converting what it is given on this computer (into
`build/tracks`): rips to `.jbs`, and WAV files to `.pcm`. MP3 files go as
they are. With the nesp32 on USB, and already running
[nesp32's firmware](../../firmware/README.md):

```sh
pip install construct esptool
tools/deploy.py                              # everything in music/
tools/deploy.py music/a.vgz music/b.mp3      # these, in this order
tools/deploy.py -p /dev/cu.usbserial-XXXX music/
../../tools/put_files.py music/              # or nesp32's own: .vgm, .vgz, .jbs, .pcm and .mp3, in name order
```

**Recordings go there as MP3 files, best at 48 kbps with one channel**, and
play as they are: see "MP3 files", below. The `.pcm` files that were the way
before still play ("Converting to `.pcm`").

Plug the hat into controller port 2 and start `build/jukebox_link.nes` on
the console. The order of powering up does not matter. Nothing plays until
a button says so: the menu's, or the nesp32's own:

| The nesp32's button | The controller | What it does |
|---|---|---|
| **A** (front) | **Start** or **A** | pause, resume. From stopped, play the track the nesp32 is at from its start |
| **B** (side) | **Left** | previous track, and play it |
| **Power**, tapped | **Right** | next track, and play it |
| **B**, held 2 s | | power off |

- A pause is heard within a frame or two and keeps what the NES has
  buffered, so the music goes on from the same place.
- A change of track is heard at once, and the music starts again after
  about a quarter of a second: the NES drops the seconds it had buffered.
- Resetting the NES stops the music: the ROM says hello again, and the
  nesp32 starts its service from nothing, at the track it was on.
- A looping track plays twice round its loop, and after the last track the
  first plays again.

The nesp32's screen shows the track being sent and `PLAYING`, `PAUSED`,
`STOPPED` or `SOUND`, with two counts that should stay at 0: `again`,
replies it had to send twice, and `dry`, frames the console found its
buffer empty.

Without a nesp32, nesp32's `host/serial_host.py --tracks build/tracks`
answers the console from a computer, on nes-radar's FTDI cable, with the
same firmware code. It has not been run on a cable.

## MP3 files

**The way to play a recording is to put a 48 kbps mono MP3 of it in the
nesp32's `tracks` folder.** The nesp32 decodes it as it plays, and the
console gets it at the fastest rate it takes, 23244 samples a second. There
is nothing to convert to a format of the jukebox's own. It needs firmware
newer than 0.5.0.

Any MP3 plays: one channel or two, any of MP3's rates, a fixed bit rate or
a variable one. But the console plays one channel, through 7 bits, with
nothing in it above 11 kHz, so a bigger file mostly takes up room. All the
files together have 3968 KB, and a little of that is the filing system's:

| | A minute | All that fits |
|---|---|---|
| **MP3, 48 kbps** | 360 KB | 11 minutes: two five-minute songs |
| MP3, 64 kbps | 480 KB | 8 |
| MP3, 128 kbps | 960 KB | about 4 |
| `.pcm`, at the same 23244 samples a second | 1395 KB | under 3 |

To make one from a bigger MP3, or a WAV file:

```sh
tools/shrink_mp3.py song.mp3 music/song.mp3         # one channel, 48 kbps
tools/shrink_mp3.py song.wav music/song.mp3 --title "Band - Song"
ffmpeg -i song.wav -ac 1 -ar 24000 -b:a 48k song.mp3      # the same, with ffmpeg itself
```

`shrink_mp3.py` needs `ffmpeg` (`brew install ffmpeg`), or `lame` and macOS's
`afconvert`. Then copy the file to the drive of a StickS3, or write it with
`tools/deploy.py` ("Music on a nesp32", above).

It works on the MiSTer's NES core with a StickC Plus2 (2026-12-23): a 48 kbps
file sounded right, and pausing it and playing it on worked. Decoding took
20 to 22% of a core once the buffer had filled, and a song of
4:49 played to its end with the console never ahead of the decoder. It has not been tried on a
real NES or with a StickS3, which decodes a radio station at 96 kbps in two
channels with 11.5% of a core.

- The names on the screen are the file's tag's, the artist where a game's
  name goes; with no title in the tag, the name of the file, as "Band -
  Song". `tools/deploy.py` numbers its files, so it gives a file with no
  title in it a tag with its name.
- The length on the screen is the encoder's count of its frames, or worked
  out from the bit rate.
- The console shows the track and waits a moment for the first half second
  to be decoded. A pauses and plays on, as with any sampled sound.
- The nesp32's log says every ten seconds what share of a core the decoding
  took (`work:`), and at the end of a file how often the console was ahead
  of it (`mp3: over, ... dry 0`), which should be 0.

## How sampled sound plays

An MP3 file, or a `.pcm` one, is sampled sound to the console: speech, a
song off a CD, anything recorded. A sound track sits in a playlist beside
the music. When its turn comes the console shows its name and `SAMPLED SOUND`, and then plays it
through `$4011`, its 7-bit DAC, as the bytes arrive: one byte a sample, at
a baud rate of its own. **From a nesp32 a sound has played on the MiSTer's
NES core**, at the fastest rate, and in simulation at all six. The routines
that do it played on a real NES from a StickC Plus2, at the default rate
and at the fastest, under the MicroPython firmware this repository used to
have.

While a sound plays the console does nothing else: its screen stands still,
with the bars down and the sound's length, and of its controller only
button A is looked at. **A pauses the sound**: the console leaves it, the
status line says `PAUSED`, and the whole controller works again, so Left
and Right change the track from there, and B stops it. Start or A
plays the sound on from where it was left, to within a few hundredths of
a second. This is tested on the simulated console at all seven rates, and
works on hardware.

A button on the nesp32 ends the sound and then does what it always does,
except that A stops: the nesp32's own button does not pause a sound, and
A again plays it from its start. See [`docs/PROTOCOL.md`](docs/PROTOCOL.md),
part 4.

A NES left in the middle of a sound (the nesp32 lost its power) waits for
the rest. Starting the nesp32 again frees it; so does Reset.

### Converting to `.pcm`

Before the nesp32 decoded MP3 files a recording had to be made into a `.pcm`
file on a computer. **Use an MP3 instead** (above): at the same rate it is a
quarter of the size. A `.pcm` file is a byte for each sample, as it goes to
the console, so it is still what to use for a rate other than the fastest,
for a test tone, or to hear without a console what the DAC would make of a
sound. Any there already are still play.

```sh
tools/mp32pcm.py song.mp3 music/song.pcm            # or tools/wav2pcm.py song.wav ...
tools/mp32pcm.py song.mp3 music/song.pcm --period 8 --title "Band - Song"
tools/wav2pcm.py --tone 440 music/tone.pcm          # a test tone
tools/pcm_preview.py music/song.pcm build/song_nes.wav
```

- `mp32pcm.py` has no decoder of its own: it runs `ffmpeg` if there is
  one, and macOS's `afconvert` otherwise. It takes whatever they read.
  `wav2pcm.py` needs nothing, and is slow on a long file (about a third
  of the file's length).
- `--period` picks the rate, in CPU cycles a bit: 21, 16 (the default,
  10169 samples a second), 14, 12, 10, 8 (20338) or 7 (23244). A minute is
  465 KB at the slowest and 1395 KB at the fastest.
- `--seconds` keeps only that much from the start, for a nesp32 with
  little flash to spare.
- `--title` is what the console shows, "game - track" as for music. It
  defaults to the file's name.
- `pcm_preview.py` writes a WAV of what the console's DAC would put out,
  from the ROM's own routine on the simulated console. It is the way to
  hear a file without a console: an emulator has nothing on its controller
  port to send the bytes. It plays the first 10 seconds unless told
  otherwise. In it a full-scale tone has its noise 41 to 46 dB down within
  the band the rate carries, which is what 7 bits through the DAC's curve
  give; the console's own output filter is not modelled.

`tools/deploy.py` takes `.pcm` files in a playlist, and makes `.wav` files
into them at the default rate, 610 KB a minute: make a WAV file an MP3 first
(`tools/shrink_mp3.py`) unless `.pcm` is what is wanted. `--seconds` on the
converters keeps a clip short.

## Not done

- **Music from Zophar's Domain with a StickC Plus2 on a real NES.** Tried
  with a StickS3 there, and with both boards on the MiSTer with SNAC
  ([`PLAN.md`](PLAN.md), "Planned: music from Zophar's Domain (NSF)",
  "Where it stands").
- **The rest of the controller during a sound.** Only A is looked at,
  which pauses; Start, Left, Right and B work once it has. They are behind
  the controller's shift register, which is clocked only with the line to
  the nesp32 held low. A console could hold it low across eight samples
  and read a button in the stop bits of each, over and over, at the same 3
  cycles a sample that A costs; the line would then never be quiet, and
  the nesp32 would have to take the pulses stopping, not starting, for a
  console that has left. At 14 CPU cycles a bit and slower there looks to
  be room to read all eight inside one sample. Neither is begun, and
  neither has been worked out further than on paper.
- **MP3 files on a real NES, and with a StickS3.** Tried with a StickC Plus2
  on the MiSTer, at 48 kbps. Bigger files, such as 128 kbps in stereo, have
  not been tried on hardware.
- A long run with nesp32's firmware, and sound at 7748 and 13559 samples a
  second on hardware.
- **A nesp32's clock out by more than 1% at 20338 or 23244 samples a
  second.** Their routines follow each byte's start bit a cycle at a time,
  which keeps up with a line that is out by less than a cycle a byte: 1.3%
  at 23244, and on py65 they lost the sound at 1.3% either way. They lock
  on over the lead 2 cycles at a time, and on py65 played whole from 1%
  slow to 1% fast wherever they began. A nesp32's UART is far nearer than
  that; how near is not measured.
- **A gap in a sound at 20338 or 23244 samples a second.** Their routines
  track each start bit from the one before and go by the clock, so they
  read a gap as bytes of mark, which they play at the DAC's middle, and
  come out of it out of step. The nesp32 leaves no gap: its UART has 2 KB
  in hand, some 90 ms of sound. The slower routines hunt for every start
  bit, and wait out a gap.

## Converting music

```sh
python3 tools/vgm2jbs.py music/*.vgz --out-dir build/jbs
python3 tools/vgm2jbs.py song.vgm -o song.jbs --report song.json
```

Each conversion prints the stream size and bytes per frame (mean, 99th
percentile, maximum, worst second), plus anything it had to drop, such as
DMC writes and data blocks, FDS writes, or other chips.

An NSF or NSFe, a game's own sound driver, is made into `.jbs` files by
running it: INIT once and PLAY every frame, on py65, and the frames' writes
go the way a rip's do. An NSF has no loop and no end, so each track is
given them:

- its name, length and fade from its playlist: the `.m3u` beside the NSF
  with the same name (or `--m3u`), or an NSFe's own. `--all` makes the
  playlist's tracks, in its order; with no playlist, every song;
- where the playlist gives none, a length of `--seconds` (150) and a fade
  of `--fade` (3). The fade brings the pulse and noise channels down to
  nothing, and switches the triangle off half way;
- two seconds with nothing to hear end a track half a second into them,
  so a jingle is not followed by silence.

One that needs a cartridge's sound chip (VRC6, VRC7, FDS, MMC5, N163,
Sunsoft 5B) is refused. The nesp32 does the same itself, for music from
Zophar's Domain (above); a `.jbs` file made here goes on it as any track
does.

```sh
python3 tools/nsf2jbs.py music/game.nsf --all --out-dir build/jbs
python3 tools/nsf2jbs.py music/game.nsf --song 3 --seconds 120 -o build/song.jbs
```

VGM rips are copyrighted, and so are NSFs and most recordings. Keep them in
`music/`, which git ignores, as it does `.pcm` files anywhere.

## Tests

```sh
python3 -m venv .venv && .venv/bin/pip install -r requirements-dev.txt
.venv/bin/python -m pytest
```

`make test` does the same. The ROM tests build both ROMs and run them on
py65, so they need cc65 and nesp32's tree; they skip without
either. The link ROM's tests run it against nesp32's own link and
services, built for this computer, over a model of the serial line that
is exact to the CPU cycle. The full suite takes about ten minutes, mostly
that simulation.

The tests build synthetic VGM files in code. The central test encodes
random register writes, decodes the stream, and checks with the APU
write-order model that every frame, including a second pass through the
loop, has the same effect as the original writes.
