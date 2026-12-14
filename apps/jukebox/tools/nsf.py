"""An NSF: a game's music as the game has it, its own sound driver, run on
py65, frame by frame.

    import nsf
    song = nsf.parse(data)
    frames = song.frames(0, 600)        # song 1, ten seconds: [[(register, value)]]

An NSF is the 6502 code and data of a game's music for $8000-$FFFF, with
two addresses: INIT, which sets a song up, and PLAY, which a player of NSFs
calls every frame. What the driver writes to $4000-$4017 in a frame is what
a rip holds for that frame; nsf2jbs makes a .jbs of it, as vgm2jbs does of a
rip.

This is the account of what nesp32's nsf.c does, and the tests hold the two
to the same writes and the same bytes. The 6502 is py65's, which is not the
one in nsf.c, so the two check each other. As there:

- It is an NES's 6502: no decimal mode, whatever the D flag says.
- It runs the 151 documented instructions and the undocumented ones that do
  nothing (NOPs of one, two and three bytes). Any other ends the call, and
  the song cannot be played.
- The memory is an NSF player's: 2 KB of RAM at $0000, mirrored to $1FFF,
  8 KB at $6000-$7FFF, and the file at $8000-$FFFF, as it is or in 4 KB
  banks chosen at $5FF8-$5FFF. Everything else reads as 0, and takes writes
  for nothing but $4000-$4017, whose writes are kept.
- A call is a JSR from nowhere: the return address on the stack is $FFFF,
  so the RTS that ends it comes to $0000, and the call is over there.
- Frame 0 is INIT's, and PLAY n's is frame n, or, for an NSF whose PLAY is
  not near a console's frame in rate, the frame its time falls in.
"""

from dataclasses import dataclass, field

from py65.devices.mpu6502 import MPU

import m3u

HEADER = 0x80
MAGIC = b"NESM\x1a"
REGISTERS = 0x18
BANKS = 0x5FF8
RETURN = 0x0000

WRITES = 256                    # a call's writes to the sound chip, at most
FRAME_WRITES = 512              # and a frame's
INIT_STEPS = 1_000_000          # instructions INIT may take
PLAY_STEPS = 30_000             # and PLAY: some frames' worth
FRAME_US = 16639                # an NTSC console's frame, in microseconds
SPEED_NEAR = FRAME_US // 100    # a PLAY this near a frame's rate is one a frame

CARRY, DECIMAL, BREAK, UNUSED, INTERRUPT = 0x01, 0x08, 0x10, 0x20, 0x04

CHIPS = ((0x01, "VRC6"), (0x02, "VRC7"), (0x04, "FDS"), (0x08, "MMC5"), (0x10, "N163"),
         (0x20, "5B"))

# Why an NSF cannot be played, as nsf.c's NESP_NSF_* say it.
NOT_NSF, CHIPS_NEEDED, LOAD, SONG, SLOW, OPCODE, MANY = (
    "not_nsf", "chips", "load", "song", "slow", "opcode", "many")

OFFICIAL = frozenset(op for op in range(256) if MPU.instruct[op] is not MPU.inst_not_implemented)
# The undocumented instructions that do nothing, and their lengths.
NOPS = {**{op: 1 for op in (0x1A, 0x3A, 0x5A, 0x7A, 0xDA, 0xFA)},
        **{op: 2 for op in (0x80, 0x82, 0x89, 0xC2, 0xE2, 0x04, 0x44, 0x64,
                            0x14, 0x34, 0x54, 0x74, 0xD4, 0xF4)},
        **{op: 3 for op in (0x0C, 0x1C, 0x3C, 0x5C, 0x7C, 0xDC, 0xFC)}}


class NsfError(ValueError):
    """An NSF that cannot be played; `why` is one of the names above."""

    def __init__(self, why, text):
        super().__init__(text)
        self.why = why


def chip_names(chips):
    return [name for bit, name in CHIPS if chips & bit]


