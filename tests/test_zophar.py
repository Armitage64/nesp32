"""The firmware's Zophar's Domain (zophar.c): a search for a game's music
among the NES's, and a game opened, its page read for its zip and its zip
for its NSF and its tracks.

The pages here are made up, in the shape of Zophar's (looked at on
2026-11-28), not Zophar's own, which are theirs. tools/zophar_probe.py runs
the same code against the real site, by hand, to see that the shape still
holds. The test is the Internet: it says what each fetch's reply is.
"""

import io
import random
import struct
import zipfile

import nesp
import nesp_proto as p
import pytest

SITE = "https://www.zophar.net"
ZIP_HOST = "https://fi.zophar.net/soundfiles/nintendo-nes-nsf"


# --- pages in Zophar's shape --------------------------------------------------------

def search_page(games, other=""):
    """A page of results: games are (slug, title, alternative, year, developer)."""
    rows = "".join(
        '\t<tr class="regularrow%s">\n'
        '\t\t<td class="image"><a href="/music/nintendo-nes-nsf/%s"><img src="x.jpg" alt="%s">'
        '</a></td>\n'
        '\t\t<td class="name"><a href="/music/nintendo-nes-nsf/%s">%s</a><br>'
        '<span class="alternative_names">%s</span></td>      \n'
        '\t\t<td class="console">Nintendo NES (NSF)</td>\n'
        '\t\t<td class="year">%s</td>\n'
        '\t\t<td class="developer">%s</td>  \n'
        '\t</tr>\n' % ("_image" if index % 2 else "", slug, title, slug, title, alternative,
                       year, developer)
        for index, (slug, title, alternative, year, developer) in enumerate(games))
    return ('<html><head><script>if (a < b) { x = "<td class=\\"name\\">"; }</script>'
            '<style>td { color: red }</style></head><body>\n'
            '<ul><li><a href="/music/nintendo-nes-nsf">NES</a></li></ul>\n'
            '<!-- <table id="gamelist"><tr><td class="name"><a href="/music/nintendo-nes-nsf/x">'
            'Hidden</a></td></tr></table> -->\n'
            '%s<p class="found_stats">Found %d games with 9 tracks!</p>\n'
            '<table id="gamelist">\n<tr class="headerrow">\n\t<td class="image">&nbsp;</td>\n'
            '\t<td class="name">Name</td>\n\t<td class="console">Console</td>\n'
            '\t<td class="year">Year</td>\n\t<td class="developer">Developer</td>\n</tr>\n'
            '%s</table>\n</body></html>' % (other, len(games), rows))


def game_page(slug, name, tracks, sfx=(), emu=True, mp3=True):
    """A game's page: its zips' links, and its tracks, then its sound effects."""
    links = ""
    if mp3:
        links += ('<a href="%s/%s/abcdefgh/%s%%20%%28MP3%%29.zophar.zip">MP3</a>\n'
                  % (ZIP_HOST, slug, name))
    if emu:
        links += ('<a href="%s/%s/%s%%20%%28EMU%%29.zophar.zip">Original music files</a>\n'
                  % (ZIP_HOST, slug, name))
    rows = ""
    for index, track in enumerate(list(tracks) + list(sfx)):
        rows += ('\t\t<tr class="regularrow%s">\n\t\t\t<td class="number">%d.</td>\n'
                 '\t\t\t<td class="name">%s</td>      \n\t\t\t<td class="length">3:00</td>\n'
                 '\t\t</tr>\n' % (" trackrow" if index < len(tracks) else "", index + 1, track))
    return ('<html><head><script>$("#tracklist tr").click(function () { if (i < n) {} });'
            '</script></head><body><h2>%s</h2>\n%s<table id="tracklist">\n%s</table>\n'
            '</body></html>' % (name, links, rows))


