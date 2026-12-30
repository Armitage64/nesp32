#!/usr/bin/env python3
"""Make a small MP3 for the nesp32 from a big one, or from a WAV file.

    tools/shrink_mp3.py song.mp3 music/song.mp3 [--kbps 48] [--title "Band - Song"]

The nesp32 plays any MP3 file, but its flash has 3968 KB for all of them,
and the console plays one channel at 23244 samples a second whatever the
file has. So this makes one channel at 24000 samples a second, at 48 kbps
unless told otherwise: 360 KB a minute.

It needs an encoder: ffmpeg, or lame with macOS's afconvert to decode with
(brew install ffmpeg, or brew install lame). ffmpeg keeps the file's own
title and artist; lame does not, and the file's name is its title.
"""

import argparse
import os
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import wav2pcm  # noqa: E402

RATE = 24000                    # the lowest of MP3's rates that has all the console plays
KBPS = (32, 40, 48, 56, 64, 80, 96, 112, 128)
DEFAULT_KBPS = 48


def names(title):
    """(artist, title) of a title as the console's screen divides it."""
    artist, dash, track = title.partition(" - ")
    return (artist, track) if dash else ("", title)


def commands(source, output, scratch, kbps, title=None, which=shutil.which):
    """The commands that make output from source, or None if this computer
    has no encoder."""
    artist, track = names(title) if title else ("", "")
    if which("ffmpeg"):
        tags = ["-metadata", "title=" + track, "-metadata", "artist=" + artist] if title else []
        return [["ffmpeg", "-v", "error", "-y", "-i", source, "-vn", "-ac", "1", "-ar", str(RATE),
                 "-c:a", "libmp3lame", "-b:a", "%dk" % kbps, "-map_metadata", "0"]
                + tags + [output]]
    if which("lame") and which("afconvert"):
        wav = os.path.join(scratch, "decoded.wav")
        if not title:
            artist, track = names(wav2pcm.title_of(source))
        tags = ["--tt", track] + (["--ta", artist] if artist else [])
        return [["afconvert", "-f", "WAVE", "-d", "LEI16@%d" % RATE, "-c", "1", source, wav],
                ["lame", "--quiet", "-m", "m", "-b", str(kbps), "--cbr"] + tags + [wav, output]]
    return None


def shrink(source, output, kbps=DEFAULT_KBPS, title=None, run=subprocess.run,
           which=shutil.which):
    if not os.path.exists(source):
        raise ValueError("%s: no such file" % source)
    if os.path.exists(output) and os.path.samefile(source, output):
        raise ValueError("%s: give the small one another name" % output)
    with tempfile.TemporaryDirectory() as scratch:
        steps = commands(source, output, scratch, kbps, title, which)
        if steps is None:
            raise ValueError("no MP3 encoder: brew install ffmpeg, or brew install lame")
        for command in steps:
            done = run(command, capture_output=True, text=True)
            if done.returncode:
                raise ValueError("%s: %s could not do it: %s" % (
                    source, command[0], (done.stderr or done.stdout or "no reason given").strip()))


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("source", help="an MP3 or WAV file, or anything else the decoder reads")
    parser.add_argument("output", help="the .mp3 file to write")
    parser.add_argument("--kbps", type=int, choices=KBPS, default=DEFAULT_KBPS,
                        help="kilobits a second (%d)" % DEFAULT_KBPS)
    parser.add_argument("--title", help='what the console shows, "Band - Song"')
    args = parser.parse_args(argv)
    try:
        shrink(args.source, args.output, args.kbps, args.title)
    except ValueError as error:
        print(error, file=sys.stderr)
        return 1
    print("%s: %d KB, of the nesp32's 3968"
          % (args.output, (os.path.getsize(args.output) + 1023) // 1024))
    return 0


if __name__ == "__main__":
    sys.exit(main())
