#!/usr/bin/env python3
"""Make the songs of an NSF into .jbs jukebox streams.

    tools/nsf2jbs.py game.nsf --all --out-dir build/jbs     its playlist, or every song
    tools/nsf2jbs.py game.nsf --song 3 -o song.jbs
    tools/nsf2jbs.py game.nsf --all --m3u other.m3u --fade 5

The NSF's driver runs on py65 (nsf.py), INIT once and PLAY every frame, and
each frame's writes to the sound chip go through what vgm2jbs does with a
rip's: what the stream cannot carry is left out (vgm2jbs.clean_frame), the
channels are enabled at the start, and jbs.encode orders and merges each
frame's writes.

An NSF has no loop and no end, so a track is given them:

- **Its length and fade** are its playlist's: the .m3u beside the NSF (the
  same name), or another named, or an NSFe's own. Without one, or where
  it gives none, the length is --seconds (150) and the fade --fade (3).
- **The fade**: in its last stretch the pulse and noise channels are
  written at a constant volume, their own (envelope or constant, as
  apu_level follows it) scaled down to nothing. The triangle has no
  volume, and is switched off half way through.
- **Silence ends it sooner**: two seconds with nothing to hear end the
  track half a second into them, so a jingle is not followed by a
  minute of nothing. A first pass finds where it ends, and the .jbs is
  made in a second, so its header's length is the track's own.

This is the account of nesp32's nsf.c, held to the same bytes by the tests.
It is slow: py65 runs a minute of a song in some seconds.
"""

import argparse
import os
import sys
from collections import Counter

import apu_level
import jbs
import m3u
import nsf
import vgm2jbs

LIMIT_MS = 150_000              # a track with no length of its own
FADE_MS = 3_000                 # and with no fade
SILENCE_FRAMES = 120            # this long with nothing to hear is the end,
TAIL_FRAMES = 30                # and this much of it is kept
VOLUMES = (0x00, 0x04, 0x0C)
TRIANGLE_ENABLE = 0x04


DAY_MS = 86_400_000


def frames_of(ms):
    """Milliseconds, as an NTSC console's frames (60.0988 a second), for a
    day at most."""
    ms = max(0, min(ms, DAY_MS))
    return (ms * 600988 + 5_000_000) // 10_000_000


def title_of(song, number, track=None):
    """"game - track": the NSF's name, and the track's own or its number."""
    track = track or "Track %d" % (number + 1)
    return " - ".join(part for part in (song.name, track) if part)


def track_end(frames, length, fade):
    """How many frames a track has: length + fade, or fewer if it falls
    silent first. frames is its raw frames' writes, as nsf.iter_frames."""
    level = apu_level.Level()
    silent = 0
    for index, writes in enumerate(frames):
        if index == length + fade:
            return index
        for register, value in writes:
            level.write(register, value)
        level.frame()
        silent = 0 if level.audible() else silent + 1
        if silent == SILENCE_FRAMES:
            return index + 1 - SILENCE_FRAMES + TAIL_FRAMES
    raise AssertionError("a song's frames do not end")


def fade_frames(frames, length, fade):
    """A track's raw frames with its fade written in, from frame `length`
    for `fade` frames."""
    level = apu_level.Level()
    held = dict.fromkeys(VOLUMES, 0)    # what the game last wrote there
    made = []
    for index, writes in enumerate(frames):
        step = index - length
        fading = fade > 0 and step >= 0
        cut = fading and step >= fade // 2
        out = []
        for register, value in writes:
            level.write(register, value)
            if register in held:
                held[register] = value
                if fading:
                    continue
            if cut and register == 0x15:
                value &= ~TRIANGLE_ENABLE
            out.append((register, value))
        if fading:
            for register in VOLUMES:
                channel = level.channels[apu_level.VOLUME_REGISTERS[register]]
                volume = channel.level() * (fade - step) // fade
                out.append((register, held[register] & 0xE0 | 0x10 | volume))
            if step == fade // 2:
                out.append((0x15, level.enabled & ~TRIANGLE_ENABLE))
        level.frame()
        made.append(out)
    return made