def nsf_file(songs=3, chips=0, name=b"Game"):
    header = bytearray(0x80)
    header[0:5] = b"NESM\x1a"
    header[5], header[6], header[7] = 1, songs, 1
    struct.pack_into("<HHH", header, 8, 0x8000, 0x8000, 0x8000)
    header[0x0E:0x0E + len(name)] = name
    struct.pack_into("<H", header, 0x6E, 16639)
    header[0x7B] = chips
    return bytes(header) + b"\x60" * 16


def zip_of(files, stored=()):
    out = io.BytesIO()
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as archive:
        for name, data in files:
            archive.writestr(zipfile.ZipInfo(name), data,
                             zipfile.ZIP_STORED if name in stored else zipfile.ZIP_DEFLATED)
    return out.getvalue()


GAMES = [("dr-mario", "Dr. Mario", "", "1990", "Nintendo"),
         ("mega-man-2", "Mega Man 2", "RockMan 2 - Dr. Wily no Nazo", "1988", "Capcom"),
         ("add-heroes-of-the-lance", "AD&amp;D Heroes of the Lance", "", "1991", "SSI"),
         ("ninja-jajamaru", "Ninja J&#x61;jamaru-kun &#8211; Caf\xc3\xa9", "", "1985", "Jaleco")]
WANT = [("dr-mario", "Dr. Mario", "1990", "Nintendo"),
        ("mega-man-2", "Mega Man 2", "1988", "Capcom"),
        ("add-heroes-of-the-lance", "AD&D Heroes of the Lance", "1991", "SSI"),
        ("ninja-jajamaru", "Ninja Jajamaru-kun ? Caf?", "1985", "Jaleco")]


# --- reading a page -----------------------------------------------------------------

@pytest.mark.parametrize("chunk", [1, 2, 3, 7, 64, 1 << 16])
def test_a_searchs_results_are_its_rows_however_the_page_comes(chunk):
    found = nesp.zophar_page(search_page(GAMES).encode("latin-1"), chunk)
    assert found["games"] == WANT and found["tracks"] == [] and found["zip"] is None


def test_no_results_is_none():
    assert nesp.zophar_page(search_page([]))["games"] == []


def test_links_to_games_outside_the_results_are_not_results():
    other = ('<table id="news"><tr><td class="name"><a href="/music/nintendo-nes-nsf/'
             'news-game">News</a></td></tr></table>\n<a href="/music/nintendo-nes-nsf/side">S</a>')
    assert [game[0] for game in nesp.zophar_page(search_page(GAMES[:1], other))["games"]] == [
        "dr-mario"]


def test_a_result_whose_link_is_to_another_system_is_not_one():
    page = search_page(GAMES[:2]).replace("/music/nintendo-nes-nsf/mega-man-2",
                                          "/music/nintendo-snes-spc/mega-man-2")
    assert [game[0] for game in nesp.zophar_page(page)["games"]] == ["dr-mario"]


def test_a_results_cells_may_be_written_otherwise():
    page = ("<TABLE ID='gamelist'><TR><TD CLASS='x name'><A HREF='https://www.zophar.net/music/"
            "nintendo-nes-nsf/castlevania?x=1'>  Castle\n\tvania  </A></TD>"
            "<td class=year>1987</td><td class=\"developer big\">Konami</td></TR></TABLE>")
    assert nesp.zophar_page(page)["games"] == [("castlevania", "Castle vania", "1987", "Konami")]


def test_what_is_too_long_is_cut_and_a_slug_too_long_is_no_game():
    long_title = "A" * 300
    page = search_page([("long", long_title, "", "1990", "B" * 100),
                        ("s" * 120, "Too long a slug", "", "", "")])
    games = nesp.zophar_page(page)["games"]
    assert games == [("long", "A" * 63, "1990", "B" * 31)]


