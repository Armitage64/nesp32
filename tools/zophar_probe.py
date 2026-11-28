#!/usr/bin/env python3
"""Run the firmware's Zophar's Domain (zophar.c) against the real site.

    make host && tools/zophar_probe.py                  "mario", and its first game
    tools/zophar_probe.py "mega man" --game 2           the third of the results
    tools/zophar_probe.py castlevania --all             every one of them opened

The jukebox's search is the firmware's own reading of Zophar's pages, and if
Zophar's changes them it stops working. This is the way to see whether it
still works: the firmware's code, built for this computer (make host), asks
for what a nesp32 would, with the same User-Agent, and this fetches each
address it asks for and hands it the reply, as a nesp32's fetch does. It
says what came of each step, and exits 1 if one went wrong.

It asks for a search, a game's page and its zip, a second apart. Run it by
hand: nothing runs it on its own, and it is not to be run in a loop.
"""

import argparse
import os
import sys
import time
import urllib.error
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..")
sys.path.insert(0, os.path.join(ROOT, "host"))
sys.path.insert(0, os.environ.get("NESP_BUILD", os.path.join(ROOT, "build")))

import nesp  # noqa: E402
import nesp_proto as p  # noqa: E402

PAUSE = 1.0                     # seconds between two asks of the site


def fetch(stick):
    """The fetch the firmware asked for, done, its reply handed over."""
    url, agent = stick.fetch_url, stick.fetch_agent
    request = urllib.request.Request(url, headers={"User-Agent": agent,
                                                   "Accept-Encoding": "identity"})
    time.sleep(PAUSE)
    try:
        with urllib.request.urlopen(request, timeout=30) as reply:
            status, body = reply.status, reply.read()
            length = reply.headers.get("Content-Length")
            kind = reply.headers.get("Content-Type", "")
    except urllib.error.HTTPError as error:
        status, body, length, kind = error.code, error.read(), None, ""
    except (urllib.error.URLError, OSError) as error:
        stick.fetch_done(False, str(error).encode()[:28])
        return url, None, 0
    stick.fetch_head(status, kind.encode("latin-1"),
                     int(length) if length else p.NESP_HTTP_LENGTH_UNKNOWN)
    for at in range(0, len(body), 4096):
        if not stick.fetch_body(body[at:at + 4096]):
            break
    stick.fetch_done(True)
    return url, status, len(body)


def step(stick, what):
    url, status, size = fetch(stick)
    print("%s: %s -> %s, %d bytes" % (what, url, status, size))
    state, why = stick.zophar_state()
    return state, why


def open_game(stick, index, games):
    slug, title, year, maker = games[index]
    print("\n%s (%s, %s, %s)" % (title, year or "?", maker or "?", slug))
    stick.zophar_open(index)
    state, why = step(stick, "  page")
    if state == "failed":
        print("  FAILED: %s" % why)
        return False
    stick.zophar_tick()
    state, why = step(stick, "  zip")
    if state == "failed" and why.startswith("NEEDS"):
        print("  refused, as it should be: %s" % why)    # a cartridge's sound chip
        return True
    if state != "opened":
        print("  FAILED: %s %s" % (state, why))
        return False
    music, tracks = stick.zophar_take()
    timed = sum(1 for track in tracks if track[2] is not None)
    print("  opened: an %s of %d bytes, %d tracks (%d with a length)"
          % ("NSFe" if music[:4] == b"NSFE" else "NSF", len(music), len(tracks), timed))
    for song, name, length, fade in tracks[:8]:
        print("    song %3d  %-40s %s" % (song + 1, name.decode("latin-1"),
                                         "%.1f s" % (length / 1000) if length else ""))
    if len(tracks) > 8:
        print("    ... and %d more" % (len(tracks) - 8))
    return True


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("words", nargs="?", default="mario", help="what to search for")
    which = parser.add_mutually_exclusive_group()
    which.add_argument("--game", type=int, default=0, help="which result to open, from 0")
    which.add_argument("--all", action="store_true", help="open every result")
    args = parser.parse_args(argv)

    stick = nesp.Stick()
    stick.set_wifi(p.NESP_WIFI_JOINED, address=(10, 0, 0, 2))
    if not stick.zophar_init():
        print("no room for the results")
        return 1
    stick.zophar_search(args.words)
    print("User-Agent: %s" % stick.fetch_agent)
    state, why = step(stick, "search")
    if state != "found":
        print("FAILED: %s %s" % (state, why))
        return 1
    games = stick.zophar_games()
    print("%d games" % len(games))
    for index, (slug, title, year, maker) in enumerate(games[:20]):
        print("  %3d  %-44s %-6s %s" % (index, title, year, maker))
    if not games:
        print("FAILED: no games (is this a search that should have some?)")
        return 1
    chosen = range(len(games)) if args.all else [args.game]
    failed = sum(not open_game(stick, index, games) for index in chosen if index < len(games))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
