"""The firmware's player of NSFs (nsf.c): a game's own sound driver, run on
a 6502 of the nesp32's, and a song of it as the .jbs file the jukebox plays.

apps/jukebox/tools/nsf.py and nsf2jbs.py are the same in Python, on py65's
6502, which is not nsf.c's: so the two are held to the same writes, frame
by frame, and the same .jbs bytes. Over NSFs written here to reach each
thing the player does, over a few hundred programs made at random, and over
any NSFs kept in apps/jukebox/music (not in git: without them, as on
GitHub's runners, their test is skipped).
"""

import os
import random
import struct
import sys

import nesp
import pytest
from py65.assembler import Assembler
from py65.devices.mpu6502 import MPU

HERE = os.path.dirname(os.path.abspath(__file__))
JUKEBOX = os.path.join(HERE, "..", "apps", "jukebox")
sys.path.insert(0, os.path.join(JUKEBOX, "tools"))

import jbs  # noqa: E402
import nsf  # noqa: E402
import m3u  # noqa: E402
import nsf2jbs  # noqa: E402

MUSIC = os.path.join(JUKEBOX, "music")
NSFS = sorted(name for name in os.listdir(MUSIC) if name.lower().endswith(".nsf")) \
    if os.path.isdir(MUSIC) else []

INIT, PLAY = 0x8000, 0x8100      # where the NSFs made here have them
_ASSEMBLER = Assembler(MPU())


def asm(lines, org):
    """Machine code of some lines of assembly, from org."""
    out = bytearray()
    for line in lines:
        made = _ASSEMBLER.assemble(line, org + len(out))
        assert made is not None, line
        out += bytes(made)
    return bytes(out)


def make(init=("RTS",), play=("RTS",), blocks=None, *, songs=1, first=1, speed=16639,
         banks=(0,) * 8, chips=0, load=0x8000, name=b"Test", size=None, version=1,
         program=0, banked_data=None):
    """An NSF of INIT's and PLAY's code, and other blocks {address: bytes}."""
    header = bytearray(nsf.HEADER)
    header[0:5] = nsf.MAGIC
    header[5] = version
    header[6] = songs
    header[7] = first
    struct.pack_into("<HHH", header, 8, load, INIT, PLAY)
    header[0x0E:0x0E + len(name)] = name
    struct.pack_into("<H", header, 0x6E, speed)
    header[0x70:0x78] = bytes(banks)
    header[0x7B] = chips
    header[0x7D:0x80] = program.to_bytes(3, "little")
    if banked_data is not None:
        return bytes(header) + banked_data
    places = {INIT: asm(init, INIT) if isinstance(init, (list, tuple)) else init,
              PLAY: asm(play, PLAY) if isinstance(play, (list, tuple)) else play}
    places.update(blocks or {})
    end = max(at + len(block) for at, block in places.items())
    rom = bytearray(size if size is not None else end - load)
    for at, block in places.items():
        rom[at - load:at - load + len(block)] = block
    return bytes(header) + bytes(rom)


def python(data, song, frames):
    """What nesp32's Python makes of a song: (frames' writes, "ok"), or
    (None, why)."""
    try:
        return nsf.parse(data).frames(song, frames), "ok"
    except nsf.NsfError as error:
        return None, error.why


def python_track(data, song, length, fade, title):
    """What nesp32's Python makes of a track: (.jbs bytes, "ok"), or (None,
    why), why "ok" for one the stream cannot carry."""
    try:
        made, _ = nsf2jbs.make_track(nsf.parse(data), song, title, length, fade)
    except nsf.NsfError as error:
        return None, error.why
    except ValueError:
        return None, "ok"
    return made.to_bytes(), "ok"


def same_track(data, song=0, length=4, fade=0, title="Test - Track 1"):
    """Both players' track of a song, which must be the same .jbs, of the
    same length. Returns (bytes, why)."""
    made = python_track(data, song, length, fade, title)
    assert nesp.nsf_to_jbs(data, song, length, fade, title) == made
    if made[1] == "ok":
        frames = jbs.JbsFile.from_bytes(made[0]).total_frames
        assert nesp.nsf_track_end(data, song, length, fade) in ((frames, "ok"), (0, "ok"))
    return made


def same(data, song=0, frames=4, title="Test - Track 1"):
    """Both players' writes of a song, which must be the same writes, and
    when they play it, the same .jbs. Returns (writes, why)."""
    made = python(data, song, frames)
    assert nesp.nsf_frames(data, song, frames, room=frames * 1100 + 64) == made
    if made[1] == "ok":
        same_track(data, song, frames, 0, title)
    return made