def test_a_games_page_has_its_tracks_in_order_and_its_emu_zip():
    page = game_page("dr-mario", "Dr.%20Mario", ["Title Theme", "Fever &amp; Chill"],
                     sfx=["SFX 1", "SFX 2"])
    found = nesp.zophar_page(page, 5)
    assert found["tracks"] == ["Title Theme", "Fever & Chill", "SFX 1", "SFX 2"]
    assert found["zip"] == ZIP_HOST + "/dr-mario/Dr.%20Mario%20%28EMU%29.zophar.zip"
    assert found["games"] == []


def test_a_page_with_no_emu_zip_has_none():
    assert nesp.zophar_page(game_page("x", "X", ["A"], emu=False))["zip"] is None


@pytest.mark.parametrize("seed", range(100))
def test_a_page_made_at_random_does_no_harm_and_reads_the_same_in_any_pieces(seed):
    rng = random.Random(seed)
    pieces = ["<", ">", "</", "td", "tr", "a", " class=\"name\"", " href=\"/music/nintendo-nes-nsf/g",
              "\"", "'", "&", "amp;", "&#", "x41;", ";", "<!--", "-->", "<script>", "</script>",
              "table id=\"gamelist\"", "table id=\"tracklist\"", "Text", " ", "\n", "\xe9", "=",
              "(EMU).zip", "https://"]
    page = "".join(rng.choice(pieces) for _ in range(rng.randrange(0, 600))).encode("latin-1")
    assert nesp.zophar_page(page, 1) == nesp.zophar_page(page, rng.randrange(2, 50))


# --- the addresses ------------------------------------------------------------------

@pytest.mark.parametrize("words, url", [
    ("mega man", SITE + "/music/search?search=mega+man&search_consoleid=1"),
    ("Dr. Mario!", SITE + "/music/search?search=Dr.+Mario%21&search_consoleid=1"),
    ("a&b=c", SITE + "/music/search?search=a%26b%3Dc&search_consoleid=1"),
    ("x" * 30, SITE + "/music/search?search=" + "x" * 30 + "&search_consoleid=1"),
])
def test_a_search_is_zophars_of_the_nes_for_the_words(words, url):
    assert nesp.zophar_search_url(words) == url


def test_no_words_or_too_many_is_no_search():
    assert nesp.zophar_search_url("") is None and nesp.zophar_search_url("x" * 31) is None


def test_a_games_page_is_its_slug_on_zophars():
    assert nesp.zophar_page_url("dr-mario") == SITE + "/music/nintendo-nes-nsf/dr-mario"
    assert nesp.zophar_page_url("a b") == SITE + "/music/nintendo-nes-nsf/a%20b"


# --- the search, and a game opened -----------------------------------------------------

@pytest.fixture
def zophar():
    stick = nesp.Stick()
    stick.set_wifi(p.NESP_WIFI_JOINED, address=(10, 0, 0, 2))
    assert stick.zophar_init()
    return stick


def answer(stick, body, status=200, length=None, ok=True, fetch=None):
    """The Internet's reply to the last fetch (or another): its head, its body
    in pieces, and its end."""
    assert stick.fetch_wants_head
    stick.fetch_head(status, b"text/html",
                     p.NESP_HTTP_LENGTH_UNKNOWN if length is None else length, fetch=fetch)
    body = body.encode("latin-1") if isinstance(body, str) else body
    for at in range(0, len(body), 1000):
        stick.fetch_body(body[at:at + 1000], fetch=fetch)
    stick.fetch_done(ok, fetch=fetch)


def search(stick, games=GAMES):
    stick.zophar_search("mario")
    answer(stick, search_page(games))
    assert stick.zophar_state() == ("found", "")


def open_game(stick, index, page, zip_data, zip_length=None):
    stick.zophar_open(index)
    assert stick.fetch_url == SITE + "/music/nintendo-nes-nsf/" + GAMES[index][0]
    answer(stick, page)
    assert stick.zophar_state()[0] == "opening"
    stick.zophar_tick()
    if zip_data is not None:
        assert stick.fetch_url.startswith(ZIP_HOST) and stick.fetch_url.endswith(".zip")
        answer(stick, zip_data, length=len(zip_data) if zip_length is None else zip_length)


