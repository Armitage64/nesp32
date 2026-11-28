"""Tracks of NSFs, made as they play, from the link ROM's end of the line.

The nesp32 makes a track of an NSF a frame at a time as the console wants it
(nsf.c's maker, through the hal's track_ready), so what reaches the console
must be what the .jbs of that track would have been, frame for frame, however
far ahead of the console the making is, or behind it. nsf2jbs says what that
.jbs is (linked.NsfTrack.file), and nesp32's tests hold nsf.c to it.

The NSFs are written here, in assembly, as tunes of their own: a game's
are not in git.
"""

import struct

import jbs
import nsf
from link_harness import LinkConsole
from linked import (NsfTrack, files, played_exactly, playlist_stream, start, track_stream,
                    wait_for)
from py65.assembler import Assembler
from py65.devices.mpu6502 import MPU

INIT, PLAY, TABLE = 0x8000, 0x8100, 0x8300
_ASSEMBLER = Assembler(MPU())


def asm(lines, org):
    """Machine code from org, with labels ("name:") and references to them
    ("{name}"): twice through, the first to learn where they are."""
    places = {line[:-1]: org for line in lines if line.endswith(":")}
    for _ in range(2):
        out, found = bytearray(), {}
        for line in lines:
            if line.endswith(":"):
                found[line[:-1]] = org + len(out)
                continue
            text = line.format(**{name: "$%04X" % at for name, at in places.items()})
            made = _ASSEMBLER.assemble(text, org + len(out))
            assert made is not None, text
            out += bytes(made)
        places = found
    return bytes(out)


def tune(seed=0, every=6):
    """An NSF of three songs that play: a melody on pulse 1 on its envelope,
    a bass on the triangle, and the noise every other note, a new note
    every `every` frames, the song choosing where in the tables it begins."""
    init = asm(["STA $12", "ASL", "ASL", "ASL", "STA $11", "LDA #$0F", "STA $4015",
                "LDA #$FF", "STA $4008", "LDA #$40", "STA $4017", "RTS"], INIT)
    play = asm([
        "INC $10", "LDA $10", "CMP #$%02X" % every, "BNE {tick}",
        "LDA #$00", "STA $10",
        "INC $11", "LDA $11", "AND #$1F", "TAX",
        "LDA #$86", "STA $4000", "LDA #$00", "STA $4001",
        "LDA $%04X,X" % TABLE, "STA $4002", "LDA #$09", "STA $4003",
        "LDA $%04X,X" % (TABLE + 0x20), "STA $400A", "LDA #$09", "STA $400B",
        "TXA", "AND #$01", "BNE {tick}",
        "LDA #$12", "STA $400C", "TXA", "AND #$0F", "STA $400E", "LDA #$18", "STA $400F",
        "tick:",
        "LDA $10", "ORA #$80", "STA $4004", "RTS",
    ], PLAY)
    melody = bytes((0x60 + 9 * index * (seed + 3)) & 0xFF | 0x10 for index in range(32))
    bass = bytes((0x80 + 13 * index * (seed + 5)) & 0xFF | 0x20 for index in range(32))
    header = bytearray(nsf.HEADER)
    header[0:5] = nsf.MAGIC
    header[5], header[6], header[7] = 1, 3, 1
    struct.pack_into("<HHH", header, 8, INIT, INIT, PLAY)
    header[0x0E:0x0E + 4] = b"Tune"
    struct.pack_into("<H", header, 0x6E, 16639)
    rom = bytearray(TABLE + 0x40 - INIT)
    rom[0:len(init)] = init
    rom[PLAY - INIT:PLAY - INIT + len(play)] = play
    rom[TABLE - INIT:TABLE - INIT + 0x40] = melody + bass
    return bytes(header) + bytes(rom)


def nsf_track(song=0, length=480, fade=120, seed=0, title=None):
    return NsfTrack(tune(seed), song, length, fade, title or "Tune - Song %d" % (song + 1))