def apu(frames):
    """Each frame's writes, as they came."""
    return [list(writes) for writes in frames]


# --- the NSFs kept in apps/jukebox/music --------------------------------------------

@pytest.mark.parametrize("name", NSFS)
def test_a_real_nsf_plays_as_the_python_plays_it(name):
    with open(os.path.join(MUSIC, name), "rb") as handle:
        data = handle.read()
    song = nsf.parse(data)
    frames, why = same(data, song.first, 600, nsf2jbs.title_of(song, song.first))
    assert why == "ok" and sum(map(len, frames)) > 100


# --- the 6502 -----------------------------------------------------------------------

def test_init_is_given_the_song_and_an_ntsc_console():
    frames, why = same(make(init=["STA $4000", "STX $4001", "RTS"], songs=3), song=2)
    assert why == "ok" and frames[0] == [(0x00, 2), (0x01, 0)]


def test_play_is_called_once_a_frame_from_the_frame_after_inits():
    frames, _ = same(make(init=["LDA #$11", "STA $4000", "RTS"],
                          play=["INC $10", "LDA $10", "STA $4002", "RTS"]), frames=4)
    assert frames == [[(0x00, 0x11)], [(0x02, 1)], [(0x02, 2)], [(0x02, 3)]]


def test_the_decimal_flag_changes_nothing_as_on_an_nes():
    frames, _ = same(make(init=["SED", "CLC", "LDA #$09", "ADC #$01", "STA $4000",
                                "SEC", "LDA #$10", "SBC #$01", "STA $4001", "RTS"]))
    assert frames[0] == [(0x00, 0x0A), (0x01, 0x0F)]


def test_branches_taken_and_not_and_across_a_page():
    # The loop's BNE at $81FE goes back across the page to $81FA.
    loop = asm(["DEY", "STY $4000", "BNE $81FA"], 0x81FA)
    after = asm(["LDA #$7E", "STA $4003", "BEQ $8212", "STA $4004", "BNE $8212", "STA $4005",
                 "RTS"], 0x8200)
    frames, why = same(make(init=["LDY #$03", "JMP $81FA"],
                            blocks={0x81FA: loop, 0x8200: after, 0x8212: b"\x60"}))
    assert why == "ok"
    assert frames[0] == [(0x00, 2), (0x00, 1), (0x00, 0), (0x03, 0x7E), (0x04, 0x7E)]


def test_an_indirect_jump_takes_its_pointers_high_byte_from_the_same_page():
    # The pointer at $82FF: its low byte there, and its high one from $8200,
    # not $8300, as a 6502 has it.
    frames, why = same(make(init=["JMP ($82FF)"],
                            blocks={0x8200: b"\x90", 0x82FF: b"\x80", 0x8300: b"\xA0",
                                    0x9080: asm(["LDA #1", "STA $4000", "RTS"], 0x9080),
                                    0xA080: asm(["LDA #2", "STA $4000", "RTS"], 0xA080)}))
    assert why == "ok" and frames[0] == [(0x00, 1)]


def test_jsr_and_rts_nest_and_brk_goes_by_its_vector_and_rti_back():
    sub = asm(["LDA #$22", "STA $4001", "JSR $8240", "RTS"], 0x8220)
    inner = asm(["LDA #$33", "STA $4002", "RTS"], 0x8240)
    handler = asm(["LDA #$44", "STA $4003", "RTI"], 0x8260)
    frames, why = same(make(init=["JSR $8220", "BRK", "NOP", "LDA #$55", "STA $4004", "RTS"],
                            blocks={0x8220: sub, 0x8240: inner, 0x8260: handler,
                                    0xFFFE: b"\x60\x82"}))
    assert why == "ok"
    assert frames[0] == [(0x01, 0x22), (0x02, 0x33), (0x03, 0x44), (0x04, 0x55)]


def test_the_ram_is_mirrored_and_kept_from_frame_to_frame_and_the_rest_reads_nothing():
    frames, _ = same(make(init=["LDA #$5A", "STA $0812", "STA $6123", "LDA $0012",
                                "STA $4000", "LDA $4000", "STA $4001", "RTS"],
                          play=["LDA $1812", "STA $4002", "INC $6123", "LDA $7123",
                                "STA $4003", "LDA $6123", "STA $4004", "RTS"]), frames=3)
    assert frames[0] == [(0x00, 0x5A), (0x01, 0)]
    assert frames[2] == [(0x02, 0x5A), (0x03, 0), (0x04, 0x5C)]


