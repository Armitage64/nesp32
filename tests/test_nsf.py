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


def same(data, song=0, frames=4, title="Test - Track 1"):
    """Both players' writes of a song, which must be the same writes, and
    when they play it, the same .jbs. Returns (writes, why)."""
    made = python(data, song, frames)
    assert nesp.nsf_frames(data, song, frames, room=frames * 1100 + 64) == made
    if made[1] == "ok":
        song_file, _ = nsf2jbs.convert(nsf.parse(data), song, frames, title)
        assert nesp.nsf_to_jbs(data, song, frames, title) == (song_file.to_bytes(), "ok")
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
    made, why = nesp.nsf_to_jbs(data, 0, 120, "Test é - Track 1")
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
    song = jbs.JbsFile.from_bytes(nesp.nsf_to_jbs(data, 0, 4, "T")[0])
    assert jbs.decode(song.stream)[0][0] == [jbs.Control(jbs.CTRL_INIT), (0x15, 0x0F),
                                             (0x17, 0xC0)]


def test_a_song_that_does_not_fit_is_no_track():
    data = make(play=["INC $10", "LDA $10", "STA $4002", "RTS"])
    assert nesp.nsf_to_jbs(data, 0, 600, "T", room=200) == (None, "ok")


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