def test_a_search_asks_zophars_as_a_nesp32(zophar):
    zophar.zophar_search("dr mario")
    assert zophar.zophar_state() == ("searching", "")
    assert zophar.fetch_url == SITE + "/music/search?search=dr+mario&search_consoleid=1"
    assert zophar.fetch_agent.startswith("nesp32-jukebox/")
    assert "github.com/Armitage64/nesp32" in zophar.fetch_agent
    answer(zophar, search_page(GAMES))
    assert zophar.zophar_state() == ("found", "") and zophar.zophar_games() == WANT


def test_a_game_opened_is_its_nsf_and_its_playlists_tracks(zophar):
    search(zophar)
    music = nsf_file(songs=5)
    playlist = (b"# Dr. Mario\r\nDr.nsf::NSF,3,Fever,0:02:11,,\r\nDr.nsf::NSF,1,Title,1:55,,5\r\n"
                b"Dr.nsf::NSF,9,Past the end,1:00,,\r\n")
    data = zip_of([("Dr. Mario.nsf", music), ("Dr. Mario.m3u", playlist), ("a.png", b"P" * 50)],
                  stored=("Dr. Mario.nsf",))
    open_game(zophar, 0, game_page("dr-mario", "Dr.%20Mario", ["A", "B"]), data)
    assert zophar.zophar_state() == ("opened", "")
    got, tracks = zophar.zophar_take()
    assert got == music
    assert tracks == [(2, b"Fever", 131000, None), (0, b"Title", 115000, 5000)]
    assert zophar.zophar_take() is None
    assert zophar.allocated == 2        # the results' room and the names', and nothing else


def test_with_no_playlist_the_tracks_are_the_songs_named_by_the_page(zophar):
    search(zophar)
    data = zip_of([("x.nsf", nsf_file(songs=4))])
    open_game(zophar, 1, game_page("mega-man-2", "Mega%20Man%202", ["Intro", "Title"],
                                   sfx=["SFX 1"]), data)
    _, tracks = zophar.zophar_take()
    assert tracks == [(0, b"Intro", None, None), (1, b"Title", None, None),
                      (2, b"SFX 1", None, None), (3, b"", None, None)]


def test_an_nsfe_s_own_tracks_are_its_tracks(zophar):
    search(zophar)
    info = struct.pack("<HHHBBBB", 0x8000, 0x8000, 0x8000, 0, 0, 2, 0)

    def chunk(name, data):
        return struct.pack("<I", len(data)) + name + data
    nsfe = (b"NSFE" + chunk(b"INFO", info) + chunk(b"DATA", b"\x60" * 8)
            + chunk(b"tlbl", b"One\x00Two\x00") + chunk(b"NEND", b""))
    open_game(zophar, 0, game_page("dr-mario", "Dr", ["Page one"]),
              zip_of([("x.nsfe", nsfe)]))
    _, tracks = zophar.zophar_take()
    assert tracks == [(0, b"One", None, None), (1, b"Two", None, None)]


@pytest.mark.parametrize("chips, why", [(0x01, "NEEDS VRC6"), (0x14, "NEEDS FDS N163")])
def test_a_game_for_a_cartridges_sound_chip_says_which(zophar, chips, why):
    search(zophar)
    open_game(zophar, 0, game_page("dr-mario", "Dr", ["A"]),
              zip_of([("x.nsf", nsf_file(chips=chips))]))
    assert zophar.zophar_state() == ("failed", why) and zophar.zophar_take() is None
    assert zophar.allocated == 2


@pytest.mark.parametrize("files, why", [
    ([("x.m3u", b"x::NSF,1,A")], "NO NSF IN THE GAME'S ZIP"),
    ([("x.nsf", b"NESM\x1a short")], "NOT AN NSF THIS CAN PLAY"),
])
def test_a_zip_with_no_nsf_this_can_play_says_so(zophar, files, why):
    search(zophar)
    open_game(zophar, 0, game_page("dr-mario", "Dr", ["A"]), zip_of(files))
    assert zophar.zophar_state() == ("failed", why)