def test_banks_are_chosen_at_5ff8_and_the_load_address_pads_the_first():
    # Eight banks, each holding its number at every byte, loaded at $8100:
    # the first bank's first $100 bytes are not in the file.
    load = 0x8100
    banks = bytearray()
    for bank in range(8):
        banks += bytes([0x10 + bank]) * 0x1000
    data = bytearray(banks[0x100:])
    code = asm(["LDA $8000", "STA $4000", "LDA $8100", "STA $4001", "LDA #5", "STA $5FF8",
                "LDA $8000", "STA $4002", "LDA $9000", "STA $4003", "RTS"], 0x9100)
    data[0x1000:0x1000 + len(code)] = code      # bank 1, at $9000 as banked
    header = make(banks=(0, 1, 2, 3, 4, 5, 6, 7), banked_data=b"")[:nsf.HEADER]
    header = bytearray(header)
    struct.pack_into("<HHH", header, 8, load, 0x9100, 0x9100)
    frames, why = same(bytes(header) + bytes(data))
    assert why == "ok"
    assert frames[0] == [(0x00, 0), (0x01, 0x10), (0x02, 0x15), (0x03, 0x11)]


def test_the_undocumented_nops_do_nothing_but_pass_their_operands_over():
    code = bytes(byte for op, length in sorted(nsf.NOPS.items())
                 for byte in [op] + [0x99] * (length - 1))
    tail = asm(["LDA #$77", "STA $4000", "RTS"], INIT + len(code))
    frames, why = same(make(init=code + tail))
    assert why == "ok" and frames[0] == [(0x00, 0x77)]


@pytest.mark.parametrize("op", [0x02, 0x03, 0xA7, 0xEB, 0xFF, 0x9C])
def test_an_undocumented_instruction_that_does_something_cannot_be_played(op):
    assert same(make(init=bytes([op, 0, 0, 0x60])))[1] == "opcode"


def test_an_init_or_a_play_that_never_returns_cannot_be_played():
    assert same(make(init=["JMP $8000"]))[1] == "slow"
    assert same(make(play=["JMP $8100"]))[1] == "slow"


def test_a_call_that_writes_the_chip_too_often_cannot_be_played():
    many = ["LDX #0", "STA $4000", "INX", "BNE $8002", "STA $4000", "RTS"]
    assert same(make(play=["LDX #0", "STA $4000", "INX", "BNE $8102", "RTS"]))[1] == "ok"
    assert same(make(init=many))[1] == "many"


# --- the file -----------------------------------------------------------------------

@pytest.mark.parametrize("bit", [1, 2, 4, 8, 16, 32])
def test_an_nsf_for_a_cartridges_sound_chip_is_refused(bit):
    assert same(make(chips=bit))[1] == "chips"


def test_what_is_not_an_nsf_or_cannot_be_is_refused():
    good = make()
    assert same(b"NESM\x1a")[1] == "not_nsf"
    assert same(b"NESN" + good[4:])[1] == "not_nsf"
    assert same(good[:nsf.HEADER])[1] == "not_nsf"
    assert same(good[:6] + b"\x00" + good[7:])[1] == "not_nsf"     # no songs
    assert same(make(load=0x6000, blocks={0x6000: b""}, size=0x2200))[1] == "load"
    assert same(make(songs=2), song=2)[1] == "song"


def test_an_nsf2_s_metadata_after_its_program_is_not_the_program():
    init = ["LDA $8180", "STA $4000", "RTS"]
    whole = make(init=init, blocks={0x8180: b"\x42"})
    cut = bytearray(whole)
    cut[5] = 2
    cut[0x7D:0x80] = (0x180).to_bytes(3, "little")
    assert same(whole)[0][0] == [(0x00, 0x42)]
    assert same(bytes(cut))[0][0] == [(0x00, 0x00)]


@pytest.mark.parametrize("speed, plays", [(16639, [1] * 6), (16666, [1] * 6), (0, [1] * 6),
                                          (8320, [2] * 6), (33278, [0, 1] * 3)])
def test_a_play_at_another_rate_falls_in_the_frames_its_time_puts_it_in(speed, plays):
    frames, _ = same(make(play=["STA $4000", "RTS"], speed=speed), frames=7)
    assert [len(writes) for writes in frames[1:]] == plays


# --- the .jbs -----------------------------------------------------------------------

