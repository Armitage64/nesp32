"""JUKE's search of Zophar's Domain: SEARCH, OPEN and BACK, and a game's
tracks played, over the service as a console asks for them.

The test is the console (test_juke's Deck), the clock and the Internet
(test_zophar's pages, made up in the shape of Zophar's, not theirs). A
game's NSF is written here in assembly, as test_nsf's are; the hal makes
its tracks as they play, held or let go by the test.
"""

import struct

import nesp
import nesp_proto as p
import pytest
from test_juke import JUKE, ONE, PLAYING, STOPPED, THREE, TWO, Deck, intro
from test_nsf import make
from test_zophar import GAMES, SITE, ZIP_HOST, answer, game_page, nsf_file, search_page, zip_of

SEARCH, OPEN, BACK = p.NESP_JUKE_SEARCH, p.NESP_JUKE_OPEN, p.NESP_JUKE_BACK
IDLE, BUSY, DONE, FAILED = p.NESP_FIND_IDLE, p.NESP_FIND_BUSY, p.NESP_FIND_DONE, p.NESP_FIND_FAILED
FILES, RESULTS, GAME = p.NESP_LIST_FILES, p.NESP_LIST_RESULTS, p.NESP_LIST_GAME
WHY = p.NESP_JUKE_WHY


def tune(songs=3):
    """An NSF whose song n holds a note of pulse 1 at a pitch of its own,
    for as long as it is played."""
    init = ("STA $10", "LDA #$01", "STA $4015", "LDA #$BF", "STA $4000", "LDA $10",
            "ASL", "ASL", "ASL", "ASL", "ORA #$0F", "STA $4002", "LDA #$01", "STA $4003",
            "RTS")
    return make(init=init, play=("RTS",), songs=songs, name=b"Tune")


def playlist(*lines):
    return "\n".join(lines).encode()


TUNE = tune()
M3U = playlist("Tune.nsf::NSF,1,First,0:00:02,,0:00:01",
               "Tune.nsf::NSF,3,Third,0:00:01,,",
               "Tune.nsf::NSF,2,,0:00:03,,0:00:00")
# The game's tracks as the menu has them, and as made: (song, title, length, fade).
TRACKS = [(0, "First", 2000, 1000), (2, "Third", 1000, None), (1, "", 3000, 0)]


def frames(ms, otherwise):
    return nesp.nsf_frames_of(otherwise if ms is None else ms)


def made_track(index, game="Dr. Mario"):
    """The .jbs file of a game's track, as nsf.c makes it whole."""
    song, title, length, fade = TRACKS[index]
    title = "%s - %s" % (game, title or "Track %d" % (song + 1))
    data, why = nesp.nsf_to_jbs(TUNE, song, frames(length, 150000), frames(fade, 3000), title)
    assert why == "ok"
    return data


def stream_of(data):
    """What JUKE sends of a .jbs file: its names and length, then its stream."""
    total, length, title_len = struct.unpack_from("<I", data, 8)[0], \
        struct.unpack_from("<I", data, 20)[0], data[24]
    title = data[25:25 + title_len]
    return intro(title, total) + data[25 + title_len:25 + title_len + length]


class Finder(Deck):
    """The console's side, with the search's requests besides the music's."""

    def find(self, op, payload):
        reply = self.stick.ask(JUKE, op, bytes(payload))
        self.wait()
        assert reply.ok, reply.status
        state, id_ = reply.payload[0], reply.payload[1]
        why = None
        if state == FAILED:
            assert len(reply.payload) == 2 + WHY
            why = reply.payload[2:].decode().rstrip()
        else:
            assert len(reply.payload) == 2
        return state, id_, why

    def search(self, id_, words):
        return self.find(SEARCH, bytes((id_,)) + words.encode())

    def open(self, id_, index):
        return self.find(OPEN, (id_, index))

    def back(self):
        reply = self.stick.ask(JUKE, BACK)
        self.wait()
        assert reply.ok and len(reply.payload) == 1
        return reply.payload[0]

    def menu(self):
        """(which list, how many, the current row)."""
        state, count, current, _ = self.listing(0xFF)
        return state & p.NESP_LIST_BITS, count, current