class _Memory:
    """The 6502's memory, as an NSF player has it (py65 indexes it)."""

    def __init__(self, song):
        self.song = song
        self.ram = bytearray(0x800)
        self.wram = bytearray(0x2000)
        self.banks = list(song.banks)
        self.writes = []

    def rom(self, addr):
        song = self.song
        if song.banked:
            at = self.banks[(addr - 0x8000) >> 12] * 0x1000 + (addr & 0xFFF)
            at -= song.load & 0xFFF
            if at < 0:
                return 0
        else:
            if addr < song.load:
                return 0
            at = addr - song.load
        return song.data[at] if at < len(song.data) else 0

    def __getitem__(self, addr):
        if addr < 0x2000:
            return self.ram[addr & 0x7FF]
        if addr >= 0x8000:
            return self.rom(addr)
        if addr >= 0x6000:
            return self.wram[addr - 0x6000]
        return 0

    def __setitem__(self, addr, value):
        value &= 0xFF
        if addr < 0x2000:
            self.ram[addr & 0x7FF] = value
        elif 0x6000 <= addr < 0x8000:
            self.wram[addr - 0x6000] = value
        elif 0x4000 <= addr < 0x4000 + REGISTERS:
            if len(self.writes) == WRITES:
                raise NsfError(MANY, "a call wrote the sound chip more than %d times" % WRITES)
            self.writes.append((addr - 0x4000, value))
        elif BANKS <= addr < BANKS + 8:
            self.banks[addr - BANKS] = value


class _Cpu(MPU):
    """py65's 6502 without its decimal mode, which an NES's has not."""

    def opADC(self, x):
        decimal = self.p & DECIMAL
        self.p &= ~DECIMAL
        try:
            super().opADC(x)
        finally:
            self.p |= decimal

    def opSBC(self, x):
        decimal = self.p & DECIMAL
        self.p &= ~DECIMAL
        try:
            super().opSBC(x)
        finally:
            self.p |= decimal