def test_a_song_is_a_jbs_of_its_frames_with_no_loop_and_its_title():
    data = make(init=["LDA #$3F", "STA $4000", "RTS"],
                play=["INC $10", "LDA $10", "STA $4002", "LDA #$08", "STA $4003", "RTS"])
    made, why = nesp.nsf_to_jbs(data, 0, 120, 0, "Test é - Track 1")
    assert why == "ok"
    song = jbs.JbsFile.from_bytes(made)
    assert song.title == "Test ? - Track 1" and song.total_frames == 120
    assert song.loop_frame is None and not song.pal_source
    frames, _ = jbs.decode(song.stream)
    assert frames[0] == [jbs.Control(jbs.CTRL_INIT), (0x15, 0x0F), (0x00, 0x3F)]
    assert frames[1] == [(0x02, 1), (0x03, 0x08)]
    same(data, frames=120)


def test_what_the_stream_cannot_carry_is_left_out_as_from_a_rip():
    data = make(init=["LDA #$1F", "STA $4015", "STA $4010", "STA $4012", "STA $4013",
                      "STA $4009", "LDA #$80", "STA $4017", "RTS"])
    frames, _ = same(data)
    assert len(frames[0]) == 6
    song = jbs.JbsFile.from_bytes(nesp.nsf_to_jbs(data, 0, 4, 0, "T")[0])
    assert jbs.decode(song.stream)[0][0] == [jbs.Control(jbs.CTRL_INIT), (0x15, 0x0F),
                                             (0x17, 0xC0)]


def test_a_song_that_does_not_fit_is_no_track():
    data = make(init=["LDA #$3F", "STA $4000", "RTS"],
                play=["INC $10", "LDA $10", "STA $4002", "LDA #$08", "STA $4003", "RTS"])
    assert nesp.nsf_to_jbs(data, 0, 600, 0, "T", room=200) == (None, "ok")


# --- programs made at random ----------------------------------------------------------

# The documented instructions a straight run of code may have: no jumps, no
# branches, no BRK or RTI, and the stack's only as pairs (below).
_STRAIGHT = [op for op in sorted(nsf.OFFICIAL)
             if MPU.disassemble[op][1] not in ("rel",)
             and MPU.disassemble[op][0] not in ("JMP", "JSR", "RTS", "RTI", "BRK", "TXS",
                                                "PHA", "PLA", "PHP", "PLP")]
_LENGTHS = {"imp": 1, "acc": 1, "imm": 2, "zpg": 2, "zpx": 2, "zpy": 2, "inx": 2, "iny": 2,
            "abs": 3, "abx": 3, "aby": 3}
SCRATCH = 0x07F0


def _operand(rng, mode):
    if _LENGTHS[mode] == 2:
        return [rng.randrange(0x20, 0x100) if mode != "imm" else rng.randrange(0x100)]
    if _LENGTHS[mode] == 3:
        place = rng.choice([(0x0200, SCRATCH), (0x6000, 0x8000), (0x4000, 0x4018),
                            (0x8000, 0x8400)])
        addr = rng.randrange(*place)
        return [addr & 0xFF, addr >> 8]
    return []


def _dump():
    """A, X, Y and the flags, to the chip, leaving all four as they were."""
    return asm(["PHP", "STA $%04X" % SCRATCH, "STX $4001", "STY $4002", "PLA", "STA $4003",
                "PHA", "LDA $%04X" % SCRATCH, "STA $4000", "PLP"], 0)


def random_nsf(seed):
    rng = random.Random(seed)
    init = bytearray()
    for _ in range(48):
        addr = rng.choice([rng.randrange(0x100), rng.randrange(0x200, SCRATCH)])
        init += asm(["LDA #$%02X" % rng.randrange(0x100), "STA $%04X" % addr], 0)
    init += b"\x60"
    play = bytearray()
    for _ in range(24):
        if rng.random() < 0.08:
            play += bytes([rng.choice([0x48, 0x08])])                  # PHA or PHP
            op = rng.choice(_STRAIGHT)
            play += bytes([op] + _operand(rng, MPU.disassemble[op][1]))
            play += bytes([rng.choice([0x68, 0x28])])                  # PLA or PLP
        else:
            op = rng.choice(_STRAIGHT)
            play += bytes([op] + _operand(rng, MPU.disassemble[op][1]))
        play += _dump()
    play += b"\x60"
    # Something to read in the rest of $8000-$83FF.
    end = PLAY + len(play)
    filler = bytes(rng.randrange(0x100) for _ in range(max(0, 0x8400 - end)))
    return make(init=bytes(init), play=bytes(play), blocks={end: filler})