@pytest.fixture
def finder(stick):
    stick.set_wifi(p.NESP_WIFI_JOINED, address=(10, 0, 0, 2))
    return Finder(stick, (ONE, TWO, THREE))


def found(finder, games=GAMES, id_=1, words="mario"):
    """A search, answered with these games."""
    assert finder.search(id_, words) == (BUSY, id_, None)
    answer(finder.stick, search_page(games))
    finder.wait()
    return finder.search(id_, words)


def opened(finder, index=0, data=None, id_=1):
    """A game of the results opened: its page, then its zip."""
    if data is None:
        data = zip_of([("Tune.nsf", TUNE), ("Tune.m3u", M3U)])
    assert finder.open(id_, index) == (BUSY, id_, None)
    assert finder.stick.fetch_url == SITE + "/music/nintendo-nes-nsf/" + GAMES[index][0]
    answer(finder.stick, game_page(GAMES[index][0], "Game", ["A", "B", "C"]))
    finder.wait()
    assert finder.stick.fetch_url.startswith(ZIP_HOST)
    answer(finder.stick, data, length=len(data))
    finder.wait()
    return finder.open(id_, index)


# --- the search ----------------------------------------------------------------------

def test_a_search_asks_zophars_and_its_results_are_the_menu(finder):
    assert finder.search(1, "dr mario") == (BUSY, 1, None)
    assert finder.stick.fetch_url == SITE + "/music/search?search=dr+mario&search_consoleid=1"
    assert finder.menu() == (FILES, 3, 0)          # until the results are in
    answer(finder.stick, search_page(GAMES))
    assert finder.search(1, "dr mario") == (DONE, 1, None)
    assert finder.menu() == (RESULTS, 4, 0)
    assert [finder.names(index) for index in range(4)] == [
        ("Dr. Mario", "1990 Nintendo"), ("Mega Man 2", "1988 Capcom"),
        ("AD&D Heroes of the Lance", "1991 SSI"), ("Ninja Jajamaru-kun ? Caf?", "1985 Jaleco")]


def test_a_game_listed_again_under_its_name_is_numbered(finder):
    """Zophar's has Metroid twice, the NES's and the Famicom Disk System's,
    alike in every column."""
    long = "A" * 30
    games = [("metroid", "Metroid", "", "1986", "Nintendo R&D1"),
             ("metroid-1986", "Metroid", "", "1986", "Nintendo R&D1"),
             ("other", "Other", "", "1990", "X"),
             ("metroid-3", "Metroid", "", "1986", "Nintendo R&D1"),
             ("long", long, "", "", ""), ("long-2", long, "", "", "")]
    assert found(finder, games=games)[0] == DONE
    assert [finder.names(index)[0] for index in range(6)] == [
        "Metroid", "Metroid (2)", "Other", "Metroid (3)", long[:28], long[:24] + " (2)"]
    assert finder.names(1)[1] == "1986 Nintendo R&D1"


def test_a_search_asked_again_is_only_how_it_is_going(finder):
    finder.search(1, "mario")
    fetches = finder.stick.fetches
    for _ in range(5):
        assert finder.search(1, "mario") == (BUSY, 1, None)
    assert finder.stick.fetches == fetches
    answer(finder.stick, search_page(GAMES))
    assert finder.search(1, "mario")[0] == DONE
    assert finder.search(2, "mario") == (BUSY, 2, None)    # a new id is a new search
    assert finder.stick.fetches == fetches + 1


def test_results_a_console_gave_up_on_are_not_the_menu_until_it_asks(finder):
    """The console asked, then left the search screen with Select: the
    results come, and its menu stays the files until it asks again."""
    finder.search(1, "mario")
    answer(finder.stick, search_page(GAMES))
    finder.wait(50)
    assert finder.menu() == (FILES, 3, 0)
    assert finder.search(1, "mario") == (DONE, 1, None)
    assert finder.menu() == (RESULTS, 4, 0)