def stream_of(tracks, times=1):
    """What the nesp32 sends of a playlist of NsfTracks and (title, file)s."""
    made = []
    for track in tracks:
        if isinstance(track, NsfTrack):
            song = track.file()
            made.append((song.title, song))
        else:
            made.append(track)
    return playlist_stream(made, times=times)


def console(link_rom, tracks, **options):
    nesp_tracks = [track if isinstance(track, NsfTrack) else files([track])[0]
                   for track in tracks]
    return LinkConsole(*link_rom, tracks=nesp_tracks, **options)


# --- the tune itself ----------------------------------------------------------------

def test_the_tune_is_one_with_notes_its_fade_and_an_end():
    song = nsf_track().file()
    assert song.total_frames == 600 and song.loop_frame is None
    frames, _ = jbs.decode(song.stream)
    assert sum(1 for writes in frames if any(write == (0x03, 0x09) for write in writes
                                                if not isinstance(write, jbs.Control))) > 50
    assert len(song.stream) > 2048         # more than the maker's ring holds


# --- over the line -----------------------------------------------------------------

def test_a_track_of_an_nsf_plays_frame_exact(link_rom):
    track = nsf_track()
    machine = start(console(link_rom, [track]))
    played_exactly(machine, stream_of([track]), 600)
    assert machine.word("underruns") == 0 and machine.byte("stream_error") == 0


def test_tracks_of_nsfs_and_files_play_one_after_another_and_round_again(link_rom):
    tracks = [nsf_track(0),
              ("File - Between", nsf_track(2, length=60, fade=0, seed=4).file()),
              nsf_track(1, length=200, fade=30, seed=1)]
    machine = start(console(link_rom, tracks))
    # Round twice: the first track is made from its start again, which its
    # ring no longer holds.
    played_exactly(machine, stream_of(tracks, times=2), 2 * (600 + 60 + 230))
    assert machine.word("underruns") == 0
    assert machine.stick.make_frames() >= 2 * (600 + 230)     # each made twice over


def test_a_track_made_a_frame_at_a_time_keeps_up(link_rom):
    track = nsf_track()
    machine = console(link_rom, [track])
    machine.stick.make_frames(1)
    start(machine)
    played_exactly(machine, stream_of([track]), 600)
    assert machine.word("underruns") == 0


def test_a_track_whose_making_stops_runs_the_console_dry_and_goes_on_right(link_rom):
    track = nsf_track()
    machine = start(console(link_rom, [track]))
    machine.run_until_played(120)
    machine.stick.make_frames(held=True)
    wait_for(machine, lambda: machine.word("underruns") > 20, limit=1000, step=10)
    made = machine.stick.make_frames(held=True)
    machine.run(30)
    assert machine.stick.make_frames(held=True) == made     # nothing made while held
    machine.stick.make_frames()
    played_exactly(machine, stream_of([track]), 600)
    # The console's count reaches the nesp32 with its next request.
    assert machine.word("underruns") > 20
    assert machine.word("underruns") - machine.stick.juke_underruns in (0, 1)


def test_a_track_that_cannot_be_played_is_not_one(link_rom):
    vrc6 = bytearray(tune())
    vrc6[0x7B] = 0x01
    machine = LinkConsole(*link_rom, tracks=[])
    try:
        machine.stick.add_nsf_track(bytes(vrc6), 0, 60, 0, "T")
    except ValueError as error:
        assert "chips" in str(error)
    else:
        raise AssertionError("a VRC6 NSF was taken")


def test_the_stream_is_the_files_whatever_the_pace(link_rom):
    """However the making is paced, the console is sent the same bytes."""
    track = nsf_track(length=200, fade=60)
    want = track_stream(track.file().title, track.file())
    for frames in (0, 1, 3):
        machine = console(link_rom, [track], repeat=False)
        machine.stick.make_frames(frames)
        start(machine)
        played_exactly(machine, want + bytes((jbs.OP_CONTROL, jbs.CTRL_END)), 260)
