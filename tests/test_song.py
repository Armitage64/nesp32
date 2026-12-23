"""An MP3 file among the jukebox's tracks: its names and length from its tag
and first frame (mp3info.c), decoded as it plays (song.c), and sent as any
sampled sound is (juke.c). No console: the test takes the run and hears it.
"""

import struct

import nesp_proto as p
import pytest
from test_juke import (GO, LAST, ONE, ONE_STREAM, PAUSED, PLAY, PLAYING, WAIT, Deck, intro,
                       sample_levels)
from test_tuner import TONE, TONE_LEVEL, heard, tone_in

RATE_INDEX = 6                  # 7 cycles a bit
RATE = 255682 / 11
LEAD = b"\xff" * p.NESP_SOUND_LEAD
FRAME = 432                     # bytes of one of the tone's: 96 kbps, 32 kHz, 1152 samples
RECORD = bytes((0x80, 0x05, RATE_INDEX))


def synchsafe(value):
    return bytes(value >> shift & 0x7F for shift in (21, 14, 7, 0))


def tag(*fields, version=3, flags=0, extended=b"", padding=20):
    """An ID3v2 tag of (name, data) fields."""
    body = extended
    for name, data in fields:
        if version == 2:
            body += name + len(data).to_bytes(3, "big") + data
        else:
            size = synchsafe(len(data)) if version == 4 else struct.pack(">I", len(data))
            body += name + size + b"\0\0" + data
    body += bytes(padding)
    return b"ID3" + bytes((version, 0, flags)) + synchsafe(len(body)) + body


def names(stick, data, name=None):
    stick.add_track(data, name)
    return Deck(stick).names(0)


def to_the_song(deck, title=b"Tone"):
    """Play up to the song's record."""
    deck.press(PLAY)
    assert deck.pull(len(intro(title, 0)) + len(RECORD)).endswith(RECORD)
    return deck


def song_deck(stick, data=TONE, after=(ONE,), title=b"Tone"):
    """A deck with a song and what follows it, played up to its record."""
    stick.add_track(data, title.decode() + ".mp3")
    return to_the_song(Deck(stick, after), title)


def whole(stick, **options):
    deck = song_deck(stick, **options)
    deck.wait(50)
    assert deck.sound(RATE_INDEX) == GO
    stick.line.room = 100       # a UART that fills, as the ring may run dry
    sent = deck.hear(6000)
    stick.line.room = None
    assert sent.startswith(LEAD) and sent.endswith(LAST)
    return deck, sent[len(LEAD):-1]


# --- what the file says of itself -------------------------------------------------

LATIN = (b"TPE1", b"\0Bj\xf6rk"), (b"TIT2", b"\0Army of Me")
PICTURE = (b"APIC", b"\0image/jpeg\0\3\0" + b"\xff\xfb\x90\x00" * 50000)


@pytest.mark.parametrize("data", [
    tag(*LATIN),
    tag(PICTURE, *LATIN),                               # the picture first, passed over
    tag(*LATIN, version=4),
    tag((b"TP1", b"\0Bj\xf6rk"), (b"TT2", b"\0Army of Me\0"), version=2),
    tag((b"TPE1", b"\3Bj\xc3\xb6rk"), (b"TIT2", b"\3Army of Me"), version=4),
    tag((b"TPE1", b"\1" + "\ufeffBj\u00f6rk".encode("utf-16-le")),
        (b"TIT2", b"\1" + "\ufeffArmy of Me".encode("utf-16-be"))),
    tag(*LATIN, flags=0x40, extended=struct.pack(">I", 6) + bytes(6)),
    tag(*LATIN, version=4, flags=0x40, extended=synchsafe(6) + b"\1\0"),
], ids=["2.3", "picture", "2.4", "2.2", "utf-8", "utf-16", "2.3-extended", "2.4-extended"])
def test_the_names_are_the_tags(stick, data):
    assert names(stick, data + TONE) == ("Bjork", "Army of Me")


def test_a_title_with_no_artist_is_a_tracks_name(stick):
    assert names(stick, tag((b"TIT2", b"\0Alone")) + TONE) == ("", "Alone")


def test_with_no_tag_the_name_is_the_files(stick):
    assert names(stick, TONE, "The Band - A Song.mp3") == ("The Band", "A Song")


