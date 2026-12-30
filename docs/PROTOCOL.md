# The nesp link protocol

How an NES talks to a nesp32 (an M5Stack Stick with nesp32's firmware)
on controller port 2, for every application at once: one frame format, a set of numbered services, and a
hello by which a ROM says which of them it needs.

Status: version 1. The frames and the hello are implemented by
`firmware/components/` and `nes/lib/`. Each service is tested with the
ROM that uses it, on a simulated console over a cycle-exact line, and has
run on hardware with it; section 5 has which ROM that is, and the
[DEVELOPMENT](DEVELOPMENT.md) table how far each has got. The services
marked *reserved* have a number and no ops.

Every number in this document comes from `proto/nesp.toml`, from which
`tools/gen_proto.py` writes a C header, a ca65 include and a Python module.

## 1. The line

The wiring is the nesp32's hat ([`WIRING.md`](WIRING.md), and the board in
[`hardware/`](../hardware/)): the nesp32 drives D0 (bit 0 of
`$4017`, inverted by the port's buffer) and reads OUT0 (bit 0 of `$4016`
writes), which rests at mark.

| | |
|---|---|
| Rate | 21 NES CPU cycles a bit, both ways: 85227 baud on an NTSC console, 79172 on a PAL one |
| Console to nesp32 | 8N1 |
| nesp32 to console | 8N2: the second stop bit is the console's time to store a byte |
| CRC | CRC-16/CCITT-FALSE (polynomial `$1021`, start `$FFFF`), high byte first |

The console bit-bangs both directions by counting CPU cycles
(`nes/lib/gen_link.py`). Once a frame it also reads its controller, which
holds OUT0 low for 94 cycles; the nesp32's UART takes that for a byte, and
the nesp32's decoder passes over it.

**The nesp32 hears which console it has.** The console's routines count
its own cycles, so the same ROM's rate is a PAL console's on a PAL one,
7.6% slower, and nothing on the console knows or says so. The two rates
are too far apart for a UART to hear one at the other, and the nesp32
finds the console's from that ([`PAL.md`](PAL.md)): bytes of four or more
between two quiet lines, with no good request in them, are a miss. The
first miss changes its UART to the other clock, until a request has been
good at one; after that it takes eight in a row. Only at the link's own
rate: at a session's (PEER's RATE) what is not heard is that rate's, and
PEER puts the line back. The clock last settled on is kept over power-off
and tried first. Every rate the nesp32 sets is then
that clock's, a run's and PEER's RATE as much as the link's.

## 2. Frames

The console is in charge. The nesp32 sends only in answer to a request, and
answers every request it acts on with exactly one reply.

```text
request   $4E, SVC, OP,     SEQ, LEN, PAYLOAD[LEN], CRC_HI, CRC_LO     console to nesp32
reply     $A5, SVC, STATUS, SEQ, LEN, PAYLOAD[LEN], CRC_HI, CRC_LO     nesp32 to console
```

| Field | Meaning |
|---|---|
| `SVC` | the service asked (section 5). A reply repeats it |
| `OP` | what is asked of it |
| `SEQ` | the request's sequence number. A reply repeats it |
| `LEN` | bytes of payload, 0 to 127. Bit 7 is always 0 |
| `STATUS` | how it went (section 3) |
| CRC | over `SVC` through the last byte of the payload |

**A new request has a new `SEQ`.** The console's library counts it up by
one for each.

**The same request again gets the same reply again.** If a request has the
`OP`, `SEQ`, `LEN` and CRC of the last one the nesp32 answered for that
service, the nesp32 sends the bytes it sent then and does nothing else. So
a console that heard no reply sends the request again unchanged
(`nesp_again`), and nothing is done twice: a piece of a password is not
added twice, a stream does not skip. Two replies are never held for a
repeat: a hello's, and one whose status is busy.

**Only the newest request is acted on.** If the nesp32 finds several
requests waiting, it drops all but the last. The console listens only
just after it asks, so the older ones are past answering, and it will ask
again for anything it still wants.

**The nesp32 is never silent on purpose.** Whatever takes time (joining a
network, a scan, a fetch) is started by one request and asked after by
others. A request for something not ready is answered at once, with a
state or with busy.

**A reply that is not for the request is dropped.** The console checks the
marker, the service, the sequence number, the length against its buffer,
and the CRC. Anything else is the same as no reply.

The nesp32's decoder looks for `$4E` and a good CRC, and passes over
anything else a byte at a time. A marker in the noise with a plausible
length does not hold up the request behind it.

### Short frames

A frame is seven bytes at the least, and a game that asks something in
every one of its frames pays for each byte both ways: at this rate a byte
out is 210 CPU cycles and a byte back 231, of the 29780 in a frame, and
the console can do nothing else meanwhile. For that there is a second kind
of frame:

```text
short request   $D0 + N, DATA[2 or 3], CRC_HI, CRC_LO     console to nesp32
short reply     $B0 + N, DATA[1 or 2], CRC_HI, CRC_LO     nesp32 to console
```

`N` is a count, 0 to 3, in the low two bits of the first byte. A request
has two bytes of data if its `N` is under 2 and three if not, and its CRC
is over its marker and its data. There is no service, no op, no sequence
number and no length: a short request goes to the one service in use that
takes them, and what its values mean is that service's.

A reply has one byte of data or two, as the service has it for what was
asked: the console knows which from what it asked, and listens for that
many. Its CRC is over the request's first byte of data and then its own
marker and data, so a reply cannot be taken for the answer to another
request. A reply with `N` = 3 and one byte of 0 says that nothing took the
request. A service may also make no reply, and the console then asks again.

A short request is never answered from a held reply, and the console's
library does not keep one to send again (`nesp_short`): the service makes
the same request again harmless, as PEER does. Like any request it is
found by its marker and its CRC, in whatever else is on the line, and of
several requests waiting only the newest is acted on.

**No short request spans a quiet line.** A short request is five bytes or
six, two of them its CRC. One that loses a byte on the line, and is then
made up to its length by the first byte of the console's next request, can
pass that CRC far more often than one damaged at random: where the byte
lost was 0, about one time in 256, and 0 is the commonest byte a game sends
(no button down). Found in Jackal's simulation, at 10 cycles a bit with a
nesp32 whose clock was 1.5% fast: the other console was given buttons
nobody pressed, and the two games went apart. A console sends a request's
bytes back to back, so the nesp32 marks where the line has been quiet for
`LINK_GAP_US` (3 ms) between two bytes (`nesp_link_gap`, from its link
task, which has an event for every byte), and a short request is never
found across such a place. A console's next request comes 3 ms or more
after its last: at the soonest, when its wait for a reply runs out (4.15
ms). It is the nesp32's alone: no ROM changes for it.

Only PEER has them so far. nes-contra's exchange was 10 bytes out and 11
back as frames, and 6710 cycles of each frame on the simulated console; as
short frames of 5 and 4 it is 3112.

### How the check was chosen

The first design had nes-drmario's two running sums in place of a CRC,
since they need no table. Measured on 60,000 damaged frames of each kind:

| What was wrong | Sums, mod 256 | Sums, mod 255 | CRC-16 |
|---|---|---|---|
| 1 bit | 0 | 0 | 0 |
| 2 bits | 407 | 0 | 0 |
| 3 bits | 91 | 40 | 0 |
| 4 bits | 37 | 7 | 5 |
| a byte turned to `$00` or `$FF` | 0 | 393 | 0 |
| a burst of up to 32 bits | 1 | 0 | 1 |

The figures are frames that passed their check. The sums let through two
wrong bits one time in 150, so the link has the CRC. The console works it
out in 39 bytes of code and 66 cycles a byte with no table, or in 35
cycles a byte with a 512-byte table if a ROM defines `NESP_CRC_TABLE`.

## 3. Status

| Value | Name | Meaning |
|---|---|---|
| `$00` | OK | |
| `$40` | ATTENTION | a flag, set on any reply: the nesp32 has an event waiting (SYS EVENT) |
| `$80` | NO_SERVICE | this firmware has no such service |
| `$81` | NO_OP | the service has no such op |
| `$82` | BAD_ARG | the payload is not what the op takes |
| `$83` | BUSY | not now: ask again, with a new `SEQ` |
| `$84` | INACTIVE | the service was not asked for in a hello |
| `$85` | NO_WIFI | |
| `$86` | NOT_FOUND | |
| `$87` | FAILED | |
| `$88` | VERSION | the hello speaks a protocol this firmware does not |

Bit 7 marks an error. The console's library takes the attention flag off
the status and keeps it apart (`nesp_attention`).

**INACTIVE tells a ROM that the nesp32 was switched off and on.** A nesp32
that starts knows of no hello, so a ROM's first request to one of its
services is refused with it. The ROM says hello again.

## 4. Hello: which services a ROM needs

The first request a ROM makes after reset is SYS HELLO. It is how the
nesp32 knows what is on the console, with nothing chosen on the nesp32.

```text
request payload   PROTOCOL, APP[4], APP_VERSION, REPLY_MAX, SERVICE, SERVICE, ...
reply payload     PROTOCOL, MAJOR, MINOR, PATCH, BOARD, REQUEST_MAX, MISSING, SERVICE, ...
```

| Field | Meaning |
|---|---|
| `PROTOCOL` | 1 |
| `APP` | four characters that name the ROM: `SETP` is the setup ROM |
| `REPLY_MAX` | the longest reply payload the ROM can take, 16 to 127. Until a hello the nesp32 sends no more than 32 |
| `SERVICE` ... | the services the ROM needs |
| `MAJOR`, `MINOR`, `PATCH` | the firmware's version |
| `BOARD` | 1 StickC Plus2, 2 StickS3, 3 a computer standing in |
| `REQUEST_MAX` | the longest request payload the nesp32 takes: 127 |
| `MISSING`, `SERVICE` ... | how many of the services asked for this firmware lacks, and which |

On a hello the nesp32 stops every service that was in use and starts the
ones named, each from nothing, forgets every reply it held, and shows the
application on its own screen. SYS is always in use and need not be named.

The status is NO_SERVICE if any service asked for is missing, and VERSION
if the protocol is not one the firmware speaks; the payload is the same
either way, so a ROM can say "update the nesp32" and what for.

A reset of the console is a new hello, so changing cartridges needs
nothing done on the nesp32.

## 5. Services

| `SVC` | Name | For | State |
|---|---|---|---|
| `$00` | SYS | hello, status, strings, the time, events | done |
| `$01` | NET | Wi-Fi setup; sockets later | Wi-Fi done |
| `$02` | RES | resources by name: fetch, lay out, read as a stream or as numbered records | reserved |
| `$03` | RAW | a run of bytes at a rate of its own with framing off: sampled sound, rate trials | done |
| `$04` | PEER | a lobby and a lockstep relay of buttons for two consoles | done |
| `$05` | DIAG | the link's counters and test patterns | done |
| `$06` | KBD | a Bluetooth keyboard: what is typed on it, and pairing one | done |
| `$07` | HTTP | any address's reply as it came: its status, type, length and the start of its body | done |
| `$10` | JUKE | the jukebox: the playlist as a stream, the buttons, sampled sound | done |
| `$11` | WIKI | NESpedia: a search, and the article it finds as numbered lines | done |
| `$12` | RADAR | NES Radar: an airport, and the aircraft round it | done |
| `$13` | TUNER | a radio station from the Internet, as sampled sound | done |
| `$14` | WEATHER | the weather at a place, as rows for the screen | done |
| `$15` | BSKY | Bluesky: an account's posts as lines, and favorites | done |
| `$16` | TAPE | Family BASIC's data recorder: programs and screens kept as files | done |
| `$18` | TERM | NESterm: a terminal's screen, as characters for the console to draw and writes to its PPU | a telnet or raw TCP terminal: PETSCII or ASCII at 40 columns, in colour; ASCII or ANSI at 80, in one colour |
| `$80`-`$FF` | | experiments and other people's | |

Multi-byte numbers are low byte first, except the CRC.

### SYS `$00`

| `OP` | Name | Request | Reply |
|---|---|---|---|
| `$00` | HELLO | section 4 | section 4 |
| `$01` | STATUS | | `WIFI`, `SIGNAL`, `ADDRESS[4]`, `BATTERY`, `EVENTS` |
| `$02` | ECHO | anything | the same, cut to `REPLY_MAX` |
| `$03` | INFO | which string | its characters, cut to `REPLY_MAX` |
| `$04` | TIME | | `KNOWN`, `SECONDS[4]` since 1970 |
| `$05` | EVENT | | `CODE`, `ARG`: the oldest event waiting, or 0, 0 |
| `$06` | DRIVE | `LEND` | `DRIVE`: how the nesp32's files stand as a USB drive |
| `$07` | SCREEN | `TURN` | `SCREEN`: which way up the nesp32's screen is |

- `WIFI`: 0 none set up, 1 not joined, 2 joining, 3 joined, 4 the last
  join failed.
- `SIGNAL`: dBm, a signed byte; 0 when not joined.
- `BATTERY`: percent, or `$FF` if the nesp32 cannot tell.
- INFO's strings: 0 the firmware's version, 1 the board's name, 2 the
  saved network's name, 3 the application of the last hello.