@dataclass
class Nsf:
    songs: int
    first: int                  # the song a player begins with (0 is the first)
    load: int
    init: int
    play: int
    name: str
    artist: str
    copyright: str
    speed: int                  # PLAY's period, in microseconds
    banks: tuple
    chips: int
    data: bytes = field(repr=False)
    tracks: list = field(default_factory=list)  # an NSFe's own, as m3u.Track

    @property
    def banked(self):
        return any(self.banks)

    def frame_of_play(self, n):
        """The frame PLAY n falls in (INIT's is frame 0)."""
        if self.speed == 0 or abs(self.speed - FRAME_US) <= SPEED_NEAR:
            return n
        return (n * self.speed + FRAME_US // 2) // FRAME_US

    def frames(self, song, count):
        """The writes of each of `count` frames of a song (0 is the first),
        as [(register, value)], register 0 for $4000."""
        made = []
        iterator = self.iter_frames(song)
        if count == 0:
            next(iterator, None)            # INIT runs, and may fail, all the same
        for _, writes in zip(range(count), iterator):
            made.append(writes)
        return made

    def iter_frames(self, song):
        """A song's frames' writes, one after another, for ever. INIT runs
        on the first next()."""
        if not 0 <= song < self.songs:
            raise NsfError(SONG, "song %d of %d" % (song + 1, self.songs))
        memory = _Memory(self)
        cpu = _Cpu(memory=memory)
        cpu.a, cpu.x, cpu.y = song, 0, 0
        cpu.p = INTERRUPT | UNUSED
        writes = list(self._call(cpu, memory, self.init, INIT_STEPS))
        n = 1
        upcoming = self.frame_of_play(n)
        frame = 0
        while True:
            while upcoming == frame:
                writes.extend(self._call(cpu, memory, self.play, PLAY_STEPS))
                n += 1
                upcoming = self.frame_of_play(n)
            if len(writes) > FRAME_WRITES:
                raise NsfError(MANY, "frame %d wrote the sound chip %d times"
                               % (frame, len(writes)))
            yield writes
            writes = []
            frame += 1

    @staticmethod
    def _call(cpu, memory, routine, steps):
        memory.writes = []
        cpu.sp = 0xFF
        for byte in ((RETURN - 1) >> 8 & 0xFF, (RETURN - 1) & 0xFF):
            memory[0x100 | cpu.sp] = byte
            cpu.sp = (cpu.sp - 1) & 0xFF
        cpu.pc = routine
        for _ in range(steps):
            if cpu.pc == RETURN:
                return memory.writes
            op = memory[cpu.pc]
            if op in NOPS:
                cpu.pc = (cpu.pc + NOPS[op]) & 0xFFFF
            elif op in OFFICIAL:
                cpu.step()
            else:
                raise NsfError(OPCODE, "instruction $%02X at $%04X" % (op, cpu.pc))
        if cpu.pc == RETURN:
            return memory.writes
        raise NsfError(SLOW, "the call to $%04X did not return in %d instructions"
                       % (routine, steps))


def _text(raw):
    return raw.split(b"\x00", 1)[0].decode("latin-1")


NSFE_MAGIC = b"NSFE"
NSFE_TIME_NONE = 0xFFFFFFFF       # -1: no time for the track


def _parse_nsfe(data):
    """An NSFe: an NSF's program and header in chunks, with its tracks'
    names, lengths, fades and order in chunks of their own."""
    chunks = {}
    at = 4
    while True:
        if at + 8 > len(data):
            raise NsfError(NOT_NSF, "an NSFe with no end")
        length = int.from_bytes(data[at:at + 4], "little")
        name = bytes(data[at + 4:at + 8])
        at += 8
        if name == b"NEND":
            break
        if at + length > len(data):
            raise NsfError(NOT_NSF, "an NSFe cut short")
        if name in (b"INFO", b"DATA", b"BANK", b"RATE"):
            chunks.setdefault(name, bytes(data[at:at + length]))
        elif name in (b"tlbl", b"time", b"fade", b"plst", b"auth"):
            chunks.setdefault(name, bytes(data[at:at + length]))
        elif 0x41 <= name[0] <= 0x5A:   # a chunk a player must understand
            raise NsfError(NOT_NSF, "an NSFe with a chunk %r" % name)
        at += length
    info = chunks.get(b"INFO")
    body = chunks.get(b"DATA")
    if info is None or len(info) < 8 or not body:
        raise NsfError(NOT_NSF, "an NSFe with no INFO or DATA")
    songs = info[8] if len(info) > 8 else 1
    first = info[9] if len(info) > 9 else 0
    if songs == 0:
        raise NsfError(NOT_NSF, "an NSFe with no songs")
    banks = (chunks.get(b"BANK", b"") + bytes(8))[:8]
    rate = chunks.get(b"RATE", b"")
    auth = chunks.get(b"auth", b"").split(b"\x00")
    labels = chunks.get(b"tlbl", b"").split(b"\x00")
    times = chunks.get(b"time", b"")
    fades = chunks.get(b"fade", b"")

    def ms(raw, index):
        if 4 * index + 4 > len(raw):
            return None
        value = int.from_bytes(raw[4 * index:4 * index + 4], "little")
        return None if value & 0x80000000 else value

    order = list(chunks[b"plst"]) if b"plst" in chunks else list(range(songs))
    tracks = [m3u.Track(song=song,
                        title=(labels[song] if song < len(labels) else b"")
                        [:m3u.TITLE_MAX].decode("latin-1"),
                        length_ms=ms(times, song), fade_ms=ms(fades, song))
              for song in order if song < songs]
    word = lambda raw, at: raw[at] | raw[at + 1] << 8  # noqa: E731
    song = Nsf(
        songs=songs,
        first=first if first < songs else 0,
        load=word(info, 0),
        init=word(info, 2),
        play=word(info, 4),
        name=(auth[0] if auth else b"")[:32].decode("latin-1"),
        artist=(auth[1] if len(auth) > 1 else b"")[:32].decode("latin-1"),
        copyright=(auth[2] if len(auth) > 2 else b"")[:32].decode("latin-1"),
        speed=word(rate, 0) if len(rate) >= 2 else 0,
        banks=tuple(banks),
        chips=info[7],
        data=body,
        tracks=tracks,
    )
    return song


def _check(song):
    if song.chips:
        raise NsfError(CHIPS_NEEDED, "needs " + ", ".join(chip_names(song.chips)))
    if song.load < 0x8000:
        raise NsfError(LOAD, "loads at $%04X" % song.load)
    return song


def parse(data):
    """An Nsf of a file's bytes, an NSF's or an NSFe's. NsfError if it is
    not one that can be played."""
    if data[:4] == NSFE_MAGIC:
        return _check(_parse_nsfe(data))
    if len(data) <= HEADER or data[:5] != MAGIC or data[6] == 0:
        raise NsfError(NOT_NSF, "not an NSF")
    body = bytes(data[HEADER:])
    program = int.from_bytes(data[0x7D:0x80], "little")
    if data[5] >= 2 and 0 < program < len(body):
        body = body[:program]
    word = lambda at: data[at] | data[at + 1] << 8  # noqa: E731
    song = Nsf(
        songs=data[6],
        first=data[7] - 1 if 1 <= data[7] <= data[6] else 0,
        load=word(8),
        init=word(10),
        play=word(12),
        name=_text(data[0x0E:0x2E]),
        artist=_text(data[0x2E:0x4E]),
        copyright=_text(data[0x4E:0x6E]),
        speed=word(0x6E),
        banks=tuple(data[0x70:0x78]),
        chips=data[0x7B],
        data=body,
    )
    return _check(song)


def load(path):
    with open(path, "rb") as handle:
        return parse(handle.read())