@pytest.mark.parametrize("seed", range(300))
def test_a_program_made_at_random_runs_as_py65_runs_it(seed):
    frames, why = same(random_nsf(seed), frames=3)
    assert why in ("ok", "opcode", "slow", "many")


# --- a track: its length, its fade, its end --------------------------------------------

# A note on pulse 1 at a constant volume of 12, its length held: it sounds
# until it is stopped.
HOLD = ["LDA #$3C", "STA $4000", "LDA #$00", "STA $4002", "LDA #$09", "STA $4003"]
# The same at volume 12 with its length counter running: 254 halves of
# frames, 127 frames.
RUNNING = ["LDA #$1C", "STA $4000", "LDA #$00", "STA $4002", "LDA #$09", "STA $4003", "RTS"]


def held_values(made, register):
    """The value a register holds after each frame of a .jbs."""
    frames, _ = jbs.decode(jbs.JbsFile.from_bytes(made).stream)
    value, out = None, []
    for writes in frames:
        for write in writes:
            if not isinstance(write, jbs.Control) and write[0] == register:
                value = write[1]
        out.append(value)
    return out


@pytest.mark.parametrize("ms", [0, 1, 8, 9, 16, 17, 1000, 3000, 88000, 150000, 86_400_000,
                                10 ** 12, -5])
def test_milliseconds_are_the_pythons_frames(ms):
    assert nesp.nsf_frames_of(ms) == nsf2jbs.frames_of(ms)