- DRIVE lends the nesp32's files (the jukebox's music) to a computer on its
  USB port, as a drive. `LEND`: 0 only ask, 1 start, 2 stop. `DRIVE`: 0 this
  board cannot be a drive (a StickC Plus2: its USB port is a serial port and
  nothing else), 1 off, 2 a drive that no computer has taken, 3 a computer
  has it, 4 the computer has ejected it. The nesp32 has no files of its own
  while it is a drive. It stops being one by restarting, when it is told to
  stop or the computer ejects it, and a ROM then hears nothing until it has
  said hello again.
- SCREEN turns the nesp32's own screen. `TURN`: 0 only ask, 1 M5Stack's
  landscape, 2 the same a half turn round. `SCREEN`: 0 this firmware
  cannot turn it, 1 M5Stack's landscape, 2 a half turn round. The nesp32
  keeps the way up over power-off; until a console has chosen one, it is
  the firmware's build's (`CONFIG_NESP_DISPLAY_FLIPPED`). A turn to the way
  up it already is changes nothing, so a request sent again is harmless.
- Events: 1 button A, 2 button B, 3 the power button. Eight are kept; more
  are dropped. A service in use may take a button for itself, and the
  console then hears nothing of it: JUKE takes all three.

### NET `$01`: Wi-Fi

| `OP` | Name | Request | Reply |
|---|---|---|---|
| `$00` | WIFI_STATUS | | `WIFI`, `WHY`, `SIGNAL`, `ADDRESS[4]`, `NAME_LEN`, `NAME` |
| `$01` | SCAN_START | | status only; BUSY if it cannot scan now |
| `$02` | SCAN_STATUS | | `SCAN`, `COUNT` |
| `$03` | SCAN_RESULT | `INDEX` | `INDEX`, `SIGNAL`, `AUTH`, `CHANNEL`, `NAME_LEN`, `NAME` |
| `$04` | SET_NAME | `OFFSET`, bytes | the name's length so far |
| `$05` | SET_PASSWORD | `OFFSET`, bytes | the password's length so far |
| `$06` | JOIN | `NAME_LEN`, `PASSWORD_LEN` | status only |
| `$07` | FORGET | | status only |

- `WHY`, when `WIFI` is 4: 1 the network refused the password, 2 no
  network of that name was found, 3 anything else.
- `SCAN`: 0 none yet, 1 looking, 2 done, 3 failed. A scan keeps up to 20
  networks, strongest first. A result past the end is NOT_FOUND.
- `AUTH`: 0 open, 1 a password, 2 something this firmware cannot join.
- A name is up to 32 bytes and a password up to 63. Both are cut to fit
  `REPLY_MAX` where they are sent back, which the name is and the password
  never is.

**A name and a password go to the nesp32 in pieces.** A password of 63
characters is longer than a request that fits between two frames with its
reply. Each SET carries the offset its bytes go at. Offset 0 begins the
text again; any other must be where the text so far ends, or the reply is
BAD_ARG with the length the nesp32 has. JOIN repeats both lengths, and is
BAD_ARG unless they are what the nesp32 holds, so a piece that never came
is found out before anything is tried. An open network has a password of
no pieces but one empty SET at offset 0.

**JOIN saves the network and starts joining it.** The nesp32 keeps it over
power-off and joins it by itself at every start. How the join goes is
asked for with WIFI_STATUS. The staged name and password are wiped by JOIN
and by any hello.

**The password goes one way only.** No op of any service sends it back
(`tests/test_core.py` asks all of them).

### PEER `$04`: two consoles, one game

Two consoles play one two-player game, each with a nesp32, and the nesp32s
joined over the network. Both consoles run the whole game, and only buttons
cross: a byte for each *tick* of the game, each way. A console takes a tick
only when it holds both players' buttons for it, so the two games see the
same buttons at the same tick and stay the same game. nes-drmario's,
nes-contra's and nes-tetris's netplay ROMs are the console's side, and
[`MULTIPLAYER.md`](MULTIPLAYER.md) has what a tick is and how the games are
kept the same. How long a
console's delay should be is this service's to advise ("The delay",
below), and the games' docs point here for it.

The service is a lobby, in which one nesp32 waits and the other calls it,
and then a relay. It does not know what a button is, and keeps no time.
The two meet either by an address entered (HOST and JOIN) or, across the
Internet with no port forwarded, by a room's code at the rendezvous
(HOST_ROOM and JOIN_ROOM: "Meeting in a room", below).

| `OP` | Name | Request | Reply |
|---|---|---|---|
| `$00` | STATUS | | `STATE`, `ADDRESS[4]`, `DELAY` |
| `$01` | HOST | | the same: wait for the other nesp32 to call |
| `$02` | JOIN | `ADDRESS[4]` | the same: call the nesp32 at that address |
| `$03` | LEAVE | | the same: drop whatever connection there is, or is being made |
| `$04` | LAST | | `STATE`, and in `ADDRESS` the address last joined (zeros if none) |
| `$05` | TICKS | `FIRST`, `WANTED`, `BUTTONS` ... | `NEXT`, `FROM`, `LOST`, `BUTTONS` ... |
| `$06` | HOST_ROOM | | `STATE`, `ADDRESS[4]`, `DELAY`, `CODE[4]`, `WHY`: open a room, and wait in it |
| `$07` | JOIN_ROOM | `CODE[4]` | the same: join the room of that code |
| `$08` | ROOM | | the same, and nothing done |
| `$09` | RATE | `PERIOD` | `PERIOD`: the session's line at that rate, both ways, or `0`: the link's |
| `$0A` | DUMP | `OFFSET[2]`, `BYTES` ... | nothing: the bytes into the console's RAM as the nesp32 keeps it |
| `$0B` | SAVE | `SUM[2]`, `LENGTH[2]` | `SAVE`: this console's save, and how the two stand |
| `$0C` | SAVE_PUT | `OFFSET[2]`, `BYTES` ... | `NEXT[2]`: the host's save, for the other, and how far it has gone |
| `$0D` | SAVE_GET | `OFFSET[2]` | `BYTES` ...: the host's save from there, as much as has come |
| `$0E` | SAVE_DONE | | `SAVE`: the other console has the host's save |
| `$0F` | WIDE | | `1`: this session's short TICKS replies have room for two ticks; `0` with no session |
| short | TICKS again, in five bytes and four | `N` ticks: `FIRST` and `WANTED`, `BUTTONS[1 or 2]` | `N` ticks: `BUTTONS[1]` |

In every reply but LAST's, `ADDRESS` is the nesp32's own IPv4 address.
STATUS and the other first five keep their six bytes; only the three room
ops have the room's.