def test_a_damaged_zip_says_so(zophar):
    search(zophar)
    data = bytearray(zip_of([("x.nsf", nsf_file() * 50)]))
    data[60] ^= 0xFF                    # in the deflated NSF
    open_game(zophar, 0, game_page("dr-mario", "Dr", ["A"]), bytes(data))
    assert zophar.zophar_state()[0] == "failed"


def test_a_page_with_no_emu_zip_says_so(zophar):
    search(zophar)
    zophar.zophar_open(0)
    answer(zophar, game_page("dr-mario", "Dr", ["A"], emu=False))
    assert zophar.zophar_state() == ("failed", "THE GAME'S PAGE HAS NO NSF")
    fetches = zophar.fetches
    zophar.zophar_tick()
    assert zophar.fetches == fetches     # and no zip is fetched


def test_a_zip_too_big_is_not_fetched_whole(zophar):
    search(zophar)
    open_game(zophar, 0, game_page("dr-mario", "Dr", ["A"]), b"x" * 2000, zip_length=1000)
    assert zophar.zophar_state() == ("failed", "THE GAME'S ZIP IS TOO BIG")


@pytest.mark.parametrize("status, why", [(404, "ZOPHAR'S HAS NO SUCH GAME"),
                                         (503, "THE SITE SAID 503")])
def test_what_the_site_says_otherwise_is_said(zophar, status, why):
    search(zophar)
    zophar.zophar_open(0)
    answer(zophar, "<html>gone</html>", status=status)
    assert zophar.zophar_state() == ("failed", why)


def test_a_fetch_that_fails_says_why(zophar):
    zophar.zophar_search("x")
    zophar.fetch_done(False, b"No answer from the site")
    assert zophar.zophar_state() == ("failed", "NO ANSWER FROM THE SITE")


def test_no_wifi_and_a_busy_nesp32_are_said(zophar):
    zophar.set_wifi(p.NESP_WIFI_IDLE)
    assert not zophar.zophar_search("x")
    assert zophar.zophar_state() == ("failed", "THE NESP32 HAS NO WI-FI")
    zophar.set_wifi(p.NESP_WIFI_JOINED, address=(10, 0, 0, 2))
    zophar.refuse_fetches()
    assert not zophar.zophar_search("x")
    assert zophar.zophar_state() == ("failed", "THE NESP32 IS BUSY")


def test_a_reply_to_a_search_no_longer_wanted_is_not_looked_at(zophar):
    zophar.zophar_search("first")
    first = zophar.fetch_id
    zophar.zophar_search("second")
    answer(zophar, search_page(GAMES[:1]), fetch=first)
    assert zophar.zophar_state() == ("searching", "") and zophar.zophar_games() == []
    answer(zophar, search_page(GAMES[1:2]))
    assert zophar.zophar_games() == WANT[1:2]


def test_an_opened_game_not_taken_gives_way_to_the_next(zophar):
    search(zophar)
    page = game_page("dr-mario", "Dr", ["A"])
    open_game(zophar, 0, page, zip_of([("x.nsf", nsf_file(songs=2))]))
    open_game(zophar, 0, page, zip_of([("x.nsf", nsf_file(songs=3))]))
    _, tracks = zophar.zophar_take()
    assert len(tracks) == 3 and zophar.allocated == 2


def test_out_of_memory_for_the_zip_is_said(zophar):
    search(zophar)
    zophar.alloc_most(64 * 1024)        # the results' and names' fit, a zip of a megabyte not
    zophar.zophar_open(0)
    answer(zophar, game_page("dr-mario", "Dr", ["A"]))
    zophar.zophar_tick()
    answer(zophar, b"x" * 100)          # of no length given: room is wanted for the most
    assert zophar.zophar_state() == ("failed", "THE NESP32 IS OUT OF MEMORY")
