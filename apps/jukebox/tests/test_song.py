"""An MP3 file on the way to the console and through it: the tools that
hand it on, and the link ROM playing one from nesp32's own firmware, which
decodes it, over the simulated line. What the decoding itself comes to is
nesp32's to test (its tests/test_song.py).
"""

import os

import nesp_proto as p
import pytest

import pack_tracks
import pcm
import shrink_mp3
from linked import jbs_file, press, short_track, start, wait_for
from link_harness import LinkConsole
from nes_harness import PAD_A
from test_sound import pause_under_way

HERE = os.path.dirname(os.path.abspath(__file__))
with open(os.path.join(HERE, "..", "..", "..", "tests", "fixtures", "tone_1khz.mp3"),
          "rb") as _handle:
    TONE = _handle.read()       # 1 kHz, 4 s, 96 kbps at 32 kHz: 36 ms a frame of 432 bytes
SHORT = TONE[:432 * 30]         # a second of it
RATE = pcm.sample_rate(7)


# --- the console ----------------------------------------------------------------------

def console(link_rom, tracks, **options):
    machine = LinkConsole(*link_rom, tracks=tracks, loops=1, repeat=False, **options)
    machine.level_log = []
    start(machine)
    return machine


def runs(machine):
    return [period for _, period in machine.port.rates]


def played(machine):
    return [level & 0x7F for _, level in machine.level_log]


def tone_is_whole(levels):
    """A 1 kHz tone with nothing missed or doubled: it rises through its
    middle every 23.2 samples, to within the sample either side."""
    rises = [at for at in range(1, len(levels)) if levels[at - 1] < 60 <= levels[at]]
    gaps = [b - a for a, b in zip(rises, rises[1:])]
    return len(rises) > 100 and all(22 <= gap <= 25 for gap in gaps)


def test_the_rom_plays_an_mp3_between_two_tracks_of_music(link_rom):
    music = jbs_file(short_track(), "Demo - One")
    machine = console(link_rom, [music, SHORT, music])
    wait_for(machine, lambda: len(runs(machine)) == 2)
    before = len(machine.played_frames())
    machine.run(60)
    assert runs(machine) == [7, p.NESP_PERIOD]
    levels = played(machine)
    assert abs(len(levels) / RATE - 30 * 0.036) < 0.08
    middle = levels[len(levels) // 5:-len(levels) // 5]
    assert tone_is_whole(middle)
    assert levels[-1] == 0
    assert len(machine.played_frames()) > before            # and the music went on
    assert machine.word("link_failed") == 0 and machine.word("underruns") == 0


def test_a_pauses_an_mp3_and_a_again_plays_the_rest(link_rom):
    machine = console(link_rom, [SHORT])
    pause_under_way(machine, after=8000)
    wait_for(machine, lambda: machine.byte("paused"), limit=30)
    first = len(machine.level_log)
    assert 5000 < first < 8500          # what was sent, less what the UART still held
    machine.run(30)
    assert len(runs(machine)) == 2
    machine.level_log = []
    press(machine, PAD_A)
    wait_for(machine, lambda: len(runs(machine)) == 4)
    rest = played(machine)
    assert abs((first + len(rest)) / RATE - 30 * 0.036) < 0.15
    assert tone_is_whole(rest[len(rest) // 5:-len(rest) // 5])


# --- the tools --------------------------------------------------------------------------

def test_an_mp3_is_packed_as_it_is_with_a_name_if_it_has_none(tmp_path):
    (tmp_path / "in").mkdir()
    tagged = b"ID3\3\0\0\0\0\0\x0f" + b"TIT2\0\0\0\5\0\0\0Name" + TONE
    (tmp_path / "in" / "a.mp3").write_bytes(tagged)
    (tmp_path / "in" / "Band - Song.mp3").write_bytes(TONE)
    (tmp_path / "in" / "c.mp3").write_bytes(b"not one")
    out = tmp_path / "out"
    out.mkdir()
    (out / "09.mp3").write_bytes(b"from an earlier run")
    written = pack_tracks.pack([str(tmp_path / "in")], str(out))
    assert [name for name, _, _ in written] == ["00.mp3", "01.mp3"]
    assert sorted(os.listdir(out)) == ["00.mp3", "01.mp3"]
    named = (out / "00.mp3").read_bytes()
    assert named.endswith(TONE) and named[:3] == b"ID3" and b"TIT2" in named
    assert (out / "01.mp3").read_bytes() == tagged


def test_a_tag_with_no_title_is_replaced_by_one_with_the_files_name(tmp_path):
    """ffmpeg's tag for a file with no names says only what made it."""
    made_by = b"TSSE\0\0\0\x0f\0\0\3Lavf63.16.100\0" + bytes(10)
    source = tmp_path / "Band - Song.mp3"
    source.write_bytes(b"ID3\4\0\0\0\0\0" + bytes((len(made_by),)) + made_by + TONE)
    title, data = pack_tracks.load_mp3(str(source))
    assert title == "Band - Song"
    assert data.startswith(b"ID3") and data.count(b"ID3") == 1
    assert b"\3Band - Song" in data[:40] and data.endswith(TONE) and b"TSSE" not in data


def test_the_nesp32_reads_the_name_a_packed_mp3_was_given(tmp_path, link_rom):
    (tmp_path / "Band - Song.mp3").write_bytes(SHORT)
    pack_tracks.pack([str(tmp_path / "Band - Song.mp3")], str(tmp_path / "out"))
    machine = console(link_rom, [(tmp_path / "out" / "00.mp3").read_bytes()])
    assert machine.stick.shown(0) == "1/1 Band - Song"


def test_shrinking_takes_whichever_encoder_there_is(tmp_path):
    def has(*programs):
        return lambda name: "/bin/" + name if name in programs else None

    ffmpeg = shrink_mp3.commands("a.wav", "b.mp3", "/s", 48, "Band - Song", has("ffmpeg", "lame"))
    assert len(ffmpeg) == 1 and "title=Song" in ffmpeg[0] and "artist=Band" in ffmpeg[0]
    assert "48k" in ffmpeg[0] and "24000" in ffmpeg[0]
    decode, encode = shrink_mp3.commands("x/Tune.mp3", "b.mp3", "/s", 64, None,
                                         has("lame", "afconvert"))
    assert decode[0] == "afconvert" and encode[0] == "lame" and "Tune" in encode
    assert shrink_mp3.commands("a", "b", "/s", 48, None, has("lame")) is None
    source = tmp_path / "a.mp3"
    source.write_bytes(TONE)
    with pytest.raises(ValueError):
        shrink_mp3.shrink(str(source), str(source))
    with pytest.raises(ValueError):
        shrink_mp3.shrink(str(source), str(tmp_path / "b.mp3"), which=has())