@pytest.mark.parametrize("data", [
    b"", b"ID3", tag(*LATIN), tag(*LATIN)[:25], b"\xff\xfb" * 3000, bytes(9000),
    b"RIFF" + bytes(8000),
    b"ID3\3\0\0\x7f\x7f\x7f\x7f" + TONE,                # a tag longer than the file
], ids=["empty", "short", "only-a-tag", "cut", "no-frames", "zeros", "riff", "long-tag"])
def test_what_is_not_an_mp3_is_passed_over(stick, data):
    stick.add_track(data, "a.mp3")
    deck = Deck(stick, (ONE,))
    deck.press(PLAY)
    assert deck.pull(len(ONE_STREAM)).startswith(ONE_STREAM)


@pytest.mark.parametrize("part", range(12))
def test_a_damaged_tag_does_no_harm(stick, part):
    """Every byte of a tag at its most, and the file cut short at it."""
    good = tag(*LATIN) + TONE[:2 * FRAME]
    places = range(part, len(tag(*LATIN)), 12)
    stick.add_track(ONE)
    for at in places:
        stick.add_track(good[:at] + b"\xff" + good[at + 1:], "x.mp3")
        stick.add_track(good[:at], "x.mp3")
    deck = Deck(stick)
    for index in range(2 * len(places) + 1):
        deck.listing(index)                             # asks, and tick looks
        deck.listing(index)
    assert deck.names(0) == ("Game", "First")


def test_the_length_is_the_bit_rates(stick):
    deck = song_deck(stick, tag(PICTURE) + TONE)
    assert deck.music.startswith(intro(b"Tone", int(len(TONE) / 12000 * 60)))


