"""tools/nsf.py and nsf2jbs.py: an NSF's songs as .jbs streams.

What the 6502 does, instruction by instruction, is tested at the top of
nesp32 (its tests/test_nsf.py), against the firmware's own player. These are
the tools' own: the header, the titles, and a .jbs that decodes.
"""

import struct

import jbs
import nsf
import nsf2jbs
import pytest

INIT, PLAY = 0x8000, 0x8010


def make(init=b"\x60", play=b"\x60", *, songs=2, first=2, name=b"Game", artist=b"Composer",
         chips=0, load=0x8000):
    header = bytearray(nsf.HEADER)
    header[0:5] = nsf.MAGIC
    header[5] = 1
    header[6] = songs
    header[7] = first
    struct.pack_into("<HHH", header, 8, load, INIT, PLAY)
    header[0x0E:0x0E + len(name)] = name
    header[0x2E:0x2E + len(artist)] = artist
    struct.pack_into("<H", header, 0x6E, 16639)
    header[0x7B] = chips
    rom = bytearray(0x20)
    rom[INIT - 0x8000:INIT - 0x8000 + len(init)] = init
    rom[PLAY - 0x8000:PLAY - 0x8000 + len(play)] = play
    return bytes(header) + bytes(rom)


# LDA #$3F / STA $4000 / RTS, and INC $10 / LDA $10 / STA $4002 / LDA #8 / STA $4003 / RTS
NOTE_INIT = bytes([0xA9, 0x3F, 0x8D, 0x00, 0x40, 0x60])
NOTE_PLAY = bytes([0xE6, 0x10, 0xA5, 0x10, 0x8D, 0x02, 0x40, 0xA9, 0x08, 0x8D, 0x03, 0x40, 0x60])


def test_the_header_is_read():
    song = nsf.parse(make())
    assert (song.songs, song.first, song.name, song.artist) == (2, 1, "Game", "Composer")
    assert (song.load, song.init, song.play, song.speed) == (0x8000, INIT, PLAY, 16639)
    assert not song.banked


def test_a_cartridges_chips_are_named_in_the_refusal():
    with pytest.raises(nsf.NsfError) as error:
        nsf.parse(make(chips=0x01 | 0x10))
    assert error.value.why == nsf.CHIPS_NEEDED and str(error.value) == "needs VRC6, N163"


def test_a_title_is_the_game_and_the_track_or_its_number():
    song = nsf.parse(make())
    assert nsf2jbs.title_of(song, 2) == "Game - Track 3"
    assert nsf2jbs.title_of(song, 0, "Fever") == "Game - Fever"


def test_a_song_is_a_stream_that_decodes_to_its_frames():
    song_file, stats = nsf2jbs.make_track(nsf.parse(make(NOTE_INIT, NOTE_PLAY)), 0, "Game - A",
                                          90, 0)
    again = jbs.JbsFile.from_bytes(song_file.to_bytes())
    assert again.total_frames == 90 and again.loop_frame is None and again.title == "Game - A"
    frames, _ = jbs.decode(again.stream)
    assert frames[0] == [jbs.Control(jbs.CTRL_INIT), (0x15, 0x0F), (0x00, 0x3F)]
    assert frames[89] == [(0x02, 89), (0x03, 0x08)]
    assert not stats


def test_the_tool_writes_every_song(tmp_path):
    path = tmp_path / "game.nsf"
    path.write_bytes(make(NOTE_INIT, NOTE_PLAY, songs=3))
    assert nsf2jbs.main([str(path), "--all", "--seconds", "1", "--fade", "0",
                         "--out-dir", str(tmp_path)]) == 0
    made = sorted(item.name for item in tmp_path.glob("*.jbs"))
    assert made == ["game 01.jbs", "game 02.jbs", "game 03.jbs"]
    assert jbs.JbsFile.from_bytes((tmp_path / "game 02.jbs").read_bytes()).total_frames == 60


def test_the_tool_says_why_it_cannot_and_makes_nothing(tmp_path, capsys):
    path = tmp_path / "vrc6.nsf"
    path.write_bytes(make(chips=0x01))
    assert nsf2jbs.main([str(path)]) == 1
    assert "needs VRC6" in capsys.readouterr().err
    assert not list(tmp_path.glob("*.jbs"))


def test_the_tool_takes_the_playlist_beside_the_nsf(tmp_path):
    path = tmp_path / "game.nsf"
    path.write_bytes(make(NOTE_INIT, NOTE_PLAY, songs=3))
    (tmp_path / "game.m3u").write_bytes(b"# Game\ngame.nsf::NSF,3,Last,2,,1\n"
                                        b"game.nsf::NSF,1,First,0:00:01.5,,0:00:00\n")
    assert nsf2jbs.main([str(path), "--all", "--out-dir", str(tmp_path / "out")]) == 0
    first = jbs.JbsFile.from_bytes((tmp_path / "out" / "game 01.jbs").read_bytes())
    second = jbs.JbsFile.from_bytes((tmp_path / "out" / "game 02.jbs").read_bytes())
    assert (first.title, first.total_frames) == ("Game - Last", 120 + 60)
    assert (second.title, second.total_frames) == ("Game - First", 90)
    assert len(list((tmp_path / "out").glob("*.jbs"))) == 2


def test_a_track_with_no_length_is_the_tools_and_its_fade(tmp_path):
    path = tmp_path / "game.nsf"
    path.write_bytes(make(NOTE_INIT, NOTE_PLAY))
    assert nsf2jbs.main([str(path), "--song", "2", "--seconds", "2", "--fade", "1",
                         "-o", str(tmp_path / "two.jbs")]) == 0
    song = jbs.JbsFile.from_bytes((tmp_path / "two.jbs").read_bytes())
    assert song.title == "Game - Track 2" and song.total_frames == 120 + 60