def test_a_track_plays_its_length_and_then_fades_to_nothing():
    made, why = same_track(make(init=HOLD + ["RTS"]), length=60, fade=30)
    assert why == "ok" and jbs.JbsFile.from_bytes(made).total_frames == 90
    volumes = held_values(made, 0x00)
    assert set(volumes[:60]) == {0x3C}
    assert [value & 0x0F for value in volumes[60:]] == [12 * (30 - k) // 30 for k in range(30)]
    assert all(value & 0xF0 == 0x30 for value in volumes[60:])


def test_the_triangle_is_switched_off_half_way_through_the_fade():
    init = HOLD + ["LDA #$FF", "STA $4008", "LDA #$08", "STA $400B", "RTS"]
    made, _ = same_track(make(init=init, play=["LDA #$0F", "STA $4015", "RTS"]),
                         length=60, fade=30)
    status = held_values(made, 0x15)
    assert set(status[:75]) == {0x0F} and set(status[75:]) == {0x0B}


def test_a_note_on_its_envelope_fades_from_the_level_it_has_come_down_to():
    # An envelope that loops, its period 3: down a step a frame, and round.
    init = ["LDA #$23", "STA $4000", "LDA #$00", "STA $4002", "LDA #$09", "STA $4003", "RTS"]
    made, _ = same_track(make(init=init), length=40, fade=20)
    volumes = held_values(made, 0x00)
    assert set(volumes[:40]) == {0x23}
    assert all(value & 0x10 for value in volumes[40:])
    assert volumes[-1] & 0x0F == 0


def test_silence_ends_a_track_half_a_second_into_it():
    assert nesp.nsf_track_end(make(init=RUNNING), 0, 9000, 180) == (126 + 30, "ok")
    made, _ = same_track(make(init=RUNNING), length=9000, fade=180)
    assert jbs.JbsFile.from_bytes(made).total_frames == 156


def test_a_song_with_nothing_to_hear_is_half_a_second_and_one_of_no_length_a_frame():
    assert nesp.nsf_track_end(make(), 0, 9000, 180) == (30, "ok")
    made, _ = same_track(make(init=HOLD + ["RTS"]), length=0, fade=0)
    assert jbs.JbsFile.from_bytes(made).total_frames == 1


def test_a_note_too_high_for_the_pulse_to_play_is_silence():
    high = ["LDA #$3C", "STA $4000", "LDA #$07", "STA $4002", "LDA #$08", "STA $4003", "RTS"]
    assert nesp.nsf_track_end(make(init=high), 0, 9000, 0) == (30, "ok")


@pytest.mark.parametrize("seed", range(150))
def test_a_track_made_at_random_comes_out_as_the_python_makes_it(seed):
    rng = random.Random(seed)
    _, why = same_track(random_nsf(seed), length=rng.randrange(0, 90),
                        fade=rng.randrange(0, 60))
    assert why in ("ok", "opcode", "slow", "many")


# --- a playlist ------------------------------------------------------------------------

def python_tracks(text):
    return [(track.song, track.title.encode("latin-1"), track.length_ms, track.fade_ms)
            for track in m3u.parse(text)]


def same_tracks(text):
    made = python_tracks(text)
    assert nesp.nsf_tracks(text) == (made, len(made))
    return made


@pytest.mark.parametrize("line, track", [
    (b"SMB.nsf::NSF,01,Running About,88,87,7", (0, b"Running About", 88000, 7000)),
    (b"DM.nsf::NSF,3,Fever,0:02:11.069,,", (2, b"Fever", 131069, None)),
    (b"MM2.nsf::NSF,1,Mega Man II - A\\, B - Intro,0:00:40,,0:00:01",
     (0, b"Mega Man II - A, B - Intro", 40000, 1000)),
    (b"x.nsf::NSF,$0A,Hex,1:02:03.4,,2.25", (9, b"Hex", 3723400, 2250)),
    (b"x.nsf::nsf,5,Small,\t26 ,25,7", (4, b"Small", 26000, 7000)),
    (b"x.nsf::NSF,256,Last,88.,,", (255, b"Last", 88000, None)),
    (b"x.nsf::NSF,2", (1, b"", None, None)),
    (b"x.nsf::NSF,2,  A \t B  ,,", (1, b"A \t B", None, None)),
    (b"x.nsf::NSF,2,Escaped \\ ,.5,,1:2:3:4", (1, b"Escaped", None, None)),
    (b"x.nsf::NSF,2,T,1234567,,", (1, b"T", None, None)),
    (b"x.nsf::NSF,2,T,0:00:00,,0", (1, b"T", 0, 0)),
    (b"x.nsf::NSF,2," + b"L" * 200, (1, b"L" * 127, None, None)),
    (b"x.nsf::NSF,2,\xe9t\xe9,1:00", (1, b"\xe9t\xe9", 60000, None)),
    (b"x.nsf::NSF,2,Back\\", (1, b"Back", None, None)),
])
def test_a_playlists_line_is_read_as_the_python_reads_it(line, track):
    assert same_tracks(line) == [track]


MM2 = (b"Mega Man 2 [RockMan 2 - Dr. Wily no Nazo] (1988-12-24)(Capcom).nsf::NSF,%d,"
       b"Mega Man II - Ogeretsu Kun\\, Manami Matsumae\\, Yoshihiro Sakaguchi - %s,0:00:40,,0:00:01")


@pytest.mark.parametrize("names, want", [
    # Zophar's Mega Man 2: the game and its composers ahead of every name,
    # longer than a title once was.
    ([b"Introduction", b"Title Screen", b"Password Screen"],
     [b"Introduction", b"Title Screen", b"Password Screen"]),
])
def test_what_every_title_begins_with_to_a_dash_is_taken_off(names, want):
    text = b"\n".join(MM2 % (index + 1, name) for index, name in enumerate(names))
    assert [title for _, title, _, _ in same_tracks(text)] == want


@pytest.mark.parametrize("titles", [
    [b"Stage 1 - Jungle", b"Stage 2 - Base"],       # alike, but not to a " - "
    [b"Game - A", b"Game - "],                      # one would be left with nothing
    [b"Game - A", b"Other - B"],
    [b"Game - Only"],                               # one track: nothing to tell apart
])
def test_titles_that_are_not_so_are_kept_whole(titles):
    text = b"\n".join(b"x.nsf::NSF,%d,%s" % (index + 1, title)
                      for index, title in enumerate(titles))
    assert [title for _, title, _, _ in same_tracks(text)] == [t.strip() for t in titles]


@pytest.mark.parametrize("line", [b"# x.nsf::NSF,1,Comment", b"x.nsf::GBS,1,Other", b"x.nsf:NSF,1",
                                  b"x.nsf::NSF,0,Zero", b"x.nsf::NSF,257,Past",
                                  b"x.nsf::NSF,x,Letter", b"x.nsf::NSF,1234567", b"", b"   ",
                                  b"x.nsf::NSF", b"x.nsf::NSFE,1"])
def test_a_line_that_is_not_an_nsfs_track_is_passed_over(line):
    assert same_tracks(line) == []


def test_a_playlist_is_its_lines_in_order_whatever_ends_them():
    text = (b"# Game\r\n\r\nx.nsf::NSF,3,C\r\nx.nsf::NSF,1,A\rx.nsf::NSF,2,B\n"
            b"  x.nsf::NSF,4,D,1:00  \n")
    assert [track[:2] for track in same_tracks(text)] == [(2, b"C"), (0, b"A"), (1, b"B"),
                                                          (3, b"D")]


def _random_field(rng):
    pieces = [b"0", b"1", b"9", b"12", b"59", b"007", b"1234567", b":", b".", b"$", b"A", b"f",
              b" ", b"\t", b"\\", b"\\,", b",", b"Ab", b"\xe9", b"-"]
    if rng.random() < 0.5:          # something like a time or a number, often a good one
        parts = [str(rng.randrange(0, 100)).encode() for _ in range(rng.randrange(1, 4))]
        field = b":".join(parts)
        if rng.random() < 0.4:
            field += b"." + str(rng.randrange(0, 1000)).encode()[:rng.randrange(0, 4)]
        if rng.random() < 0.3:
            field = rng.choice([b"$", b" ", b"\t"]) + field + rng.choice([b"", b" ", b"x"])
        return field
    return b"".join(rng.choice(pieces) for _ in range(rng.randrange(0, 8)))


@pytest.mark.parametrize("seed", range(300))
def test_a_playlist_made_at_random_is_read_as_the_python_reads_it(seed):
    rng = random.Random(seed)
    lines = []
    for _ in range(rng.randrange(1, 8)):
        start = rng.choice([b"x.nsf::NSF,", b"x.nsf::nsf,", b" x::NSF,", b"#x::NSF,", b"x::GBS,",
                            b"x:NSF,", b"::NSF,", b"x::NSF"])
        fields = [_random_field(rng) for _ in range(rng.randrange(0, 7))]
        if fields and rng.random() < 0.7:   # most with a song's number
            fields[0] = rng.choice([b"", b"$", b" "]) + str(rng.randrange(0, 300)).encode()
        lines.append(start + b",".join(fields) + rng.choice([b"", b" ", b"\t", b"\\"]))
    same_tracks(b"".join(line + rng.choice([b"\n", b"\r\n", b"\r"]) for line in lines))


def test_a_playlist_with_more_tracks_than_room_says_how_many():
    text = b"\n".join(b"x.nsf::NSF,%d,T" % number for number in range(1, 201))
    made, count = nesp.nsf_tracks(text, room=50)
    assert count == 200 and len(made) == 50 and made[49][0] == 49


# --- an NSFe --------------------------------------------------------------------------

def chunk(name, data):
    return struct.pack("<I", len(data)) + name + data


def nsfe(*, init=("RTS",), play=("RTS",), blocks=None, songs=3, first=0, chips=0,
         banks=None, rate=None, labels=None, times=None, fades=None, plst=None,
         auth=None, extra=(), info=None, end=True):
    """An NSFe of the code an NSF made by make() would have."""
    body = make(init=init, play=play, blocks=blocks)[nsf.HEADER:]
    if info is None:
        info = struct.pack("<HHHBBBB", 0x8000, INIT, PLAY, 0, chips, songs, first)
    out = b"NSFE" + chunk(b"INFO", info)
    if banks is not None:
        out += chunk(b"BANK", bytes(banks))
    if rate is not None:
        out += chunk(b"RATE", struct.pack("<H", rate))
    if labels is not None:
        out += chunk(b"tlbl", b"".join(label + b"\x00" for label in labels))
    if times is not None:
        out += chunk(b"time", b"".join(struct.pack("<i", time) for time in times))
    if fades is not None:
        out += chunk(b"fade", b"".join(struct.pack("<i", fade) for fade in fades))
    if plst is not None:
        out += chunk(b"plst", bytes(plst))
    if auth is not None:
        out += chunk(b"auth", b"".join(part + b"\x00" for part in auth))
    for name, data in extra:
        out += chunk(name, data)
    out += chunk(b"DATA", body)
    return out + (chunk(b"NEND", b"") if end else b"")


def same_nsfe_tracks(data):
    try:
        made = [(track.song, track.title.encode("latin-1"), track.length_ms, track.fade_ms)
                for track in nsf.parse(data).tracks]
    except nsf.NsfError:
        made = None
    if made is not None:
        assert nesp.nsf_tracks(data, nsfe=True) == (made, len(made))
    return made


def test_an_nsfe_plays_as_the_nsf_of_the_same_program():
    init = ["STA $4000", "LDA #$3C", "STA $4001", "RTS"]
    play = ["INC $10", "LDA $10", "STA $4002", "RTS"]
    as_nsf, _ = same(make(init=init, play=play, songs=3), song=2, frames=5)
    as_nsfe, why = same(nsfe(init=init, play=play), song=2, frames=5)
    assert why == "ok" and as_nsfe == as_nsf


def test_an_nsfes_tracks_are_its_labels_times_and_fades_in_its_playlists_order():
    data = nsfe(labels=[b"Title", b"Stage", b"Boss"], times=[90000, -1, 60000],
                fades=[5000, 2000], plst=[2, 0, 7, 1], auth=[b"Game", b"Composer"])
    assert same_nsfe_tracks(data) == [(2, b"Boss", 60000, None), (0, b"Title", 90000, 5000),
                                      (1, b"Stage", None, 2000)]
    assert nsf.parse(data).name == "Game"


def test_an_nsfe_with_no_playlist_or_labels_is_each_of_its_songs():
    assert same_nsfe_tracks(nsfe(songs=2)) == [(0, b"", None, None), (1, b"", None, None)]
    assert same_nsfe_tracks(nsfe(labels=[b"A"], songs=3)) == [
        (0, b"A", None, None), (1, b"", None, None), (2, b"", None, None)]


def test_an_nsfes_header_chunks_are_read():
    banked = nsfe(banks=[0, 1, 2, 3, 4, 5, 6, 7], rate=8320, first=1, songs=2)
    song = nsf.parse(banked)
    assert song.banked and song.speed == 8320 and song.first == 1
    same(banked, frames=3)


@pytest.mark.parametrize("data, why", [
    (nsfe(extra=[(b"XYZW", b"")]), "not_nsf"),       # a chunk that must be understood
    (nsfe(end=False), "not_nsf"),
    (nsfe()[:-12], "not_nsf"),                        # cut short
    (b"NSFE" + chunk(b"INFO", bytes(10)) + chunk(b"NEND", b""), "not_nsf"),
    (nsfe(info=bytes(7)), "not_nsf"),
    (nsfe(songs=0), "not_nsf"),
    (nsfe(chips=0x04), "chips"),
])
def test_an_nsfe_that_cannot_be_played_is_refused(data, why):
    assert same(data)[1] == why


def test_an_nsfes_chunks_it_need_not_understand_are_passed_over():
    assert same(nsfe(extra=[(b"text", b"notes"), (b"mixe", b"\x00\x01")]))[1] == "ok"


# --- a track made as it plays ----------------------------------------------------------

# A note a frame on pulse 1, each a new pitch: a stream of some bytes a frame.
BUSY = ["INC $10", "LDA $10", "STA $4002", "LDA #$08", "STA $4003", "LDA #$3F", "STA $4000",
        "LDA $10", "STA $4006", "LDA #$08", "STA $4007", "RTS"]


@pytest.mark.parametrize("chunk, again", [(48, 0), (1, 0), (500, 0), (48, 100), (48, 3000),
                                          (7, 2047), (48, 2048)])
def test_a_track_made_as_it_plays_is_the_file_made_whole(chunk, again):
    data = make(init=HOLD + ["RTS"], play=BUSY)
    whole, why = nesp.nsf_to_jbs(data, 0, 900, 120, "Test - Busy")
    assert why == "ok" and len(whole) > 2 * 2048       # more than the ring, twice
    assert nesp.nsf_made(data, 0, 900, 120, "Test - Busy", chunk, again) == (whole, "ok")


def test_a_track_s_length_is_not_known_until_it_is_all_made():
    """The maker runs the song once for its end, which is its frames, and
    does not count its bytes first: its header says the stream's length
    is not known, and the stream is the same."""
    data = make(init=HOLD + ["RTS"], play=BUSY)
    whole, _ = nesp.nsf_to_jbs(data, 0, 900, 120, "Test - Busy")
    raw, why = nesp.nsf_made(data, 0, 900, 120, "Test - Busy", raw=True)
    assert why == "ok" and len(raw) == len(whole)
    assert struct.unpack_from("<I", raw, 20)[0] == nesp.NSF_STREAM_UNKNOWN
    assert raw[:20] == whole[:20] and raw[24:] == whole[24:]


def test_a_track_that_cannot_be_played_cannot_be_made():
    assert nesp.nsf_made(make(init=["JMP $8000"]), 0, 60, 0, "T") == (None, "slow")
    assert nesp.nsf_made(make(chips=1), 0, 60, 0, "T") == (None, "chips")


@pytest.mark.parametrize("seed", range(60))
def test_a_track_made_at_random_as_it_plays_is_the_file_made_whole(seed):
    rng = random.Random(seed)
    data = random_nsf(seed)
    length, fade = rng.randrange(0, 300), rng.randrange(0, 60)
    whole = nesp.nsf_to_jbs(data, 0, length, fade, "T")
    made = nesp.nsf_made(data, 0, length, fade, "T", rng.choice([1, 13, 48, 200]),
                         rng.choice([0, 0, rng.randrange(1, 3000)]))
    assert made == whole