**RATE** runs a session's line faster than the link's, for a shorter
exchange each tick ([`MULTIPLAYER.md`](MULTIPLAYER.md), "A faster
exchange"). It is asked at the link's rate, once the session has begun:
`PERIOD` is in CPU cycles a bit, from `PEER_RATE_MIN` (10) to the link's
own (21), and anything else is `BAD_ARG`. The reply, at the link's rate,
is the rate the line will be at: the one asked for, or `0` with no session
(or with the link's own asked for), and the line stays the link's. Once
the reply has gone the nesp32's UART changes, both ways, and from the next
request on the console speaks at the new rate. It goes back to the link's
when no good frame has come for `PEER_RATE_QUIET_MS` (500): a console that
was reset, or whose session ended, begins again at the link's rate, and
its hello is heard once that time is up. A new hello puts it back at once
too, as do PEER's other ends. A console that asks for no rate is never at
another, so a netplay ROM built before RATE is not touched by it; a
nesp32 whose firmware has no RATE answers `NO_OP`, and its console stays
at the link's rate.

**DUMP** is for finding out why two games stopped being the same. A
netplay ROM whose digest differs from the other's sends its RAM before it
gives the session up, `PEER_DUMP_BYTES` bytes (2048, `$0000-$07FF`) in pieces:
`OFFSET` (low byte first) is where in it the piece's bytes go, and a piece
that would go past the end is `BAD_ARG`. The one that ends at the end
finishes it, and the nesp32 writes the whole of it to its log: a heading,
a line of `PEER_DUMP_LINE` (64) bytes in hex every `PEER_DUMP_EVERY_MS`
(100), and an end.

With both consoles' logs, the two dumps say which bytes differ. A nesp32
whose firmware has no DUMP answers `NO_OP`, and the console goes on as
before.

**A kept dump.** Most players have no log open when a game desyncs, so the
nesp32 also keeps the last whole dump in its flash (NVS), written once a
dump, not a piece, with the tick, the ROM that sent it (its hello's `APP`
and version) and the firmware's version. It says it again in its log
`NESP_KEPT_FIRST_MS` (1 s) after it starts or a ROM says hello (the
cartridge's menu, a game), and every `NESP_KEPT_AGAIN_MS` (60 s) after,
`NESP_KEPT_TELLINGS` (5) times in all; a new dump begins them again a
minute after its own lines, so the two never come together. A page on Web
Serial that opens the port leaves DTR and RTS alone and does not reset the
nesp32 (`idf.py monitor`'s open does): it hears the kept dump when the
console is next switched on or reset, or when it resets the nesp32 itself,
RTS high for 100 ms with DTR low, as esptool does. Nothing is read from the
serial port: a dump stays kept until the next replaces it.

The lines, the dump's and the kept one's alike but for the heading, each
after the log's own prefix (`I (1234) nesp32: peer: `, perhaps with colour
codes about it):

```
dump of the console's RAM, as it stood at tick 767, whose digests differed: 2048 bytes; app TSBO version 1
dump 0000: 0b1c... (64 bytes: 128 hex digits, lower case, no spaces)
... 32 lines, by the offset in 4 hex digits: 0000, 0040, ... 07c0 ...
dump 07c0: ...
dump end
```

and the kept one's heading:

```
dump of the console's RAM, kept 3, as it stood at tick 767: 2048 bytes; app TSBO version 1; firmware 0.9.2-4-gabc1234
```

Every heading begins `dump of the console's RAM`; `, as it stood at tick
N` is left out where the console did not say. `kept N` is how many dumps
this nesp32 has kept, so a page can tell a new one from one it has seen.
`app` is the ROM's four letters, each that is not printable as `-` (`----`
and `version 0` if no ROM had said hello); `firmware` is `-` if not known,
and has no spaces. A dump is whole from its heading to `dump end` with all
32 lines between.

When a ROM says hello the log also says which it is
(`I (1234) radio: app TSBO version 1`).

| `STATE` | Name | |
|---|---|---|
| 0 | NO_WIFI | not on a network |
| 1 | IDLE | |
| 2 | HOSTING | waiting for the other nesp32 |
| 3 | CONNECTING | calling it |
| 4 | HOST | connected, and this console is player 1 |
| 5 | GUEST | connected, and this console is player 2 |
| 6 | FAILED | the last call was not answered, or the connection was lost |
| 7 | MEETING | finding where this nesp32 can be reached, or asking the rendezvous |

**An order that is already what the nesp32 is doing changes nothing**, so
the console sends one again until it is answered, and acts on a state only
once the order that should lead to it has been. Likewise buttons the nesp32
has already taken are passed over. So every op can be asked again with
nothing done twice, and no reply of PEER's is held for a repeat: the same
request again is a new question.

**The one that was called is player 1.** The one that called keeps the
address, over power-off, for LAST to offer the next time.

**A hello ends a game**, as it ends everything: a console that is reset is
in none, and its nesp32 hangs up.

#### A game's save

A game that keeps a save the two consoles must have alike (Tecmo Super
Bowl's season) has the host's copied to the other, once the two are
connected and before the first tick. Each console sends SAVE, with a sum
of its save and its length, until the two stand otherwise than `WAITING`;
the first SAVE of a connection, before any TICKS, begins it, and a
console that never asks has none, and its ticks are as ever.

| `SAVE` | Name | |
|---|---|---|
| 0 | WAITING | the other's sum has not come |
| 1 | SAME | the two are the same: the session may begin |
| 2 | DIFFERENT | they differ: the host's goes to the other, if its player says yes |
| 3 | DONE | the other console has the host's save |
| 4 | GONE | there is no session, or it was lost |

With `DIFFERENT`, the host's console sends its save with SAVE_PUT, from
the `NEXT` each reply gives (bytes before it are passed over, and bytes
after a gap are not taken), and its nesp32 sends it on as it can; the
other's nesp32 keeps it, `PEER_SAVE_MAX` (8192) bytes at the most. The
other console's player is asked. Yes: it takes the save with SAVE_GET,
each reply as much as the console's replies hold, and none past what has
come, and then sends SAVE_DONE, and both stand `DONE`. No: it hangs up
(LEAVE), and the host's stands `GONE`. Then the ticks cross, tick 0 the
first byte after the save's.

Between the nesp32s the stream carries, ahead of the ticks, each one's
`SUM[2]` and `LENGTH[2]`, and, if the two differ, the host's save one way
and a byte the other, once its console has the save.

#### Meeting in a room

Across the Internet a nesp32 that hosts cannot be called unless its router
forwards it the port, which many players cannot arrange, and none behind a
carrier's shared address can. So the two meet at a rendezvous on the
Internet instead ([`server/rendezvous`](../server/rendezvous/README.md)),
and each opens its own router to the other.

1. HOST_ROOM. The nesp32 opens the socket the game will be played on, at
   port 6502, and finds where it can be reached (`MEETING`): its own
   address on its network, and what two STUN servers see of the socket
   from outside.
2. It asks the rendezvous for a room, and is given its code: four of
   `ABCDEFGHJKLMNPQRSTUVWXYZ23456789`, with no 0 or O and no 1 or I. The
   console shows it, and so does the nesp32's screen (`HOSTING`, with
   `CODE`). Every two seconds it asks whether player 2 has come.
3. Player 2 enters the code: JOIN_ROOM. Its nesp32 finds its own
   addresses the same way, and asks to join. Another game's room, or
   another version's, is refused.
4. Each is told the other's addresses. Both send to all of them at once:
   player 2 calls, and the host sends *punches*, datagrams that carry
   nothing (`KIND` 4, below). A router lets a datagram in only as an
   answer to one sent out from inside, so each one's sending opens the way
   for the other's. The first to arrive is the path, whether across the
   Internet or, for two on one network, the network itself.
5. From there it is a connection like any other: the greetings, and the
   game. The one that opened the room is player 1.

The two are told one session, which the host's nesp32 takes the only call
of. A code is not an address to keep, so LAST is unchanged.

`CODE` is four spaces until there is one. `WHY` is 0 unless `STATE` is
FAILED, when it says why the meeting did:

| `WHY` | Name | |
|---|---|---|
| 0 | NONE | |
| 1 | NO_SERVER | the rendezvous could not be asked, or said nothing that made sense |
| 2 | NO_ROOM | there is no room of that code |
| 3 | MISMATCH | the room is another game's, or another version's |
| 4 | FULL | player 2 is already in the room |
| 5 | UNREACHABLE | the two were introduced, and could not reach each other |
| 6 | GONE | the room was given up while its host waited |

UNREACHABLE is what two routers that each give a socket a new port for
every address it sends to come to, with no forwarded port at either; and
a network that lets no datagrams out at all. HOST and JOIN, with a port
forwarded at the host, are still there for those.

#### A session

```text
request   FIRST, WANTED, BUTTONS[0 to 2]
reply     NEXT,  FROM,   LOST, BUTTONS[0 to 2]
```

Ticks are counted from 0 when the connection is made, and named by their
low 8 bits. Neither side is ever more than a few ticks from what the other
holds, so that is enough.

| Field | Meaning |
|---|---|
| `FIRST` | the request carries this console's buttons for the ticks from `FIRST`, as many as it has bytes after `WANTED`: the oldest the nesp32 has not said it holds |
| `WANTED` | the tick of the other console's buttons that this one needs next. It has all before it |
| `NEXT` | the first of this console's ticks the nesp32 does not hold. The console sends from there next time |
| `FROM` | the reply carries the other console's buttons for the ticks from `FROM`, which is `WANTED`, as many as it has bytes after `LOST` |
| `LOST` | not 0: the other console is gone, and nothing more of its buttons is held. Also the answer when there is no session at all |

A frame carries two ticks where a frame of the game makes one, so either
side catches up after a failed exchange. The nesp32 takes fewer of the
console's than it was sent when it has no room for more, and `NEXT` says
so. What the other console sent before it went is still handed over, and
only then is `LOST` set.

**As a short frame** (section 2) the request's two ticks are named by
their low four bits, in one byte: `FIRST` in its high half and `WANTED` in
its low. That is enough for a console that is never more than a few ticks
from what the nesp32 holds, and the nesp32 takes each for the tick nearest
what it holds: `FIRST` at or before its own count, `WANTED` at or after the
first it has kept. Then come the buttons, one tick's, or two with an `N`
of 2: five bytes, or six.

The reply is four bytes: one tick of the other console's buttons, if its
`N` is 1. Once the console has asked WIDE in a session, the reply to a
plain request (not a report's) is five bytes instead: room for two ticks,
and its `N` (0, 1 or 2) says how many are there, the second byte 0 if not
both. That is for a console that sometimes does not wait for a reply
(R.C. Pro-Am II's race, when its frame runs late) and has to catch up
after; the nesp32 hands over two when it holds two. It names no ticks. That it comes at all says the nesp32 holds
every tick it was sent, and the console counts them as held; if the nesp32
could not take them all it makes no reply. An `N` of 3 is `LOST`. The two
forms may be mixed in one session. nes-contra's ROM, nes-drmario's and
nes-tetris's make their exchange this way.

#### Between the nesp32s

Datagrams, to UDP port 6502 on the nesp32 that hosts (below). They carry
a stream of bytes each way, in order and all of it. Each nesp32 says what
it is in that stream before either calls it a game:

```text
'N', 'E', 'S', 'P', VERSION, APP[4], APP_VERSION
```

`VERSION` being 1, with bit 7 set for a PAL console, and the application
and its version being its console's, from the hello. A PAL console runs a
game at 50 ticks a second and an NTSC one at 60, so the two do not play
each other: the greetings differ. One
that hears anything else within two seconds, or nothing, hangs up: so
something else that finds the port is not taken for a console, and neither
is another game, or another version of this one. A nesp32 that hosts goes
on waiting for the right caller; one that called says FAILED.

Then one byte a tick each way, in order: a byte's place in the stream is
its tick. On one network that needs nothing more. Across the Internet the
two meet in a room ("Meeting in a room", above), or the hosting side
forwards UDP port 6502 to its nesp32 and player 2 enters the host's public
address.

**The datagrams.** A game sends a byte for each of its frames and wants
each there soon. A TCP connection that loses a packet stops until it has
sent it again, a fifth of a second or more with both games standing still,
so the stream goes over datagrams in which nothing waits for anything:
each one repeats every byte the other end has not yet said it has, oldest
first, so the next to arrive makes good whatever was lost before it
(`firmware/components/nesp_services/arq.c`).

```text
'N', 'E', KIND, COUNT, SESSION[4], BASE[2], NEXT[2], CLOCK[4], BACK[4], NOTE[4], BYTES[COUNT]
```

Numbers are low byte first.

| Field | Meaning |
|---|---|
| `KIND` | 0 a call, 1 its answer, 2 neither, 3 goodbye, 4 a punch. Bit 7 says `BACK` is a clock |
| `COUNT` | bytes of the stream carried, 32 at the most |
| `SESSION` | the connection's name, chosen by the one that calls |
| `BASE` | where in the sender's stream the first byte carried is |
| `NEXT` | where in the other's stream the sender has got to: it has all before it |
| `CLOCK` | the sender's clock, in microseconds |
| `BACK` | the other's last `CLOCK`, with the time since it came added on |
| `NOTE` | four bytes of PEER's, the latest only (below) |

A datagram goes at once when there is a new byte, every 8 ms while any
byte is not yet said to have come, and every 50 ms otherwise. Each end
keeps 2048 bytes each way. More than a datagram carries (a save) goes as a
window: each new datagram carries the next 32 bytes not yet sent, the
other end takes them in order and answers at once when one comes past a
gap, and they go again from the oldest the other lacks after three such
answers running, or when all have gone and none has been answered for the
network's time there and back and a half. A game's few bytes are always
within a datagram, and every one of its datagrams carries all of them. The one that
calls sends calls, ten a second for three seconds, until one is answered;
the one that waits answers the first caller and from then on takes only
that session's datagrams, from wherever they come. An end that hears
nothing for three seconds takes the other for gone.

In a room the caller calls each of the host's addresses at once, for eight
seconds, since the host hears of it only when it next asks the
rendezvous; and the host, for as long, sends a punch ten times a second
to each of the caller's, and answers only the session the two were given.
A punch is the header alone, its `SESSION` 0, which names no connection:
an end that gets one passes it over.

`BACK` gives each end how long the network takes, there and back, from
every datagram: its own clock now, less the clock it gets back. PEER uses
the quickest of them for the delay a session begins with.

**The delay.** A press on one console is used some ticks after it was
read, which is the time it has to reach the other console. Each console
keeps that delay for its own buttons and may change it as the game goes,
with nothing agreed: the other console only ever takes the buttons it is
given for each tick. Made a tick longer, a console sends the buttons it
last read once more; made a tick shorter, it lets one read go by.

A network's times are not one time: most are short, and now and again
one is very long. No delay covers those, and a delay made longer for their
sake would be paid in every press of the game. So each nesp32 counts every
measurement of the network's time by the delay that would cover it, and
advises its console the delay that covers 90 in 100 of those since the
console's last report. A press that meets one of the rest waits, and the
game stands still a frame or two for it. The delay each network's time
comes to, from 1 tick to 5 and past them:

![Input delay advised by the network's time there and back](netplay-delay.svg)

The same, with each point's figures under the pointer and a table of
them, is [`netplay-delay.html`](netplay-delay.html), to be opened in a
browser.

The console asks one exchange in 128: a short TICKS frame whose count is 3
carries one tick of buttons and then the console's report in place of a
second, and its reply has a second byte of data, the delay advised.

```text
report   DELAY (3 bits), LATE (3 bits), MARGIN (2 bits)
```

`DELAY` is the delay the console keeps now. The advice does not follow
every report: it is made longer, to what the measurements call for, when
two reports running call for longer, and a tick shorter when eight running
call for shorter. A session's first report is the exception: it has every
measurement since the console's first exchange behind it, a second or so
into the game, and what covers them is advised outright, in place of the
guess the session began with. (Those from before the first exchange are
left out: they are of two nesp32s with nothing to send, a packet every
50 ms, and not of a game's sixty a second.)

On hardware the network has been slower for the first eight to ten
seconds after two nesp32s connect than it is from then on: about three
packets in ten took over 14 ms there and back in that time, on a network
where one in twenty or thirty did after it, in each of three sessions.
Why is not known. So a session that begins at 1 tick is advised 2 by its
first report, and comes back to 1 about half a minute in. A report with fewer than 20 measurements behind it says
nothing, and a report asked again within a second, its reply not heard, is
the same report.

`LATE` and `MARGIN` are what the console saw of the *other's* buttons
since its last report: how many of its NMIs waited for them (7 at the
most), and the fewest ticks of them it ever held when it took one (3 at
the most). The nesp32 passes them on as a `NOTE` (the report's number,
`LATE`, `MARGIN`, `DELAY`), and nothing is made of them yet: a first
version made the delay longer whenever buttons were late, and on a network
with spikes that took it to the longest there is, for a twentieth fewer
frames waited.

Before a session a console has the delay to begin with from its nesp32, as
a sixth byte of the lobby's replies: the ticks the network takes one way,
from `BACK`, with 9 ms added for the consoles and the nesp32s, and 2 if
that is not yet known. It is 0 with no session. The network's time for
this is the quickest measured since the two connected, and not a mean: a
session starts a few packets in, the first of them the call's answer,
which is slow as a rule, and one such packet in a mean began a console of
nes-drmario's at 4 ticks on a network that 1 covers. It is still a guess,
from a packet or two, or 2 from none; the session's first report mends
it (above).

The nesp32's own screen shows the address player 2 has to enter while it
hosts, and in a session which player its console is, with the count of
requests and of those that brought it nothing new: frames in which the game
stood still, or an exchange that failed. Its log has more, every two
seconds of a session (`firmware/deploy.sh watch`): the delay the console
keeps and the one advised; the requests, with those that brought no
buttons at all ("late": the game stood still for want of the other
console's) and those that brought buttons it already held ("again": a reply
the console did not hear); the network's times behind the last advice, by
the delay each would take; and the network's time there and back, the last,
the least and the most, with how many took over 14 ms and over 40 ms. A
firmware built to log at the debug level (`CONFIG_LOG_DEFAULT_LEVEL_DEBUG`)
has a line more: this console's buttons at each change since the last one,
as the tick's low byte and the buttons, after how many changes the session
has had ("pad").

The games make their exchange where the game reads its controllers,
before the game's work, so that buttons leave as soon as they are read and
the other console's are asked for at the last moment they can be used;
with that a delay of 1 tick does on a quick network
([`MULTIPLAYER.md`](MULTIPLAYER.md)). The figures from the simulation and
from hardware are in
[nes-contra's `docs/Netplay.md`](../apps/contra/docs/Netplay.md) and
[nes-drmario's README](../apps/drmario/README.md).

### DIAG `$05`

| `OP` | Name | Request | Reply |
|---|---|---|---|
| `$00` | STATS | | six 16-bit counts: requests, repeats, dropped, noise bytes, the last reply time and the slowest, in microseconds |
| `$01` | PATTERN | `SEED[2]`, `COUNT` | `COUNT` bytes of the pattern |
| `$02` | SINK | `SEED[2]`, bytes | how many of them differ from the pattern, and how many came |

The pattern is nes-throughput's: a 16-bit xorshift (7, 9,
8) from the seed, a byte a step, the same on both sides (`nesp_pattern` in
`nesp_core.c` and in `nes/lib/nesp.inc`). A seed of 0 is BAD_ARG. The
counts stop at 65535.

The reply time is the firmware's own measure, from the last byte of a
request arriving to its reply being handed to the UART.

### RAW `$03`: the line with framing off

A frame costs seven bytes and a wait for its reply, at one rate. A *run* is
the other way to use the wire: a stretch of bytes one way, with nothing
round them, at a rate of its own. Sampled sound is a run to the console of
a byte a sample; a rate trial is a run of the test pattern, either way.

| `OP` | Name | Request | Reply |
|---|---|---|---|
| `$00` | SEND | `PERIOD`, `LEAD`, `SEED[2]`, `COUNT[2]` | status only: a run to the console is agreed |
| `$01` | LISTEN | `PERIOD`, `SEED[2]`, `COUNT[2]` | status only: a run from the console is agreed |
| `$02` | RESULT | | `STATE`, `PERIOD`, `COUNT[2]`, `BAD[2]` |

- `PERIOD`: the run's rate, in CPU cycles a bit, 5 or more. The nesp32's
  UART is set to the nearest baud rate, both ways; a run to the console is
  8N2 and one from it 8N1, as on the link.
- A run of SEND's is `LEAD` bytes of `$FF`, for a receiver that needs some
  to settle on, then `COUNT` bytes of DIAG's pattern from `SEED`. A run of
  LISTEN's is `COUNT` bytes of the pattern from the console.
- `STATE`: 0 no run yet, 1 agreed and not begun, 2 under way, 3 done, 4
  called off before it began. `COUNT` is the bytes sent, or heard; `BAD` is
  how many of those heard were not the pattern's. Both stop at 65535.

**A run is agreed in frames and then goes by the clock**, in milliseconds
from the reply that agreed to it:

| | The nesp32 | The console |
|---|---|---|
| to 100 | goes on listening at the link's rate | if it heard the reply: silent, not even its controller read. If it did not: asks again |
| at 100 | changes its UART's rate | |
| at 150 | | listens for the run, or begins to send it |
| at 175 | sends its first byte, if the run is its own | |
| at the end | puts its UART's rate back | waits 30 ms, then asks for whatever is next |

The console counts its 150 and its 30 in its own cycles, so on a PAL
console they are 161 and 32, and the nesp32's first byte comes at 189 in
place of 175.

**The nesp32 cannot see that the console heard the reply**, and must not
change its rate under one that did not. So it listens first. A console that
missed the reply asks again a frame later, with the same request, and the
100 ms start again; one that asks for anything else has called the run
off. Only silence lets the run begin. For that the reply to SEND and to
LISTEN is never held for a repeat: the same request again is the console
saying it did not hear.

**A run to the console ends when its last byte has left.** How the console
knows the end is the run's own business: a count, for the pattern, or a
byte that says so, for sound. Its receivers have no timeout, so a console
whose nesp32 lost its power partway through a run waits for the rest. A
nesp32 that starts sends twelve zero bytes at the link's rate, long lows
that a receiver at any rate takes for bytes, and that the link at rest
passes over as noise.

**A run from the console ends** when `COUNT` bytes have come, or when 20 ms
pass with none after the first, or after a second with none at all. What
the nesp32's UART hears in the 20 ms after it changes rate is dropped: an
ESP32's leaves a byte of junk in its receiver then, which would put every
byte after it out of place. The run's bytes are 8N1 with nothing between
them, so the nesp32's UART is set for one stop bit while it listens, and
for the two it sends with otherwise: a StickS3's receiver set for two
waits for both. The console waits its 30 ms after its last
byte and asks for the RESULT; a nesp32 still listening for bytes that never
came does not answer until it has given up.

While a run has the line nothing on it is a request, and the nesp32
answers none.

Another service may have something to send as a run, and agrees to it
with a reply of its own in place of SEND's: JUKE's SOUND does, and
TUNER's. The clock and the rules are the same, and the hello must have
asked for RAW. Such a service may also be told of anything the nesp32
hears while it is sending its run, which can only be a console that is
not listening to it: JUKE and TUNER both end the run on that, and pause.
It is how a console that left a sound for a press of its button A says so:
8 bytes of `$FF` at the link's rate, each of which a UART at any run's
rate hears as a byte of some kind. The console then waits for the line to
have been quiet for 30 ms, and says them again every half second or so
until it is.

nes-throughput (`apps/throughput/`) is the ROM that asks
for runs of the pattern: a block of 256 bytes a run, at each rate of a
ladder in turn, and RESULT after every one. Its fast receiver waits for
each start bit, and at a rate that is failing may pass over two bytes for
one, so the runs it asks for are twice as long as the block it checks;
its other receiver goes by the clock, and asks for a `LEAD` of 8.

### KBD `$06`: a Bluetooth keyboard

A keyboard for a ROM that takes text, in place of a keyboard on the
screen or beside it. The nesp32 pairs with one and keeps it over
power-off, and works out what each key is (a US layout): the console
hears characters.

| `OP` | Name | Request | Reply |
|---|---|---|---|
| `$00` | STATE | | `KEYBOARD`, `FOUND`, `NAME_LEN`, `NAME` of the keyboard paired |
| `$01` | KEYS | | `COUNT`, then that many characters, oldest first |
| `$02` | SCAN | | status only; BUSY if it cannot scan now |
| `$03` | FOUND | `INDEX` | `INDEX`, `SIGNAL`, `NAME_LEN`, `NAME` |
| `$04` | PAIR | `INDEX` | status only; FAILED if there is no such keyboard |
| `$05` | FORGET | | status only |
| `$06` | KEYS_ALL | | as KEYS, with the keys KEYS leaves out |

- `KEYBOARD`: 0 this board cannot have one, 1 Bluetooth is starting (or
  off, with one paired), 2 no keyboard is paired, 3 one is paired and not connected (a key pressed
  on it wakes it), 4 connected, 5 scanning, 6 the scan is over, 7 pairing,
  8 the last pairing failed. `FOUND` is how many the scan found, once it
  is over, and 0 otherwise.
- A character is printable ASCII, `$20` to `$7E`, or one of the keys that
  are not: `$08` Backspace, `$09` Tab, `$0A` Enter, `$11` Up, `$12` Down,
  `$13` Left, `$14` Right, `$15` Page Up, `$16` Page Down, `$17` Start
  (Ctrl and Enter), `$18` Select (Ctrl and Escape), `$1B` Escape. A key
  held down comes again after half a second, and 25 times a second from
  then on, as on a computer, but only when every character before it has
  been taken by a KEYS: a ROM that asks for KEYS only when it has done
  with the last reply's has the repeats at its own pace. Enter and Escape
  do not repeat, nor Start and Select. Any other key pressed with the
  Windows or Command key is none.
- KEYS_ALL has, besides, the keys of a Famicom's keyboard that a
  computer's has too, for [Family BASIC](../apps/family-basic): `$01` to
  `$07` F1 to F7, `$0E` F8, `$19` F12, `$0B` Home, `$0C` Shift and Home,
  `$0F` Insert, `$10` Delete; and a key pressed with Ctrl or Alt (Enter and
  Escape with Ctrl alone aside) comes after `$1C` (with Ctrl) or `$1D`
  (with Alt), or both. Delete and Insert repeat, and a key with Ctrl or
  Alt does not. KEYS leaves all of these out, and a key that comes after
  `$1C` or `$1D` with them, so a ROM that asks for KEYS has what it had
  before there were any.
- A KEYS reply has up to 16 characters, fewer if `REPLY_MAX` is smaller;
  more typed come in the next. They are taken off the nesp32 when they
  are sent, and the same request again gets the same reply again, so a
  lost reply loses none of them. What was typed while no ROM had KBD in
  use is dropped.
- A scan keeps up to 8 keyboards, strongest first; it finds those in
  their pairing mode. A keyboard's name is up to 24 bytes. `SIGNAL` is in
  dBm, a signed byte.
- PAIR forgets the keyboard paired before. A keyboard is paired with no
  code to type on it: the nesp32 says it has no screen and no keys.

**Bluetooth is on only while a ROM has KBD in use**, and a keyboard is
paired or one is being looked for. A hello that asks for KBD turns it on,
and one that does not turns it off. With none paired it stays off, and
its memory free, until a SCAN, which answers BUSY while it starts: a ROM
asks again, and has its scan a second or so later. It stays on from then
until KBD is let go of, and from the pairing on there is one paired. It shares the radio
with Wi-Fi. The nesp32 does not turn it off for a hello that asks for
KBD again, so every program on nesp32's cartridge asks for it, whether or
not it takes keys, and so does the cartridge's menu, as `MENU` with KBD
and HTTP (for its update check): the keyboard then stays connected from
one to the next. In a sound
(RAW) the console asks nothing, so the jukebox and NESradio take keys only
outside one. A game for two leaves KBD out.

The badge at the top right of the menu and of every screen of Setup
(`nes/lib/badge.inc`) says how the keyboard stands, from KBD STATE: none with no keyboard paired; grey for one paired and not
connected; flashing blue while it is connecting, for ten seconds of the
nesp32 waiting for it (then grey: a key wakes it); blue while it is
connected; yellow when the last pairing failed, or the nesp32 stopped
answering with a keyboard paired.

**The keyboard as the controller.** Every program on nesp32's cartridge
that asks for KBD takes its keys as controller 1's buttons as well: the
arrows are the D-pad, Enter A, Escape B, Ctrl and Enter Start, and Ctrl
and Escape Select (`nes/lib/nesp.inc`'s `nesp_key_pad`). Where a screen
takes text, a key that is the text's own stays so: Enter in NESpedia's
search searches, Backspace deletes, and letters and digits are typed.

Only a StickS3 has KBD, and only Bluetooth LE keyboards: its chip has no
Bluetooth Classic. A StickC Plus2's firmware has the service, which says
0.

### HTTP `$07`: any address, fetched

A GET of any address the ROM names, and the reply as it came: its
status, its `Content-Type` and `Content-Length`, how long it took, and
the start of its body. It is for a ROM that wants something from the
Internet that no other service lays out for it, and is what
[`samplecode/https`](../samplecode/https) shows.

| `OP` | Name | Request | Reply |
|---|---|---|---|
| `$00` | URL | `AT`, `TEXT` | `STATE` |
| `$01` | GET | `ID` | `STATE`, `ID`, `STATUS[2]`, `LENGTH[4]`, `HELD[2]`, `MS[2]`, `TEXT` |
| `$02` | STATE | | the same |
| `$03` | READ | `OFFSET[2]`, `COUNT` | `STATE`, `OFFSET[2]`, the body's bytes from `OFFSET` |

| `STATE` | Name | Meaning |
|---|---|---|
| `$00` | IDLE | nothing has been asked for since the hello |
| `$01` | NO_WIFI | GET found the nesp32 on no network |
| `$02` | ASKING | the request is out, and the server has not answered |
| `$03` | READING | it has: `STATUS`, `LENGTH` and the type are known, and the body is coming |
| `$04` | DONE | the body has come, or as much of it as is held |
| `$05` | FAILED | no answer, or the connection dropped. `TEXT` says why |

- **URL** sets the address: `TEXT` goes at `AT` in it, and the address
  ends where `TEXT` ends, as TUNER's URL. So one longer than a request,
  up to `HTTP_URL_MAX` (255), goes in pieces, in order, each `AT` the
  length so far. `AT` past the end, an address too long, or a 0 in `TEXT`
  is BAD_ARG, and nothing changes. A hello forgets the address. It may be
  https or http; the server's certificate is checked against Mozilla's
  list of root certificates (`firmware/ca`), and a redirect (301, 302,
  303, 307, 308) is followed, as many as five.
- **GET** fetches the address, unless its `ID` is the last GET's: the
  same GET again only says how it stands, so the ROM sends it until it is
  answered. A GET with no address set is BAD_ARG. A new GET drops the
  fetch under way, and the reply held with it.
- **`STATUS`** is the server's, whatever it is: a 404 is a reply, and its
  body is held as a 200's is. 0 until it has answered.
- **`LENGTH`** is its `Content-Length`, low byte first, or `$FFFFFFFF`
  when it has none (a chunked reply).
- **`HELD`** is how many bytes of the body are held. The nesp32 keeps the
  first `HTTP_KEEP` (2048) and reads no more: a body longer than that is
  DONE with `HELD` 2048 and `LENGTH` its whole length.
- **`MS`** is how long since the GET, or how long it took once it is
  over, in milliseconds, up to 65535.
- **`TEXT`** is the `Content-Type` as the server wrote it, or with FAILED
  why, in capitals (`THE SITE DID NOT ANSWER`, `THE CONNECTION DROPPED`),
  up to `HTTP_TEXT_MAX` (28) characters, and no more than the reply has
  room for.
- **READ** hands over the body that is held: up to `COUNT` bytes from
  `OFFSET`, fewer if the reply has no room for them or fewer are held,
  and none past what is held. The bytes are the body's as they came, in
  whatever encoding it has. READING may hold more by the next READ.

### JUKE `$10`: the jukebox

The jukebox's music, as a stream the console asks for by position.
nes-jukebox's ROM is the console's side, and its `docs/PROTOCOL.md` has
the stream's records and the two files (`.jbs`, a stream of writes to the
console's sound chip; `.pcm`, sampled sound). An `.mp3` file is sampled
sound too, at rate 6, which the nesp32 decodes as it plays; until its first
half second is decoded SOUND's answer is WAIT, though the state is PLAYING.
The nesp32 holds the tracks,
the files of `tracks` in its filing system, in the order of their names,
and the playlist is one stream: each track's names and length as control
records, then its bytes, round its loop twice, then the next track's, and
after the last the first again. The console holds a kilobyte of it in a
ring and plays a frame of it at every vblank.

| `OP` | Name | Request | Reply |
|---|---|---|---|
| `$00` | STREAM | `EPOCH`, `POS`, `ROOM`, `UNDERRUNS` | `STATE`, `EPOCH`, then up to `ROOM` bytes of the stream from `POS` |
| `$01` | BUTTON | `BUTTONS` | `STATE` |
| `$02` | SOUND | `EPOCH`, `RATE` | `STATE`, `ANSWER` |
| `$03` | LIST | `INDEX` | `STATE`, `COUNT`, `CURRENT`, and with the names `INDEX`, `GAME_LEN`, `GAME[GAME_LEN]`, `TRACK` |
| `$04` | CHOOSE | `INDEX` | `STATE` |
| `$05` | SEARCH | `ID`, then the words: 1 to 30 characters | `FIND`, `ID`, and with FAILED 28 characters for the screen |
| `$06` | OPEN | `ID`, `INDEX` of a result | `FIND`, `ID`, and with FAILED 28 characters for the screen |
| `$07` | BACK | | `LIST` |

| `STATE` | Name | Meaning |
|---|---|---|
| `$00` | STOPPED | nothing plays, and the console should hold nothing. As after every hello |
| `$01` | PLAYING | |
| `$02` | PAUSED | held where it is: no bytes come, and the console keeps what it has |
| `$03` | NO_TRACKS | the nesp32 has no music it can read |
| `$40` | DRAIN | a flag, with PLAYING: no more is coming for now, so play what you have, however little. The playlist has ended, or a sound is due |

**STREAM is "I have this much, and room for that much more".** `POS` is
the count of the epoch's bytes the console has taken, less a multiple of
256, and the reply's bytes are the stream's from there, as many as `ROOM`
and the reply's length allow. The nesp32 keeps what it sent until a
request's `POS` has moved past it. So a reply that was lost is sent again
by the next request, which has the same `POS`; a request that was lost
changes nothing; and neither needs handling of its own. No reply to
STREAM is held for a repeat. The stream may be cut anywhere: the console
plays only whole frames.

**An epoch is a stretch of the stream with no jump in it.** Whatever
should be heard at once (another track, play after stop, the music after
a sound) begins a new one: its number is one more, and its positions start
again from 0. A console that sees a reply from another epoch than the one
its ring holds drops what the ring holds and takes the reply's bytes as
the first of the new one. Until it has, its requests still name the old
epoch, and are answered from the start of the new. A console that has
just said hello treats the next reply so whatever its epoch.

The console asks every frame, also with no room: the reply is how it
hears that the music was stopped, paused or changed. `UNDERRUNS` is the
low byte of its count of frames that found the ring empty; the nesp32
keeps the total for its own screen, which also shows how many replies it
had to send again.

A `POS` that claims more than the nesp32 sent means that one of the two
was switched off and on. The nesp32 begins the track again in a new
epoch.

**BUTTON is what the console's controller asked for**: bit 0 the next
track, bit 1 the previous, bit 2 play or pause, bit 3 stop. Stop is
STOPPED, at the track it was at, with nothing more sent: the console's
menu. Next and previous change the track and play it, also from stopped
or paused. Play pauses and
resumes; from stopped, or once the playlist has ended, it plays the
current track from its beginning. The reply is held for a repeat, as any
is, so a console that hears no reply sends the request again unchanged
until it does, and the press is done once. The nesp32's own buttons do the
same: A is play or pause, B the previous track, the power button the next.

**LIST and CHOOSE are the console's menu of the tracks.** LIST says how
many there are, as many as 255 (`COUNT`; any after those are not in the
menu), and the one play would start (`CURRENT`), and with them the names
of track `INDEX`: its game's and its own, as the stream's control records
have them, cut to a line of the screen. The names come from the track's
file, which a reply never reads: the first LIST of a track is answered
without them, and the nesp32 reads them for the next. One past the last
has none. CHOOSE plays track `INDEX` from its beginning, in a new epoch,
from stopped, paused or playing; one past the last does nothing. Its
reply is held for a repeat, as BUTTON's is.

**The menu is one of three lists**, and LIST's `STATE` says which in
bits 4 and 5 (`LIST_BITS`, `$30`), which no other reply's state has:

| `LIST` | Name | The menu's rows |
|---|---|---|
| `$00` | FILES | the nesp32's own tracks, as above. As after every hello |
| `$10` | RESULTS | a search's results, a game a row: `GAME` its name, `TRACK` its year and who made it (`1990 Nintendo`). A name a result before had too is numbered, `Metroid (2)`: Zophar's has some games twice, alike in every column (Metroid's second is the Famicom Disk System's). CHOOSE does nothing here, and nothing plays |
| `$20` | GAME | an opened game's tracks: `GAME` its name, `TRACK` the track's (`Track 3` where it has none), and they play as the files do |

The names of a result or a game's track are held in memory, and LIST
answers with them the first time. `CURRENT` in the results is the game
last opened, and in the others the track play would start. Whatever moves
the menu to another list stops the music, in a new epoch, as STOP does:
the console is in its menu then. The files' track is kept for the menu's
return to them.

**SEARCH and OPEN are each both "do this" and "how is it going"**, as
WIKI's SEARCH is: the console gives each an id, one more than the last,
and sends the same request again every few frames until `FIND` is DONE
or FAILED. The nesp32 begins when the id, the words or the index differ
from the last it had, and otherwise only says how it stands. Neither
reply is held for a repeat.

| `FIND` | Name | Meaning |
|---|---|---|
| `$00` | IDLE | nothing asked |
| `$01` | BUSY | being fetched |
| `$02` | DONE | the menu is the results (SEARCH), or the game's tracks (OPEN) |
| `$03` | FAILED | the 28 characters say why, padded with spaces |

- SEARCH asks Zophar's Domain for its NES games
  (`https://www.zophar.net/music/search?search=<words>&search_consoleid=1`),
  with a User-Agent that names nesp32 and its address. The results are as
  many as 255. They are the menu once a SEARCH is answered DONE, not when
  they come: a console that gave the search up and asks no more keeps its
  menu. None is FAILED, `NOTHING FOUND`, and the menu stays.
- OPEN fetches the game's page, for the link to its NSF's zip and the
  names of its songs, then the zip, and reads the NSF and its `.m3u`. The
  tracks are the playlist's, in its order; or an NSFe's own; or every song
  of the NSF, with the page's names. An NSF that needs a cartridge's sound
  chip is FAILED, `NEEDS VRC6` (or `VRC7`, `FDS`, `MMC5`, `N163`, `5B`), and
  the menu stays on the results. The game opened last, opened again from
  the same results, is not fetched again.
- The other words for the screen: `THE NESP32 HAS NO WI-FI`, `THE SITE
  SAID 503` (or another status), `ZOPHAR'S HAS NO SUCH GAME` (a 404),
  `THE GAME'S PAGE HAS NO NSF`, `THE GAME'S ZIP IS DAMAGED`, `THE GAME'S
  ZIP IS TOO BIG` (over a megabyte), `NOT AN NSF THIS CAN PLAY`, `NO SUCH
  GAME` (an OPEN with no results, or past them), `NOT ENOUGH MEMORY`.
- **A game's track is made as it plays**, from its NSF, by a 6502 on the
  nesp32's other core (nes-jukebox's `PLAN.md`): the stream is what
  nes-jukebox's `tools/nsf2jbs.py` makes of the song, a track of the
  playlist's length and then its fade (150 s and 3 s where it gives none),
  ending early where the song falls silent for two seconds. It has no loop.
  Before its first byte the song is run to its end once, for its length,
  which takes a second or two: until then STREAM brings nothing, and the
  console waits as it does for its prefill.

**BACK is the list before this one**: the game's tracks go back to the
results, the results to the files, and the files stay. The reply is the
list the menu is now, and is held for a repeat, as BUTTON's is, so a
console that sends it again unchanged goes back once.

Nothing found or opened is kept: the game is in the nesp32's memory until
another is opened or a hello lets it go.

The track the buttons count from is the one being sent, which in the last
seconds of a track is already the next: the console plays a few seconds
behind what it has been sent.

**A `.pcm` track is not part of the stream.** Its place there is its names
and length and then a sound record with its rate, after which the stream
gives nothing more (DRAIN). The console plays what it has, comes to the
record, and asks with SOUND in place of STREAM, every frame, until the
answer is not WAIT.

| `ANSWER` | Name | Meaning |
|---|---|---|
| `$00` | WAIT | not now: the music is paused. Ask again |
| `$01` | GO | the samples follow, as a run of RAW's at the sound's rate |
| `$02` | GONE | there is no such sound to play: ask for the stream, which is in another epoch by now |

- `RATE` is the record's: 0 to 6, for 21, 16, 14, 12, 10, 8 and 7 CPU
  cycles a bit, which are 7748 to 23244 samples a second. A console that cannot
  play it says `$FF`, and is told GONE; so is one whose hello did not ask
  for RAW. The nesp32 goes on to the next track.
- `EPOCH` is the console's. A sound asked for from before a jump is GONE,
  whatever is due in the epoch the nesp32 is in now.
- After GO the run is RAW's in every way: asked again within 100 ms, the
  nesp32 says GO again and starts the wait again. A sample is a byte, as
  its file holds it; the run ends with `$FC`, which the console's routines
  take for the last and which leaves its DAC at 0.
- **At `SOUND_TRACKED` (8) CPU cycles a bit and fewer the run begins with
  `SOUND_LEAD` (8) bytes of `$FF`**, before the samples. The console's
  routines there track each byte's start bit from the one before rather
  than hunt for every one: they find the first by a hunt, up to 6 cycles
  out, settle on these, and do not play them. On a real NES the hunt lost
  bytes at 8 cycles a bit where tracking lost none at 8, 7 and 6. TUNER's
  runs do the same. **The samples follow the lead with no rest between**:
  a routine that tracks goes by the clock, and a rest of even a few
  microseconds puts it out of step, so it plays noise until a byte reads
  as the last, and the sound seems not to start. The nesp32 reads a run's
  first bytes before its lead goes to the UART, since that read may open
  the sound's file and take longer than the lead lasts.
- The music after a sound is a new epoch.
- **A console may leave a sound**, and nes-jukebox's does when button A of
  its controller goes down, which is all of the controller it can look at
  then. When the nesp32 has heard 4 bytes from it during the run, it ends
  the run at once, and the music is PAUSED in the same epoch, with the
  sound due again: STREAM says so, and brings nothing. Played again, SOUND
  is answered with GO as before, and the run begins where the file was
  when the first of those bytes was heard, worked out from the clock, since
  the UART holds a tenth of a second and more that was never sent; its
  first 20 ms rise from the DAC's rest, where the console left it. Next and
  previous do what they always do, and the sound is GONE.
- A button on the nesp32 during a sound ends it at once, with the last
  byte, and is then done: A stops (the nesp32's own button does not pause
  a sound, and A again plays it from its start), B and the power button
  change the track. One
  pressed in the 100 ms before a sound begins waits for it to begin,
  since the console may already be deaf.

In nes-jukebox's ROM a STREAM exchange is 11 bytes out and up to 65 back
(56 of the stream), made right after the NMI. On the simulated console it
lands with the nesp32 taking up to 5.5 ms; the 768 bytes the ROM wants
before it plays come in 14 frames.

### WIKI `$11`: NESpedia

An article from Wikipedia, laid out by the nesp32 in lines of exactly 28
characters, which the console asks for by number. The console never holds
the article: it has 2 KB of memory.

| `OP` | Name | Request | Reply |
|---|---|---|---|
| `$00` | SEARCH | `ID`, then the words: 1 to 30 characters | `STATE`, `ID`, `TOTAL[2]`, and with an error 28 characters for the screen |
| `$01` | LINE | `NUMBER[2]` | `STATE`, `NUMBER[2]`, `TOTAL[2]`, `TEXT[28]`; with no such line, bit 7 of `STATE` is set and there is no `TEXT` |

| `STATE` | Name | Meaning |
|---|---|---|
| `$00` | IDLE | no article, and nothing being fetched |
| `$01` | NO_WIFI | the nesp32 is not on a network |
| `$02` | FETCHING | a search is under way |
| `$03` | READY | an article is held; `TOTAL` is its number of lines. With bit 6 (`$43`), more of it is still arriving |
| `$04` | NOT_FOUND | the last search found no article |
| `$05` | ERROR | the last search failed; the reply says how |

**SEARCH is both "search for this" and "how is it going".** The console
gives each search an id, one more than the last, and sends the same request
again every few frames until the search has ended one way or another. The
nesp32 starts fetching when the id or the words differ from the search it
has, and otherwise only answers with its state. So a lost request or a lost
reply needs no handling of its own, and an old article is never taken for
the answer to a new search. Neither op's reply is held for a repeat: the
same request again is a new question.

**An article is offered while it is still arriving.** Once its first 28
lines are laid out, the nesp32 answers READY with bit 6 set, and `TOTAL` is
the lines so far. The console starts reading, and takes the new `TOTAL`
from every reply. Lines already laid out never change.

`TEXT` is tile numbers, ready for the screen: ASCII, padded with spaces. On
a heading line every character has bit 7 set, which a ROM shows as the same
glyph in a second colour. What is not ASCII becomes the nearest thing that
is (accents to their letters, typographic quotes and dashes to plain ones),
and a run of characters with no likeness becomes one `?`.

The article's memory is the service's while it is in use: a quarter of a
megabyte where the board has it, about 9000 lines. An article too long for
it ends with a line that says it was cut. Every article ends with two lines
naming Wikipedia and its licence. A hello drops the article, so a console
that is reset fetches again.

The reply to a search that failed carries a line of words for the screen:
`THE SITE DID NOT ANSWER`, `THE SITE SAID 429`, `THE CONNECTION DROPPED`.
A reply that stops partway is still READY if a screenful of it had come.

In NESpedia, a line's exchange is 9 bytes out and 40 back, made after the
header's split, about 10600 cycles into the frame. On the simulated console
it lands with the nesp32 taking up to 4.25 ms.

### RADAR `$12`: NES Radar

The aircraft within nine nautical miles of an airport, as
[nes-radar](https://github.com/k6lcm/nes-radar)'s scope shows them. The
console names the airport by its four letters. The nesp32 asks
[Wikidata](https://www.wikidata.org) where that is, once, then asks
[adsb.fi](https://adsb.fi) for the aircraft near it every 8 seconds, and
keeps the nearest eight as a scene.

| `OP` | Name | Request | Reply |
|---|---|---|---|
| `$00` | AIRPORT | `ID`, `LETTERS[4]` | `STATE`, `ID` |
| `$01` | SCENE | `ID`, `HAVE` | `STATE`, `ID`, `SERIAL`, `NAMES`, and with a scene that `HAVE` is not the serial of: `FLAGS`, `COUNT`, `MOTION[9]` for each aircraft |
| `$02` | IDENTITY | `ID`, `SLOT` | `STATE`, `ID`, `NAMES`, and with a scene held: `RECORD[25]` |
| `$03` | LAST | | `LETTERS[4]` of the last airport found, or nothing if none is kept |

| `STATE` | Name | Meaning |
|---|---|---|
| `$00` | IDLE | no airport is chosen, or not the one with the request's `ID` |
| `$01` | NO_WIFI | the nesp32 is not on a network, and holds no scene |
| `$02` | NOT_FOUND | no airport has those letters |
| `$03` | WAITING | where the airport is, is known, and nothing has come of its aircraft yet |
| `$04` | READY | a scene is held |
| `$05` | LOOKING | where the airport is, is being asked |
| `$06` | NO_LOOKUP | and could not be: the asking failed. Chosen again, it is asked again |

| `FLAGS` | Name | Meaning |
|---|---|---|
| `$01` | STALE | nothing good has come from adsb.fi for 30 seconds |
| `$02` | TRUNCATED | there were more than eight aircraft |
| `$04` | DOWN | the last fetch failed: the scene is the one before, or empty |
| `$08`, `$10` | | nes-radar's for bad data and a bad place; never set |

**AIRPORT is both "this airport" and "how does it stand".** The console
gives each choice an id, one more than the last, and may send the same
request as often as it likes. The nesp32 chooses the airport when the id
or the letters differ from the one it has, and otherwise only answers. The
letters are capitals; anything else is BAD_ARG. No reply of RADAR's is
held for a repeat: the same request again is a new question.

**Where an airport is, the nesp32 asks.** It has no table of airports. A
choice starts one fetch from Wikidata's query service, for the coordinates
of the item whose ICAO code is those letters, and the state is LOOKING
until it ends: a second or so. An answer with a place in it is the
airport; a whole answer with none is NOT_FOUND; anything else is
NO_LOOKUP, so that a site that is down is not taken for an airport that
does not exist.

**The last airport found is kept, over power-off too**: its letters and
where it is, in the nesp32's flash, written when they are news and not
otherwise. Chosen again, it is not asked after again, by a console that
was reset or a nesp32 that was switched off; so the airport a scope is
most often at needs Wikidata once. LAST is its letters, for a ROM to
begin its editor with. It chooses nothing and starts no fetch.

**A scene is sent only to a console that has not got it.** Every fetch
that ends, well or badly, makes a scene with a new `SERIAL`, which is
never 0: a console with nothing says it has 0. `HAVE` is the serial of the
scene on the console's screen, and a reply to a console that has the
newest stops after `NAMES`, at four bytes. One with a scene is 6 bytes and
9 for each aircraft, 78 at the most, so a ROM that asks for it takes
replies of 127 (a shorter `REPLY_MAX` is BAD_ARG). That exchange is 9
bytes out and 85 back, about 21500 cycles: it fits in a frame, with the
scene whole or not there at all.

**The names change less often than the aircraft move**, so they are apart.
`NAMES` is a serial of their own, which changes only when some slot's
names do, and is never 0. A console that sees one it has not got asks for
the eight slots with IDENTITY, checks that each reply has the same
`NAMES`, and then asks for the scene again and takes it: the names before
the scene they belong to, as nes-radar's server sends them. A slot with no
aircraft has a record of spaces.

`MOTION` and `RECORD` are nes-radar's, byte for byte
(`third_party/nes-radar/nes_radar/PROTOCOL.md`): the slot and what is not
known, x and y on the scope, track, altitude, speed, rate of climb and
distance; and the slot, callsign, type, registration, squawk and category,
in capitals, digits, spaces and hyphens. The aircraft are in the order of
their distance, the nearest in slot 0. An aircraft on the ground, or
slower than 40 knots, or with no position, is left out. `tests/test_radar.py`
holds every byte to what nes-radar's own server makes of the same reply.

**A request about another airport is told so.** SCENE and IDENTITY carry
the airport's id, and the answer to one the nesp32 has not chosen is IDLE:
the console chooses it again. After a nesp32 has been switched off and on
the answer is INACTIVE, as from any service, and the console says hello
first.

**The nesp32 stops fetching for a console that has stopped asking**, 30
seconds after its last request, and starts again with the next. A fetch
is never begun while one is under way. Its reply is read as it arrives
and never held whole: an aircraft of more than 2 KB is passed over.

Wikidata had 55 of 60 airports taken at random from nes-radar's own ten
thousand, the five it lacked being small fields; a table of them all in
the firmware was 123 KB.

### TUNER `$13`: a radio station

A radio station's live MP3 stream, played on the console as JUKE's
sampled sound is: a run of RAW's, a byte a sample, written to `$4011` as
it arrives. The station is NPR's (`https://npr-ice.streamguys1.com/live.mp3`:
MP3, 96 kbps, 32 kHz, two channels) unless URL has set another.

| `OP` | Name | Request | Reply |
|---|---|---|---|
| `$00` | STATE | | `STATE`, and with FAILED the words for why |
| `$01` | PLAY | `MODE`, or nothing | the same |
| `$02` | STOP | | the same |
| `$03` | SOUND | `RATE` | `STATE`, `ANSWER` |
| `$04` | URL | `AT`, `TEXT` | `STATE` |

| `STATE` | Name | Meaning |
|---|---|---|
| `$00` | OFF | nothing is being fetched |
| `$01` | NO_WIFI | PLAY found the nesp32 on no network |
| `$02` | TUNING | the stream is being fetched, and under 2 seconds of it are held |
| `$03` | READY | 2 seconds are: ask for the sound |
| `$04` | FAILED | the stream could not be had, or was lost. Up to 28 characters follow, for the console's screen |
| `$05` | PAUSED | the console left the sound. The stream is fetched still, and PLAY has it READY again |

**The nesp32 does all of the work.** The stream is fetched as any address
is, and never ends. As it arrives, in the fetch's task, it is decoded
([minimp3](https://github.com/lieff/minimp3), in `third_party/`), mixed to
one channel, brought from its own rate to the run's by a windowed sinc
(the one nes-jukebox's `tools/wav2pcm.py` has, worked out once for 64
places between two samples), and each sample made the level whose output
from the console's DAC is nearest, through the DAC's curve. Levels go into
a ring of 256 KB, about eleven seconds, or 22 at the lower rate. The run takes them from there and
sends each as the byte the console's receiver turns into it.

- **PLAY** starts the fetch, unless one is under way, and makes a station
  that is PAUSED READY; **STOP** ends the fetch and empties the ring. Both
  are safe to send again. The nesp32's front button does one or the other,
  and turns a station that is paused off.
- **PLAY's `MODE`** is `$00`, the station alone at its best rate, or `$01`,
  the station with what it is playing, at a rate that leaves the console
  the cycles to draw it. With no `MODE` it is `$00`, as it was before there
  were two. A station that is PAUSED is made READY in the mode it has.
- **URL** sets the address the next PLAY tunes in: `TEXT`, up to 126
  characters, goes at `AT` in it, and the address ends where `TEXT` ends.
  So a longer one, up to `TUNER_URL_MAX` (255), goes in pieces, in order,
  each `AT` the length so far; sent again, a piece is the same address.
  `AT` past the end, an address too long, or a 0 in `TEXT` is BAD_ARG, and
  nothing changes. `AT` 0 with no `TEXT` is NPR's again, as is every hello.
  The address may be http or https, and is followed where it sends the
  fetch on (301, 302, 303, 307, 308, as many as five); its stream must be
  MP3, at any rate, one channel or two. A station that is on plays on:
  PLAY then, with the address not the one tuned in, turns it off and
  tunes the new one in, in the mode PLAY says. The nesp32's screen says
  `RADIO` for any station but NPR's.
- **SOUND** is JUKE's, with no epoch: `RATE` is the mode's, 6 (7 CPU cycles
  a bit, 255682 baud, 23244 samples a second, after JUKE's lead of 8
  bytes) or with what is playing 2 (14
  cycles, 127841 baud, 11622 samples a second), or `$FF` from
  a console that cannot play it. The answer is WAIT while TUNING, GO when
  READY, and GONE otherwise. After GO the run is RAW's in every way.
- **What is playing comes from the stream.** In either mode the station
  is asked for its titles (ICY, `Icy-MetaData: 1`). A stream whose reply
  has `icy-metaint` has a block every that many bytes: a byte that is its
  length in 16s, and that many bytes of text, which is taken out before
  the MP3 decoder sees it. A block's `StreamTitle='...';` that is new and
  not empty is laid out as a page of 9 lines of 28 characters, in
  capitals: `NOW PLAYING`, a blank line, and the artist and the song on up
  to three lines each with a blank line between (split at the first
  ` - `), or a title with no ` - ` on the seven; `...` where either was
  cut; every line centered. Entities and UTF-8 become the nearest ASCII.
  A stream with no
  titles sends no page, and the station plays.
- **What is playing goes in the samples.** The console's DAC takes seven bits
  of a byte. In this mode the eighth is a line of its own, a bit a sample:
  1 at rest, and characters of eight bits, the first bit first, with
  nothing between those sent together. A character begins with a 0, so
  the first 0 after rest is a character's first bit, and one of `$80` up
  is rest again: the console finds its place anew with every page.

  | Character | Meaning |
  |---|---|
  | `$20` to `$5F` | a character of the page, which has 252, a line after a line |
  | `$15` | HOME: a page follows, from its first character |
  | `$1A` | SHOW: the page is whole. The console draws it and shows it, and nothing but rest may be sent for the 0.2 seconds that takes |
  | any other below `$20` | the sound is over, and the console leaves it. `$00` is what the nesp32 sends |

  The latest page goes eight characters into every run, and again whenever
  the station's title changes, at least two seconds after the last. A
  station tuned in starts with none: the last one's title is not sent. The run ends, where the other
  mode's ends with `$FC`, with `$00` when the character under way is done,
  at the DAC's rest, and four samples more: the console takes each bit a
  sample late.
- **The sound rises from the DAC's rest over 20 ms and falls back to it
  over 20 ms** before the byte that ends it, `$FC`, which leaves the DAC
  at 0.
- **Nothing keeps the station's clock and the console's together**, and
  the ring is the slack. When it fills, its oldest second is dropped. When
  it runs dry the nesp32 goes on sending the last level, so the run and
  its clock go on, until a second of the station is held again.
- **The run has no end of its own.** It ends when the nesp32's front
  button is pressed; when the stream ends or is lost, once what was held
  has been played, and the state is then FAILED; and when the nesp32 hears
  4 bytes from the console within 2 seconds, at once and with no ramp, and
  the state is then PAUSED. A console in a sound says nothing, so those are
  one that has left it: for a press of its button A, as with JUKE's sound,
  or because it was reset and is saying hello into a line that is the
  run's. That one says hello again when the run is over, which turns the
  station off.
- **Paused, the station is fetched still.** The ring loses its oldest
  second as it fills, so what PLAY has ready is what was on the air up to
  eleven seconds before (or 22), and a station lost while it is paused is FAILED.
- After the run the console asks for STATE, and is told OFF, PAUSED or
  FAILED.

### WEATHER `$14`: the weather at a place

The weather at a place anywhere in the world, now and for five days, laid
out by the nesp32 as 13 rows of 28 tiles, pictures and all. The console
names the place as it was typed, `PORTLAND, ME` or `DUBLIN, IRELAND`
(PLACE), or by a US zip code (ZIP). The nesp32 asks
[Open-Meteo](https://open-meteo.com)'s geocoding where that is and what
it is called, once, and takes the first place it gives; then asks
Open-Meteo for the weather there, and again every 15 minutes. The console
draws the rows and works nothing out.

| `OP` | Name | Request | Reply |
|---|---|---|---|
| `$00` | ZIP | `ID`, `DIGITS[5]` | as PLACE's |
| `$01` | ROW | `ID`, `NUMBER` | `STATE`, `ID`, `SERIAL`, `NUMBER`, and with a report held `TEXT[28]` |
| `$02` | LAST | | `DIGITS[5]` of the last place found, if it was a zip code; otherwise nothing |
| `$03` | PLACE | `ID`, `TEXT[1-24]` | `STATE`, `ID`, `SERIAL`, and with FAILED up to 28 characters for the screen |
| `$04` | LAST_PLACE | | `TEXT` of the last place found, as it was typed, or nothing if none is kept |

| `STATE` | Name | Meaning |
|---|---|---|
| `$00` | IDLE | no place is chosen, or not the one with the request's `ID` |
| `$01` | NO_WIFI | the nesp32 is not on a network, and holds no report |
| `$02` | LOOKING | where the place is, is being asked |
| `$03` | FETCHING | that is known, and nothing has come of its weather yet |
| `$04` | READY | a report is held |
| `$05` | NOT_FOUND | nothing goes by that name |
| `$06` | FAILED | the asking or the fetching failed; the reply says how |

**PLACE is both "this place" and "how does it stand"**, as RADAR's
AIRPORT is. The console gives each choice an id, one more than the last,
and may send the same request as often as it likes. The nesp32 chooses
the place when the id or the text differ from the one it has, and
otherwise only answers. The text is ASCII, `$20` to `$5F`, as a row's
characters are; the spaces round it are left out, and an empty one, one
longer than 24, or one with any other character is BAD_ARG. It goes to
the geocoding as it is, and the place is the first that comes back: a
city with a comma and its state (`PORTLAND, ME`) or its country's name
(`DUBLIN, IRELAND`) finds the one meant, and a city alone the likeliest.
No reply of WEATHER's is held for a repeat.

**ZIP is PLACE for a US zip code**, for ROMs from before PLACE: its five
digits, `0` to `9` as characters (anything else is BAD_ARG), asked of the
geocoding in the United States alone, since other countries' post codes
have five digits too.

**A place that does not exist is told from a site that is down.** The
geocoding answers one it has nothing for with no results, and that alone
is NOT_FOUND. Any other failure of either site is FAILED, with a line of
words: `THE SITE DID NOT ANSWER`, `THE SITE SAID 503`, `THE SITE MADE NO
SENSE` for an answer that was cut short or had no weather in it. A place
whose lookup failed is asked after again when the console chooses it
again, with a new id.

**The last place found is kept, over power-off too**: what was typed,
where it is, its name for the report and its units, in the nesp32's
flash, written when they are news and not otherwise. One that was not
found is never kept. Chosen again, by the same text, it is not asked
after again; a zip code kept by firmware from before PLACE is kept as a
place of its five digits. LAST_PLACE is its text, for a ROM to begin
with: Weather's form comes up with it in it. LAST is its digits if it was
a zip code, for a ROM from before PLACE. Neither chooses anything or
starts a fetch.

**A report has a `SERIAL`**, which is never 0, and is 0 in a reply with
no report. Every fetch of the weather that ends well makes a report with
a new one. A console draws the rows of one serial, and starts over if a
row comes with another; it asks PLACE now and then, and draws again when
the serial is not the one on its screen. A fetch that fails leaves the
report there was, and is tried again after a minute; with no report
there is none to leave, and the state is FAILED until a fetch ends well.

`TEXT` is tile numbers, ready for the screen. Characters are ASCII, `$20`
to `$5F`: capitals, digits and signs. `$1F` is the sign for degrees. `$60`
to `$7F` are the pictures, four tiles each, where a font would have its
small letters: `$60 + 4 x PICTURE + QUARTER`, the quarters being top
left, top right, bottom left and bottom right. A picture's top two are on
one row and its bottom two on the next, in the same columns.

| `PICTURE` | Name | For |
|---|---|---|
| 0 | SUN | clear, by day |
| 1 | MOON | clear, by night |
| 2 | PARTLY | partly cloudy, by day |
| 3 | CLOUD | cloudy; and partly cloudy by night |
| 4 | FOG | |
| 5 | RAIN | drizzle, rain, showers |
| 6 | SNOW | |
| 7 | STORM | thunderstorms |

The rows, as `firmware/components/nesp_services/weather.c` lays them out:

| Row | |
|---|---|
| 0 | the place: in the United States with its state, `PORTLAND, ME`; elsewhere with its region and its country's two letters, `DUBLIN, LEINSTER, IE`, or where they would not fit or the region is the city again its country's alone, `TOKYO, JP` |
| 2, 3 | the weather now: its picture, and beside it the temperature and a word or two, then today's high and low |
| 4, 5 | the humidity, and the wind |
| 8 | five days' names, today the first |
| 9, 10 | their pictures |
| 11, 12 | their highs, and their lows |

In the United States and its territories (`US`, `PR`, `GU`, `VI`, `AS`,
`MP`) temperatures are in degrees Fahrenheit and the wind in miles an
hour, and everywhere else in degrees Celsius and kilometres an hour: the
report says `F` or `C`, and `MPH` or `KM/H`. The days are the place's own, as Open-Meteo gives them for its time zone, and
their names are worked out from their dates: the nesp32's clock is not
asked. A day's picture is the day's, whatever the hour is now.

**The nesp32 stops fetching for a console that has stopped asking**, 30
seconds after its last request, and starts again with the next. Both
sites' replies are short, and each is held whole before it is read: one
longer than 4 KB is FAILED. (The geocoding's one result for Washington,
D.C. is 2.4 KB, with its zip codes.)

A row's exchange is 9 bytes out and 39 back, so a ROM that asks for one
takes replies of 63 (a shorter `REPLY_MAX` is BAD_ARG).

### BSKY `$15`: Bluesky

A Bluesky account's latest posts, laid out by the nesp32 as 20 lines of
24 characters each, which the console asks for a line at a time; and
a list of favorite accounts to choose them from, which the nesp32 keeps.
The console names an account by its handle. The nesp32 asks Bluesky's
public API (`public.api.bsky.app`, `app.bsky.feed.getAuthorFeed`) for its
25 latest posts, replies to others left out, reposts in. Reading them
needs no account and no password.

| `OP` | Name | Request | Reply |
|---|---|---|---|
| `$00` | FAVORITE | `NUMBER` | `COUNT`, `NUMBER`, and if there is such a favorite its handle |
| `$01` | ADD | a handle | `COUNT`, and the handle's `NUMBER` among the favorites, or `$FF` if there was no room |
| `$02` | REMOVE | `NUMBER` | `COUNT` |
| `$03` | FEED | `ID`, a handle | `STATE`, `ID`, `POSTS`, and with FAILED 24 characters for the screen |
| `$04` | LINE | `POST`, `ROW` | `STATE`, `POST`, `ROW`, `POSTS`, `TEXT[24]`, `USED`; with no such post, bit 7 of `STATE` is set and there is neither `TEXT` nor `USED` |

| `STATE` | Name | Meaning |
|---|---|---|
| `$00` | IDLE | no handle is chosen, or not the one with the request's `ID` |
| `$01` | NO_WIFI | the nesp32 is not on a network |
| `$02` | FETCHING | the posts are being fetched; `POSTS` is how many have come so far, and those can be read |
| `$03` | READY | the fetch has ended; `POSTS` is all there are, which may be none |
| `$04` | NOT_FOUND | Bluesky has no one by that handle |
| `$05` | FAILED | the fetch failed; the reply says how |

**A handle** is up to 27 characters, so that an `@` and it fill a line:
letters, digits, `.` and `-`. The nesp32 takes it as Bluesky has it: an
`@` before it is dropped, capitals are made small, and a name with no dot
in it is given `.bsky.social`, where most accounts are. Anything that
cannot be a handle is BAD_ARG.

**FEED is both "this handle" and "how does it stand"**, as WIKI's SEARCH
is. The console gives each choice an id, one more than the last, and may
send the same request as often as it likes. The nesp32 fetches when the id
or the handle differ from the one it has, and otherwise only answers. So a
console asks again for a newer look at the same account with a new id.
Bluesky answers a handle it has no one by with a 400, and that alone is
NOT_FOUND; any other failure is FAILED, with words: `THE SITE DID NOT
ANSWER`, `THE SITE SAID 503`. A reply that stops partway is READY with the
posts that came whole. Neither FEED's reply nor LINE's is held for a
repeat.

**A post is offered as soon as it is laid out**, the newest first, so the
first can be on the screen while the rest arrive; a post laid out never
changes. A hello drops them, so a console that is reset fetches again.

**The favorites** are up to 10 handles, kept in the nesp32's flash over
power-off, written when they change and not otherwise. A nesp32 that has
kept none begins with four: `levimaaia.com`, `andyreitano.com`,
`adriansdigitalbasement.com` and `jeriellsworth.bsky.social`. ADD puts a
handle at the end, unless it is there already, and its reply says where
it is. REMOVE takes one off by its number, and those after it move up; a
number with no favorite removes nothing. Both are held for a repeat, as
any reply is that does not say otherwise, so a remove sent twice removes
one. FAVORITE's reply is not held: the list may have changed.

`TEXT` is ASCII, `$20` to `$7E`, small letters too, and three signs
besides: `$1C` for replies, `$1D` for reposts and `$1E` for likes, a
heart. A ROM maps them to its own tiles. What is not ASCII becomes the
nearest thing that is, as WIKI's text does; pictures (emoji) are left out,
and a run of other characters with no likeness becomes one `?`.

The lines are ConnectedNES's: Rachel Simone Weil's ROM printed a tweet in
eight lines of 24 characters, the handle, six of text and the date. A
post's text is longer than a tweet was, so it has up to 18 lines, which a
ROM shows a few at a time. `USED` is how many it has, to the last that is
not blank. The lines of a post, as
`firmware/components/nesp_services/bsky.c` lays them out:

| Line | |
|---|---|
| 0 | `@` and the author's handle, cut to the line |
| 1 | when it was posted, then its replies, reposts and likes, each after its sign: `2h  ↩3 ⟲12 ♥140`, kept to the left. A count of a thousand or more is in thousands, `3k` |
| 2 to 19 | the text, wrapped at spaces, after `Reposted by @` and a handle for a repost. A newline ends a line, and newlines in a row leave one blank line. Text that does not fit ends with `...` after the last word that does |

When it was posted is how long ago, `now`, `5m`, `3h` or `2d`, if the
nesp32 knows the time and it was within a week; otherwise its date,
`Oct 18`, in UTC.

A line's exchange is 9 bytes out and 36 back, so a ROM that asks for one
takes replies of 63 (a shorter `REPLY_MAX` is BAD_ARG). A reply from
Bluesky is a few dozen kilobytes, most of it what no console has a use
for; the nesp32 reads it as it comes, and keeps only the 25 posts it lays
out, 12 KB.

### TAPE `$16`: Family BASIC's data recorder

[Family BASIC](../apps/family-basic) saved to tape and loaded from it, on
a data recorder plugged into the Famicom's keyboard. Here what it would
have written to tape is kept as a file on the nesp32, and found again by
its name.

The game writes in pairs of blocks: a header of 128 bytes, then the data
block it describes. The header has the file's `TYPE` at byte 0 (2 a
program, 3 a BG GRAPHIC screen), its name at bytes 1 to 16 (ended with a 0
if it is shorter, and spaces after that), and the data block's length,
low byte first, at bytes `$12` and `$13`; the rest is the game's. A
program is one pair, a screen four, one for each page of it.

| `OP` | Name | Request | Reply |
|---|---|---|---|
| `$00` | PUT | `AT[2]`, then up to 125 bytes | status only: they are in the pair being sent, from `AT` on |
| `$01` | SAVE | `ID`, `PAIR`, `LENGTH[2]` | `STATE`, `ID` |
| `$02` | FIND | `ID`, `TYPE`, `PAIR`, then the 16 bytes of a name, or none | `STATE`, `ID` |
| `$03` | GET | `AT[2]`, `COUNT` | up to `COUNT` bytes of the pair found, from `AT` on: fewer at its end |

| `STATE` | Name | Meaning |
|---|---|---|
| `$00` | IDLE | nothing asked since the hello |
| `$01` | BUSY | under way: ask again |
| `$02` | DONE | |
| `$03` | NOT_FOUND | FIND: no such file, or no such pair in it |
| `$04` | FAILED | the file could not be written or read, or what was sent is not a pair |

- **Saving.** The console PUTs the header at 0 and the data block at 128,
  then asks SAVE, with `LENGTH` the data block's, which must be what the
  header says, up to 4096. `PAIR` 0 is kept as a file in place of any of
  its name and type; each pair after it goes onto that file's end.
- **Finding.** FIND reads the `PAIR`-th pair of the file of that type and
  name into the nesp32's memory, and GET reads it out, the header at 0.
  With no name, it is the first file of the type the nesp32 lists. The
  header GET gives has the type and the name asked for, whatever the file
  had: a file renamed on a computer loads by its new name.
- **SAVE and FIND are each both "do this" and "how is it going"**, by an
  id, as WIKI's SEARCH is: the console sends the same request until it
  has ended, and the nesp32 starts on one only when its id is new. The
  writing and the reading are done once the reply has gone, and the
  nesp32 answers nothing while it writes or reads its flash. One is under
  way at a time: anything else asked meanwhile is BUSY, and PUT too.
- A PUT after a FIND loses what it found, as the two share the nesp32's
  memory for a pair, 4224 bytes.

The files are in `basic` on the nesp32's drive, named for the name in the
header and the type: `HELLO.fbp` for a program, `HELLO.fbg` for a
screen, and `.tNNN` for any other type. A character a filing system may
not take, or would take for another (a small letter, a kana, a sign such
as `/`), is `%` and its two hex digits, as is a space at the start; a
name of nothing is `%20`. A board that keeps no files answers FAILED.

### TERM `$18`: NESterm's screen

The screen of [NESterm](../apps/nesterm), a terminal for bulletin boards:
40 by 25 characters of 6 by 8 pixels (or 80 by 25 of 3 by 8, in the wide
font) in the console's CHR RAM, on an MMC5
with 32 KB of it, in the MMC5's extended attributes' mode (each place of
the nametable has its page of tiles and its palette in ExRAM). The nesp32
has the terminal, and a copy of what the console's screen shows; the
console asks for what to draw and write, draws characters from its own
font, and makes the writes in its vblank. How the screen is laid out is in
`term.c` and the app's `PLAN.md`.

| `OP` | Name | Request | Reply |
|---|---|---|---|
| `$00` | WRITES | `APPLIED`, `ROOM`, `WORK`, and `PAD` if the console sends it | `BATCH`, then the batch's runs |

- **A batch is what comes next**, as much as `ROOM` bytes hold (14 to
  `TERM_ROOM_MAX`, 64) and the console's vblank takes (`WORK`, below).
  `APPLIED` is the number of the last batch the console took. The reply's
  `BATCH` is the next one's, `APPLIED` + 1, and its runs follow; or
  `BATCH` is `APPLIED` and nothing follows, when there is nothing new.
- **`WORK` is how much of its vblank a batch may take, in tiles drawn**,
  1 or more: a group counts 1 for its names and 1 for each tile it draws;
  a copy, across or down, 1 for every `TERM_WORK_COPY` (10) bytes or part
  of them; a fill 1 for every `TERM_WORK_FILL` (16); a step
  `TERM_WORK_STEP` (4); the scroll, the cursor, the font, the sprites and
  ExRAM's palettes nothing. NESterm asks for 8.
- **`PAD` is controller 1's buttons**, as read (A in bit 7, then B,
  Select, Start, up, down, left, right), for NESterm's settings screen:
  Select opens and closes it, and the rest move in it. A request without
  it is one from a console that sends none.
- **A batch that did not reach the console is sent again**: a WRITES with
  the `APPLIED` before it gets it again. If that WRITES asks for less room
  or less work than the batch had, the nesp32 takes the batch back and
  makes another of that number to fit, so that a batch too long for the
  console's frame cannot hold it up for good.
- **Any other `APPLIED`** is a console the nesp32 did not leave where it
  is, and is FAILED. The console says hello again, clears its PPU, and
  starts from batch 0. A hello that asks for TERM starts the console's
  copy afresh: the nesp32 takes the console to be blank (its tiles and
  names all 0, each place in palette 0), and sends the screen's fixed part
  again (the palette, the cursor's tile).
- **Each ring row's page of tiles is fixed**: its row over
  `TERM_PAGE_ROWS` (4), 0 to 7. The console writes the pages into ExRAM
  as it starts, and draws a row's tiles into its page through the MMC5's
  1 KB banks at `$0000`. The sprites' tiles are `TERM_SPRITE_PAGE`'s (7,
  which ring rows 28 and 29 share), at `$1000`.
- **A run** begins with a byte saying what it is:

| First byte | Run |
|---|---|
| `$00`-`$3F` | the high byte of a PPU address; then its low byte, `COUNT`, and `COUNT` bytes, to one address after another |
| `$40`-`$7F` | the same, down a nametable's column: each address 32 after the last |
| `$80`-`$BF` | the same address; then the low byte, `COUNT`, and one byte, written `COUNT` times |
| `$C0` | the scroll: the row of the nametable's ring at the top of the screen, 0 to 29 |
| `$C1` | the cursor sprite: its X and Y, as OAM has them; Y `$FF` for none |
| `$C2` | groups: the ring's row; or that, with `TERM_SECOND` (`$80`) and `TERM_TILES_ONLY` (`$40`), for sprites' tiles, in the sprites' page and without names; the first group, 0 to 9; `COUNT`; then `TERM_GROUP_BYTES` (10) for each group: 4 codes, then for each of its 3 tiles its number and how it is drawn |
| `$C3` | the font: the groups after it are drawn from it, `TERM_FONT_UPPER` (PETSCII's upper case and graphics), `_LOWER` (its lower and upper case), `_ASCII`, or `_WIDE` (CP437 in 3 by 8, for 80 columns: its groups are 8 characters, below). The console starts with `_UPPER` |
| `$C4` | a step: the row of the ring at the top of the screen, one on from where it was. The console clears the names of the row leaving the top |
| `$C6` | a colour sprite: its slot, `TERM_SPRITE_FIRST` (1) to 63, and its 4 OAM bytes (Y, tile, attributes, X). The console takes it into its sprites as it draws the batch, so that the vblank that makes the batch's writes shows it. A step (`$C4`) moves every colour sprite up 8 pixels, and hides those it takes above the text (Y under `8 * TERM_TOP + 7`) |
| `$C7` | every colour sprite hidden (a clear) |
| `$C8` | places' palettes: the ring's row; its first column, 0 to 29; `COUNT`; and `COUNT` bytes of ExRAM, each the row's page and the place's palette in bits 6 and 7. ExRAM takes no writes in the vblank, so the console keeps them and writes them in the next frame's top border's lines, after the vblank that makes the batch's other writes, before the text is drawn: they show with the batch's tiles |

  `COUNT` is 1 to 255, and for groups 1 to 10. A group is four
  characters of a row, which share three tiles. Each tile is a picture
  of its own in both planes: its two characters' pixels, each in plane
  0, plane 1, both or neither (`TERM_HOW_LEFT_0`, `_LEFT_1`, `_RIGHT_0`,
  `_RIGHT_1`: its colour's index, 1 to 3, in its place's palette). The
  console draws, from its font, the tiles with `TERM_HOW_DRAW` into their
  numbers in the row's page (the sprites' page, for `TERM_SECOND`), and
  writes the group's three names unless the run is `TERM_TILES_ONLY`. A
  tile without `TERM_HOW_DRAW` is one the page has already, and is only
  named. A code is a character of the font the last `$C3` named, with
  `TERM_REVERSED` (bit 7) for the character reversed.

  At `TERM_FONT_WIDE` a group is `TERM_GROUP_WIDE_BYTES` (15): 8 codes, all
  256 of them CP437's characters, then a byte with bit n set if code n is
  reversed, then the 3 tiles' numbers and hows. Each character is 3
  pixels wide: tile 0 has the first two and two pixels of the third, tile
  1 its last, the fourth, the fifth and one pixel of the sixth, tile 2
  the rest. A wide tile is in one colour: its how's `TERM_HOW_LEFT_0` and
  `_LEFT_1` are its planes, and `_RIGHT_*` are not used. There are no
  sprites' tiles at the wide font. The tiles are the
  nesp32's to hand out, 1 to `$FE` of each page: 0 is the blank, and the
  sprites' page's `$FF` the cursor's.
- **Colour sprites** show the colours a tile's place's palette lacks: a
  sprite over the tile, its tile (the sprites' page's, drawn by a group
  run of only that tile, `TERM_TILES_ONLY`) holding the tile's pixels in
  those colours at their places in a sprite palette. The cursor keeps
  slot 0; at most `TERM_SPRITES_A_ROW` (7) colour sprites are on a row of
  text, so that a line has no more than a PPU's 8. The sprite palettes
  are the nesp32's to write (`$3F11` on), but for the first's colour 3,
  the cursor's white.
- **The console draws a batch in the frame after it comes**, at the top
  of the frame, and makes it in the vblank after that, all in one
  vblank; its ExRAM bytes in the frame after that vblank, in the top
  border's lines. With `WORK` 8, drawing took at most 4514 cycles, the
  NMI's writes 1392 (the sprites' DMA before them), and the whole NMI at
  most 2174 cycles of the vblank's 2273, on the simulated console (not
  yet measured in Mesen or on hardware).
- **The console never skips ahead.** The batches bring its screen to the
  terminal's a line at a time, its lines top to bottom and the scroll one
  row on only once they are drawn. The nesp32 keeps the screen's worth of
  lines before its terminal's for it, and text that comes faster waits
  on the nesp32 (`nesp_term_feed` takes what there is room for) until
  the console is no more than those behind.

The screens are the nesp32's: first its settings screen, where a host is
typed and called (telnet or raw TCP), and the terminal once connected.
With no connection, what is typed on the Bluetooth keyboard comes to the
screen. (A demo text, typed into the terminal at a set rate, is the
tests' alone (the host library's `host_term_demo`), not on the settings screen.)

## 6. Timing

Measured on the simulated console and line (`tests/test_link.py`,
`tests/test_link_timing.py`); a frame is 29780.5 CPU cycles.

- **The nesp32 answers no sooner than 50 microseconds** after a request's
  last byte. The console is still on its way from sending to listening: a
  reply that began under 20 microseconds after the stop bit was missed
  every time, and one at 20 or more never.
- **How late it may answer depends on the exchange.** A byte to the nesp32
  is 210 cycles and a byte back 231, and the whole exchange has to end
  before the next vblank. The setup ROM's longest, 10 bytes out and 55
  back, was good with the nesp32 taking up to 5.75 ms and lost its longer
  replies from 6 ms.
- An exchange cut off by the vblank, or answered a whole frame late, is
  never taken for the answer to the next request: its sequence number is
  the old one.
- The console's samples fall within a quarter of a bit of mid-bit at every
  phase, and the nesp32's clock may be 3% out either way. With the receiver
  that counts its own timeout (below) those are a third of a bit, for a
  frame's first byte, and a fifth for the rest, and 2%.

## 7. The console's library

`nes/lib/nesp.inc`, with `link.inc` written for the rate by
`nes/lib/gen_link.py`. A ROM sets the longest reply it takes
(`NESP_RX_MASK`: `$1F`, `$3F` or `$7F`) and the longest request it sends,
puts a request's payload in `nesp_request`, and calls `nesp_call` with the
service, the op and the length. It comes back with carry clear and the
status, and the payload in `nesp_reply`, or with carry set.

There are two receivers, for the two places an exchange can be made:

| | Default | `--timeout` |
|---|---|---|
| Where the exchange is made | in the main loop, between two NMIs | inside the NMI |
| What ends a wait | the NMI: its handler ends with `nesp_nmi_hook`, which returns to the exchange's caller with carry set | a count: `NESP_TIMEOUT` passes of 4.15 ms |
| Start-bit hunt | 9 cycles a look | for a frame's first byte, four looks to a count: 6 cycles apart, and 11 across the count. For each byte after it, six looks 6 cycles apart, where it is due |
| From | nes-jukebox and nes-wiki | nes-drmario, nes-contra and nes-tetris |

The counting receiver is made for a console that is playing samples.
Each byte a sample fetches stops the CPU for up to four cycles, which a
routine that counts cycles cannot see: every sample after it in that byte
comes late. So where the bytes of a frame follow one another, as a UART
sends them, it looks for each next start bit with six looks 6 cycles
apart at the place it is due, and finds it to within 3 cycles. Only a
frame's first byte, and one that comes after a gap, is found by the loop
that counts, whose looks are 6 cycles apart but for one in four, which
comes 11 after the last, across the count. On the simulated console it
reads every byte with four cycles stolen at each fetch, and with six all
but one first byte in thirty. The receiver before it, which hunted for
every byte 13 cycles a look, had none to spare beyond four: on a real NES
nes-contra's music had one reply in twelve misheard, and with this one
none in 4400.

Samples are aimed at the middle of the bit. Aimed a cycle and a half
before it (`gen_link.py --early=1.5`), since a stolen cycle can only make
one late, the simulated console reads everything with six stolen; a real
NES still misheard one reply in forty that way, with a first byte hunted
for 11 cycles a look. A real line's edges are not square.

A ROM whose every exchange is made inside its NMI defines `NESP_NMI_ONLY`,
and has no `nesp_nmi_hook` and nothing kept for one. One in two banks has a
copy of the library in each, at the same places in memory, and the bank
that never says hello defines `NESP_NO_HELLO`. With `--pack` the two serial
routines share a page, for a ROM with one to spare and no more.
nes-drmario's netplay ROM was all three, until its session's code went to
its menu's bank, where the one copy of the library now is.

The library keeps a dozen bytes of zero page and its two buffers in the
`ZEROPAGE` and `BSS` segments. A game with no run of zero page to spare
defines `NESP_OWN_MEMORY` and names each of those bytes itself, wherever it
has one free: only the four the serial routines count cycles by, and
`nesp_ptr`, have to be zero page, and the file says so if they are not.
nes-contra's netplay ROM does this.

A reply's length is not known until its fifth byte. The receiver works out
where the frame ends as that byte arrives, cut to `NESP_RX_MASK`, so that
no reply, however damaged, is stored past the buffer.

A ROM that defines `NESP_SHORT_FRAMES` has `nesp_short` besides: a short
request (section 2) with its count in A, its data at `nesp_tx + 1`, and in
Y how many bytes of data its reply is to have. It comes back with carry
clear, the reply's count in A and its data at `nesp_rx + 3`. It receives
through `nesp_rx_bytes`, the same receiver told where in the buffer to
begin and end, and works its CRCs out from the table.

## 8. Adding to it

- A new application takes a service number, lists its ops in
  `proto/nesp.toml`, and adds a C module with the interface in
  `nesp_core.h`: an id, `activate`, `deactivate` and a `handle` that never
  waits. Nothing in the frame changes. What takes time or goes by the
  clock is done in the service's `tick`, which is called once a reply has
  gone and every few milliseconds besides (JUKE reads its files there, and
  RAW runs its runs); a service that wants the nesp32's buttons takes them
  with `event`.
- A new op on a service is a new number. An op is never given a new
  meaning.
- A reply may grow at its end. A ROM reads the bytes it knows and passes
  over the rest.
- Anything that breaks those rules is a new `PROTOCOL`, which a hello
  finds out.
