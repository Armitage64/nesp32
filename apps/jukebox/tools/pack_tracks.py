#!/usr/bin/env python3
"""Convert music and sound to the files a nesp32 plays.

    tools/pack_tracks.py OUT_DIR music/ more.vgz song.mp3 ...

Writes OUT_DIR/00.jbs, 01.jbs, ... in playlist order (directories are read
in name order), with .pcm in place of .jbs for sampled sound, or .mp3 for
an MP3 file, which goes as it is, and removes the files left there from an
earlier run. The nesp32 plays them in the order of their names, and passes
over one it cannot make sense of, so everything it relies on is checked
here: each stream decodes, and each loop offset is a frame boundary.

tools/deploy.py does this and then puts the files on a nesp32.

Sound is big: a minute at the default rate is 610 KB of the nesp32's
flash, of which it has 3968 KB for files. An MP3 at 48 kbps is 360 KB
(tools/shrink_mp3.py).
"""

import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

import jbs  # noqa: E402
import pcm  # noqa: E402
import vgm  # noqa: E402
import vgm2jbs  # noqa: E402
import wav2pcm  # noqa: E402

SOUND_SUFFIXES = (".pcm", ".wav")
MUSIC_SUFFIXES = (".vgm", ".vgz", ".jbs", ".mp3") + SOUND_SUFFIXES


def load_mp3(path):
    """Return (title, bytes) for an .mp3 file: the file as it is, which the
    nesp32 decodes. One whose tag does not say its title (ffmpeg's may say
    only what made it), or with no tag, is given a tag that does, as the
    name of its file is not kept."""
    title = wav2pcm.title_of(path)
    with open(path, "rb") as handle:
        data = handle.read()
    if data[:3] == b"ID3" and len(data) >= 10:
        size = 0
        for byte in data[6:10]:
            size = size << 7 | byte & 0x7F
        end = 10 + size + (10 if data[3] == 4 and data[5] & 0x10 else 0)
        if (b"TT2" if data[3] == 2 else b"TIT2") in data[10:end]:
            return title, data
        data = data[end:]
    if len(data) < 4 or data[0] != 0xFF or data[1] & 0xE6 != 0xE2:
        raise ValueError("not an MP3 file")
    text = b"\3" + title.encode("utf-8")
    field = b"TIT2" + synchsafe(len(text)) + b"\0\0" + text
    return title, b"ID3\4\0\0" + synchsafe(len(field)) + field + data


def synchsafe(value):
    """A length as an ID3 tag has it, seven bits a byte."""
    return bytes(value >> shift & 0x7F for shift in (21, 14, 7, 0))


def load_track(path):
    """Return (title, JbsFile) for a .vgm, .vgz or .jbs file, or (title,
    pcm.Sound) for a .pcm or .wav file."""
    name = path.lower()
    if name.endswith(SOUND_SUFFIXES):
        if name.endswith(".pcm"):
            with open(path, "rb") as handle:
                sound = pcm.Sound.from_bytes(handle.read())
        else:
            sound = wav2pcm.from_wav(path)
        sound.title = sound.title or wav2pcm.title_of(path)
        return sound.title, sound
    if name.endswith(".jbs"):
        with open(path, "rb") as handle:
            song = jbs.JbsFile.from_bytes(handle.read())
    else:
        song, _ = vgm2jbs.convert(vgm.load(path))
    title = song.title or os.path.splitext(os.path.basename(path))[0]
    return title, song


def expand_paths(paths):
    """The files named, with each directory's music in the order of its
    names."""
    found = []
    for path in paths:
        if os.path.isdir(path):
            for name in sorted(os.listdir(path)):
                if name.lower().endswith(MUSIC_SUFFIXES):
                    found.append(os.path.join(path, name))
        else:
            found.append(path)
    return found


def pack(paths, out_dir):
    """Return [(file name, title, bytes of stream or samples)] for the
    tracks written."""
    os.makedirs(out_dir, exist_ok=True)
    for name in os.listdir(out_dir):
        if name.endswith((".jbs", ".pcm", ".mp3")):
            os.remove(os.path.join(out_dir, name))
    written = []
    for path in expand_paths(paths):
        try:
            if path.lower().endswith(".mp3"):
                title, data = load_mp3(path)
                name = "%02d.mp3" % len(written)
                with open(os.path.join(out_dir, name), "wb") as handle:
                    handle.write(data)
                written.append((name, title, len(data)))
                continue
            title, song = load_track(path)
            if isinstance(song, pcm.Sound):
                song.title = title
                name = "%02d.pcm" % len(written)
                with open(os.path.join(out_dir, name), "wb") as handle:
                    handle.write(song.to_bytes())
                written.append((name, title, len(song.samples)))
                continue
            starts = [start for start, _ in jbs.frame_units(song.stream)]
            if song.loop_frame is not None and song.loop_offset not in starts:
                raise ValueError("loop offset is not a frame boundary")
        except (OSError, ValueError) as error:
            print("skipping %s: %s" % (path, error), file=sys.stderr)
            continue
        song.title = title
        name = "%02d.jbs" % len(written)
        with open(os.path.join(out_dir, name), "wb") as handle:
            handle.write(song.to_bytes())
        written.append((name, title, len(song.stream)))
    return written


def main(argv=None):
    args = sys.argv[1:] if argv is None else argv
    if len(args) < 2:
        print(__doc__, file=sys.stderr)
        return 2
    written = pack(args[1:], args[0])
    for name, title, size in written:
        print("%s  %6d bytes  %s" % (name, size, title))
    if not written:
        print("no playable tracks", file=sys.stderr)
        return 1
    print("%d tracks, %d bytes" % (len(written), sum(size for _, _, size in written)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