def test_the_length_of_a_variable_bit_rate_is_the_encoders_count(stick):
    count = 125 * 32000 // 1152
    note = TONE[:4] + bytes(32) + b"Xing" + struct.pack(">II", 1, count)
    deck = song_deck(stick, note.ljust(FRAME, b"\0") + TONE)
    assert deck.music.startswith(intro(b"Tone", count * 1152 * 60 // 32000))


# --- how it plays -------------------------------------------------------------------

def test_what_the_console_plays_is_the_whole_of_the_tone(stick):
    deck, sent = whole(stick)
    assert stick.line.rates == [7, p.NESP_PERIOD]
    # All of it, by the frames there are, and the fade to the DAC's rest.
    assert abs(len(sent) / RATE - (len(TONE) // FRAME * 1152 / 32000 + 0.02)) < 0.04
    level, noise = tone_in(heard(sent)[int(RATE):int(3 * RATE)], rate=RATE)
    assert abs(level - TONE_LEVEL) < 0.01 and noise < 0.01
    levels = sample_levels(sent)
    assert levels[0] == 0 and levels[-1] == 0
    assert all(abs(a - b) < 40 for a, b in zip(levels, levels[1:]))      # no click
    # And then the music after it, in a new epoch.
    assert deck.pull(100) == ONE_STREAM[:len(deck.music)]


def test_on_a_pal_console_it_is_decoded_at_its_rate(stick):
    stick.region = p.NESP_REGION_PAL
    _, sent = whole(stick)
    rate = ((p.NESP_PAL_CPU_HZ + 3) // 7) / 11
    level, noise = tone_in(heard(sent)[int(rate):int(3 * rate)], rate=rate)
    assert abs(level - TONE_LEVEL) < 0.01 and noise < 0.01


def test_the_console_waits_until_enough_is_decoded(stick):
    stick.hold_work()
    deck = song_deck(stick)
    for _ in range(5):
        assert deck.sound(RATE_INDEX) == WAIT
    stick.hold_work(False)
    deck.wait(50)
    assert deck.sound(RATE_INDEX) == GO


def test_a_decoder_that_falls_behind_holds_the_dac_and_loses_nothing(stick):
    """The tone again and again, longer than the ring holds: with the
    decoder stopped the ring runs dry, and when it goes on so does the song,
    from the sample it was at."""
    line = stick.line
    deck = song_deck(stick, TONE[:len(TONE) // FRAME * FRAME] * 4)
    deck.wait(50)
    assert deck.sound(RATE_INDEX) == GO
    stick.hold_work()
    line.room = 100                             # faster than a console, for the test's sake
    line.sent.clear()
    deck.wait(p.NESP_RAW_START_MS + 3500)
    held = bytes(line.sent)[len(LEAD):]
    assert set(held[-5000:]) == {held[-1]}
    at = len(held)
    while held[at - 1] == held[-1]:
        at -= 1
    stick.hold_work(False)
    deck.wait(3500)
    sent = bytes(line.sent)[len(LEAD):-1]
    go_on = next(n for n in range(at, len(sent)) if sent[n] != held[-1])
    joined = sent[:at + 1] + sent[go_on:]
    level, noise = tone_in(heard(joined)[at - 5000:at + 5000], rate=RATE)
    assert abs(level - TONE_LEVEL) < 0.01 and noise < 0.02


def leave(deck, after):
    """The console takes GO, and leaves the song this many ms in."""
    line = deck.stick.line
    line.room = 23
    assert deck.sound(RATE_INDEX) == GO
    line.sent.clear()
    deck.wait(p.NESP_RAW_START_MS + after)
    assert deck.stick.feed(b"\xfc" * p.NESP_SOUND_SAY) == b""
    deck.wait(40)
    line.room = None


def test_a_song_left_goes_on_from_where_it_was(stick):
    _, wanted = whole(stick, after=())
    deck = to_the_song(Deck(stick))
    deck.wait(50)
    at = 0
    for after in (300, 1200):
        leave(deck, after)
        assert deck.ask() == b"" and deck.state == PAUSED
        assert deck.sound(RATE_INDEX) == WAIT
        deck.wait(500)
        assert deck.press(PLAY) == PLAYING
        deck.ask()
        at += after * RATE / 1000
    assert deck.sound(RATE_INDEX) == GO
    rest = deck.hear(6000)[len(LEAD):-1]
    ramp = int(RATE / 50)
    assert abs(len(wanted) - len(rest) - at) < 0.02 * RATE
    assert rest[ramp:] == wanted[len(wanted) - len(rest) + ramp:]
    assert sample_levels(rest[:1]) == [0]


def test_a_song_longer_than_the_ring_plays_whole(stick):
    """Twenty seconds, twice round the ring, the file read as it goes."""
    frames = len(TONE) // FRAME
    deck = song_deck(stick, TONE[:frames * FRAME] * 5)
    deck.wait(50)
    reads = stick.track_reads
    assert deck.sound(RATE_INDEX) == GO
    stick.line.room = 100
    stick.line.sent.clear()
    deck.wait(p.NESP_RAW_START_MS + 6000)
    assert stick.line.sent[-1:] == LAST
    sent = bytes(stick.line.sent)[len(LEAD):-1]
    assert abs(len(sent) / RATE - (5 * frames * 1152 / 32000 + 0.02)) < 0.04
    assert stick.track_reads > reads + 100
    level, noise = tone_in(heard(sent)[int(17 * RATE):int(18 * RATE)], rate=RATE)
    assert abs(level - TONE_LEVEL) < 0.01 and noise < 0.01


def test_a_song_alone_repeats_the_same_each_time(stick):
    deck = song_deck(stick, after=())
    sent = []
    for _ in range(3):
        deck.wait(50)
        assert deck.sound(RATE_INDEX) == GO
        sent.append(deck.hear(6000))
        assert deck.pull(len(intro(b"Tone", 0)) + len(RECORD)).endswith(RECORD)
    assert sent[0] == sent[1] == sent[2]


def test_with_less_memory_a_smaller_ring_does(stick):
    stick.alloc_most(100 * 1024)
    _, sent = whole(stick)
    assert abs(len(sent) / RATE - 4.1) < 0.1


def test_with_no_memory_the_song_is_passed_over(stick):
    stick.alloc_most(40 * 1024)
    stick.add_track(TONE, "a.mp3")
    deck = Deck(stick, (ONE,))
    deck.press(PLAY)
    assert deck.pull(len(ONE_STREAM)).startswith(ONE_STREAM)


def test_another_rom_takes_its_memory_back(stick):
    before = stick.allocated
    whole(stick)
    assert stick.allocated > before
    assert stick.hello(app=b"SETP", services=(p.NESP_SVC_SYS,)).ok
    assert stick.allocated == before
