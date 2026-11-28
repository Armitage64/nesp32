#!/usr/bin/env python3
"""Make a song of an NSF into a .jbs jukebox stream.

    tools/nsf2jbs.py game.nsf --song 3 --seconds 120 -o song.jbs
    tools/nsf2jbs.py game.nsf --all --seconds 90 --out-dir build/jbs

The NSF's driver runs on py65 (nsf.py), INIT once and PLAY every frame, and
each frame's writes to the sound chip go through what vgm2jbs does with a
rip's: what the stream cannot carry is left out (vgm2jbs.clean_frame), the
channels are enabled at the start, and jbs.encode orders and merges each
frame's writes. An NSF has no loop, so neither has its .jbs, and a song
plays for as long as it is told to.

This is the account of nesp32's nsf.c, held to the same bytes by the tests.
It is slow: py65 runs about a minute of a song in some seconds.
"""

import argparse
import os
import sys
from collections import Counter

import jbs
import nsf
import vgm2jbs

FRAMES_PER_SECOND = 60


def title_of(song, number, track=None):
    """"game - track": the NSF's name, and the track's own or its number."""
    track = track or "Track %d" % (number + 1)
    return " - ".join(part for part in (song.name, track) if part)


def convert(song, number, frames, title):
    """(JbsFile, stats) of song `number` (0 is the first), for `frames`
    frames. NsfError if it cannot be played."""
    stats = Counter()
    made = [vgm2jbs.clean_frame(writes, stats) for writes in song.frames(number, frames)]
    vgm2jbs.enable_channels(made)
    encoded = jbs.encode(made, None)
    jbs_file = jbs.JbsFile(
        stream=encoded.data,
        total_frames=len(made),
        loop_frame=None,
        loop_offset=encoded.loop_offset,
        pal_source=False,
        title=title,
    )
    return jbs_file, stats


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("input", help="an .nsf")
    which = parser.add_mutually_exclusive_group()
    which.add_argument("--song", type=int, help="the song, from 1 (default: the NSF's first)")
    which.add_argument("--all", action="store_true", help="every song, a file each")
    parser.add_argument("--seconds", type=float, default=150, help="each song's length")
    parser.add_argument("-o", "--output", help="the .jbs (one song only)")
    parser.add_argument("--out-dir", help="where the .jbs files go (default: beside the NSF)")
    args = parser.parse_args(argv)
    if args.all and args.output:
        parser.error("-o takes one song")
    try:
        song = nsf.load(args.input)
    except (OSError, nsf.NsfError) as error:
        print("%s: %s" % (args.input, error), file=sys.stderr)
        return 1
    numbers = range(song.songs) if args.all else [
        args.song - 1 if args.song else song.first]
    frames = max(1, round(args.seconds * FRAMES_PER_SECOND))
    base = os.path.splitext(os.path.basename(args.input))[0]
    directory = args.out_dir or os.path.dirname(args.input)
    if args.out_dir:
        os.makedirs(args.out_dir, exist_ok=True)
    failed = 0
    for number in numbers:
        try:
            jbs_file, stats = convert(song, number, frames, title_of(song, number))
        except nsf.NsfError as error:
            print("%s, song %d: %s" % (args.input, number + 1, error), file=sys.stderr)
            failed += 1
            continue
        output = args.output or os.path.join(directory, "%s %02d.jbs" % (base, number + 1))
        with open(output, "wb") as handle:
            handle.write(jbs_file.to_bytes())
        print("%s song %d -> %s: %d frames, %d bytes%s" % (
            args.input, number + 1, output, frames, len(jbs_file.stream),
            "".join(", %s=%d" % item for item in sorted(stats.items()))))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