def convert(song, number, title, length_ms=None, fade_ms=None):
    """(JbsFile, stats) of song `number` (0 is the first), as a track of
    this length and fade (None: the defaults). NsfError if it cannot be
    played."""
    return make_track(song, number, title,
                      frames_of(LIMIT_MS if length_ms is None else length_ms),
                      frames_of(FADE_MS if fade_ms is None else fade_ms))


def make_track(song, number, title, length, fade):
    """convert's track, with its length and fade in frames."""
    end = max(1, track_end(song.iter_frames(number), length, fade))
    raw = song.frames(number, end)
    stats = Counter()
    made = [vgm2jbs.clean_frame(writes, stats) for writes in fade_frames(raw, length, fade)]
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


def playlist(song, path, m3u_path=None):
    """The tracks to make: the named .m3u's, the one beside the NSF, the
    NSFe's own, or every song."""
    beside = os.path.splitext(path)[0] + ".m3u"
    for candidate in (m3u_path, beside if os.path.exists(beside) else None):
        if candidate:
            with open(candidate, "rb") as handle:
                tracks = [track for track in m3u.parse(handle.read())
                          if track.song < song.songs]
            if tracks:
                return tracks
    return song.tracks or [m3u.Track(song=number) for number in range(song.songs)]


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("input", help="an .nsf or .nsfe")
    which = parser.add_mutually_exclusive_group()
    which.add_argument("--song", type=int, help="the song, from 1 (default: the NSF's first)")
    which.add_argument("--all", action="store_true", help="the playlist's tracks, a file each")
    parser.add_argument("--m3u", help="the playlist (default: the .m3u beside the NSF)")
    parser.add_argument("--seconds", type=float, default=LIMIT_MS / 1000,
                        help="a track's length where the playlist gives none")
    parser.add_argument("--fade", type=float, default=FADE_MS / 1000,
                        help="a track's fade where the playlist gives none")
    parser.add_argument("-o", "--output", help="the .jbs (one track only)")
    parser.add_argument("--out-dir", help="where the .jbs files go (default: beside the NSF)")
    args = parser.parse_args(argv)
    if args.all and args.output:
        parser.error("-o takes one track")
    try:
        song = nsf.load(args.input)
    except (OSError, nsf.NsfError) as error:
        print("%s: %s" % (args.input, error), file=sys.stderr)
        return 1
    tracks = playlist(song, args.input, args.m3u)
    if not args.all:
        wanted = args.song - 1 if args.song else song.first
        tracks = [next((track for track in tracks if track.song == wanted),
                       m3u.Track(song=wanted))]
    base = os.path.splitext(os.path.basename(args.input))[0]
    directory = args.out_dir or os.path.dirname(args.input)
    if args.out_dir:
        os.makedirs(args.out_dir, exist_ok=True)
    failed = 0
    for place, track in enumerate(tracks, 1):
        length_ms = track.length_ms if track.length_ms is not None else round(args.seconds * 1000)
        fade_ms = track.fade_ms if track.fade_ms is not None else round(args.fade * 1000)
        try:
            jbs_file, stats = convert(song, track.song, title_of(song, track.song, track.title),
                                      length_ms, fade_ms)
        except nsf.NsfError as error:
            print("%s, song %d: %s" % (args.input, track.song + 1, error), file=sys.stderr)
            failed += 1
            continue
        output = args.output or os.path.join(directory, "%s %02d.jbs" % (base, place))
        with open(output, "wb") as handle:
            handle.write(jbs_file.to_bytes())
        print("song %d -> %s: %s, %.1f s, %d bytes%s" % (
            track.song + 1, output, jbs_file.title, jbs_file.total_frames / 60.0988,
            len(jbs_file.stream), "".join(", %s=%d" % item for item in sorted(stats.items()))))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