def test_a_search_that_finds_nothing_says_so_and_the_menu_stays(finder):
    assert found(finder, games=[]) == (FAILED, 1, "NOTHING FOUND")
    assert finder.menu() == (FILES, 3, 0)


def test_a_search_with_no_wi_fi_says_so_at_once(stick):
    finder = Finder(stick, (ONE,))
    assert finder.search(1, "mario") == (FAILED, 1, "THE NESP32 HAS NO WI-FI")


def test_a_search_the_site_turns_away_says_what_it_said(finder):
    finder.search(1, "mario")
    answer(finder.stick, "busy", status=503)
    assert finder.search(1, "mario") == (FAILED, 1, "THE SITE SAID 503")


@pytest.mark.parametrize("payload", [b"", b"\x01", b"\x01" + b"x" * 31])
def test_a_search_of_no_words_or_too_many_is_refused(finder, payload):
    assert finder.stick.ask(JUKE, SEARCH, payload).status == p.NESP_ST_BAD_ARG


def test_the_music_stops_when_the_results_come(finder):
    finder.press(p.NESP_PRESS_PLAY)
    finder.pull(50)
    assert finder.state == PLAYING
    found(finder)
    finder.ask()
    assert finder.state == STOPPED
    assert finder.press(p.NESP_PRESS_PLAY) == STOPPED      # the results do not play


# --- a game opened -------------------------------------------------------------------

def test_a_game_opened_is_its_tracks_on_the_menu(finder):
    found(finder)
    assert opened(finder) == (DONE, 1, None)
    assert finder.menu() == (GAME, 3, 0)
    assert [finder.names(index) for index in range(3)] == [
        ("Dr. Mario", "First"), ("Dr. Mario", "Third"), ("Dr. Mario", "Track 2")]
    assert finder.stick.make_begins == 0               # nothing is made until it plays


def test_a_game_s_track_plays_as_nsf_c_makes_it(finder):
    found(finder)
    opened(finder)
    assert finder.choose(1) == PLAYING
    want = stream_of(made_track(1))
    assert finder.pull(len(want))[:len(want)] == want
    assert finder.stick.make_begins <= 2                # it and the next, read ahead


def test_the_tracks_play_one_after_another_and_round_again(finder):
    found(finder)
    opened(finder)
    finder.choose(0)
    want = b"".join(stream_of(made_track(index)) for index in (0, 1, 2, 0))
    assert finder.pull(len(want))[:len(want)] == want
    assert finder.stick.make_begins <= 5                # a track at a time, read ahead


def test_a_game_of_one_track_goes_round_and_plays_it_again(finder):
    """The track is read again once it is all made, and its length known:
    its header still says it is not, and it is opened all the same."""
    found(finder)
    opened(finder, data=zip_of([("Tune.nsf", TUNE),
                                ("Tune.m3u", playlist("Tune.nsf::NSF,1,First,0:00:02,,0:00:01"))]))
    finder.choose(0)
    once = stream_of(made_track(0))
    assert finder.pull(3 * len(once))[:3 * len(once)] == once * 3
    assert finder.stick.make_begins == 1                # made again from its start, not begun


def test_a_track_waits_for_its_first_pass(finder):
    found(finder)
    opened(finder)
    finder.stick.make_frames(held=True)
    finder.choose(0)
    for _ in range(20):
        assert finder.ask() == b""
    assert finder.state == PLAYING and finder.stick.make_state == "busy"
    finder.stick.make_frames(held=False)
    want = stream_of(made_track(0))
    assert finder.pull(len(want))[:len(want)] == want


def test_a_track_made_a_frame_at_a_time_is_the_same(finder):
    found(finder)
    opened(finder)
    finder.stick.make_frames(1)
    finder.choose(2)
    want = stream_of(made_track(2))
    assert finder.pull(len(want))[:len(want)] == want


def test_next_and_previous_go_through_the_game_s_tracks(finder):
    found(finder)
    opened(finder)
    finder.choose(0)
    finder.stick.make_frames(held=True)     # so that it is not read past at once
    finder.press(p.NESP_PRESS_PREVIOUS)
    assert finder.menu() == (GAME, 3, 2)
    finder.stick.make_frames(held=False)
    want = stream_of(made_track(2))
    assert finder.pull(len(want))[:len(want)] == want


def test_a_game_with_no_playlist_has_every_song_named_by_its_page(finder):
    found(finder)
    assert opened(finder, data=zip_of([("Tune.nsf", TUNE)])) == (DONE, 1, None)
    assert [finder.names(index) for index in range(3)] == [
        ("Dr. Mario", "A"), ("Dr. Mario", "B"), ("Dr. Mario", "C")]


def test_a_game_for_a_cartridges_chip_says_so_and_the_results_stay(finder):
    found(finder)
    data = zip_of([("Game.nsf", nsf_file(chips=1))])
    assert opened(finder, data=data) == (FAILED, 1, "NEEDS VRC6")
    assert finder.menu() == (RESULTS, 4, 0)


def test_a_song_that_cannot_be_played_is_passed_over(finder):
    bad = make(init=("JMP $8000",), songs=1)           # INIT never returns
    found(finder)
    opened(finder, data=zip_of([("Tune.nsf", bad)]))
    assert finder.choose(0) == PLAYING
    for _ in range(10):
        finder.ask()
    assert finder.state == STOPPED                       # none of them could


def test_open_asked_again_is_only_how_it_is_going(finder):
    found(finder)
    finder.open(1, 0)
    fetches = finder.stick.fetches
    for _ in range(3):
        assert finder.open(1, 0) == (BUSY, 1, None)
    assert finder.stick.fetches == fetches


def test_open_with_no_results_or_past_them_is_no_game(finder):
    assert finder.open(1, 0) == (FAILED, 1, "NO SUCH GAME")
    found(finder)
    assert finder.open(1, 4) == (FAILED, 1, "NO SUCH GAME")


# --- back ----------------------------------------------------------------------------

def test_back_goes_from_the_game_to_the_results_to_the_files(finder):
    finder.choose(2)
    finder.press(p.NESP_PRESS_STOP)
    found(finder)
    opened(finder, index=1)
    finder.choose(0)
    finder.pull(40)
    assert finder.back() == RESULTS
    finder.ask()
    assert finder.state == STOPPED
    assert finder.menu() == (RESULTS, 4, 1)               # at the game it opened
    assert finder.back() == FILES
    assert finder.menu() == (FILES, 3, 2)                 # at the track it was at
    assert finder.back() == FILES


def test_the_game_opened_again_is_not_fetched_again(finder):
    found(finder)
    opened(finder)
    fetches = finder.stick.fetches
    finder.back()
    assert finder.open(2, 0) == (DONE, 2, None)
    assert finder.stick.fetches == fetches and finder.menu() == (GAME, 3, 0)


def test_another_game_opened_lets_the_last_go(finder):
    found(finder)
    opened(finder)
    finder.choose(0)
    finder.pull(20)
    allocated = finder.stick.allocated
    finder.back()
    assert opened(finder, index=1, id_=2) == (DONE, 2, None)
    assert finder.stick.make_stops >= 1
    assert finder.stick.allocated == allocated


def test_a_hello_lets_go_of_everything_found(finder):
    found(finder)
    opened(finder)
    finder.choose(0)
    finder.pull(20)
    finder.hello()
    assert finder.stick.allocated == 0
    assert finder.menu() == (FILES, 3, 0)
    assert finder.stick.make_state == "idle"


def test_a_request_of_the_wrong_length_is_refused(finder):
    assert finder.stick.ask(JUKE, BACK, b"\x00").status == p.NESP_ST_BAD_ARG
    assert finder.stick.ask(JUKE, OPEN, b"\x01").status == p.NESP_ST_BAD_ARG


def test_the_files_play_as_before_after_a_game(finder):
    found(finder)
    opened(finder)
    finder.choose(0)
    finder.pull(30)
    finder.back()
    finder.back()
    finder.choose(0)
    want = intro(b"Game - First", 600)
    assert finder.pull(len(want))[:len(want)] == want
