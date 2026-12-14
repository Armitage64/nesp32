"""An NSF's playlist: the .m3u beside it, which names its songs worth
playing, in order, with each one's length and fade.

    import m3u
    tracks = m3u.parse(text)        # [Track(song=0, title="Running About", ...)]

A line is the NSF's file, "::NSF,", and then fields with commas between,
a comma in one written "\\,":

    Super Mario Bros.nsf::NSF,01,Running About,88,87,7
    Dr. Mario.nsf::NSF,3,Fever,0:02:11.069,,

the song (from 1, or "$" and hex), its title, its length, its loop, its
fade, and how many times round the loop. Only the song is needed. A time is
seconds, "m:ss" or "h:mm:ss", each with "." and milliseconds if it likes;
an older playlist has plain seconds (88), Zophar's h:mm:ss. The loop and
the count are not used: a track plays for its length and then fades.
Lines with "#" first, and lines of other formats than NSF's, are passed
over.

nesp32's nsf.c reads them the same way, and the tests hold the two to the
same tracks.

Where every title begins the same up to a " - ", that is the game's and
its composers' names, and is taken off: Zophar's playlist for Mega Man 2
puts "Mega Man II - Ogeretsu Kun, Manami Matsumae, Yoshihiro Sakaguchi - "
ahead of each name, which with a title cut to TITLE_MAX bytes left none.
"""

import dataclasses
import os
from dataclasses import dataclass

TITLE_MAX = 127         # bytes of a title kept
SPACE = " \t"            # what is taken off the ends of a field: these alone
DIGITS = "0123456789"


@dataclass
class Track:
    song: int                   # 0 is the NSF's first
    title: str = ""
    length_ms: int = None       # None: not given
    fade_ms: int = None


def _fields(text):
    """Comma-separated fields, with backslash escaping the next character."""
    fields, field, escaped = [], [], False
    for character in text:
        if escaped:
            field.append(character)
            escaped = False
        elif character == "\\":
            escaped = True
        elif character == ",":
            fields.append("".join(field))
            field = []
        else:
            field.append(character)
    fields.append("".join(field))
    return fields


def _number(text):
    text = text.strip(SPACE)
    if text.startswith("$"):
        digits, base = text[1:], 16
        allowed = "0123456789abcdefABCDEF"
    else:
        digits, base = text, 10
        allowed = DIGITS
    if not digits or len(digits) > 6 or any(c not in allowed for c in digits):
        return None
    return int(digits, base)


def _digits(text):
    return bool(text) and all(character in DIGITS for character in text)


def time_ms(text):
    """A time's milliseconds, or None if there is none or it is not one."""
    text = text.strip(SPACE)
    if not text:
        return None
    whole, _, fraction = text.partition(".")
    parts = whole.split(":")
    if len(parts) > 3 or any(not _digits(part) or len(part) > 6 for part in parts):
        return None
    if fraction and (not _digits(fraction) or len(fraction) > 3):
        return None
    seconds = 0
    for part in parts:
        seconds = seconds * 60 + int(part)
    return seconds * 1000 + (int(fraction.ljust(3, "0")) if fraction else 0)


def parse(text):
    """The tracks of a playlist's NSF lines, in its order."""
    if isinstance(text, (bytes, bytearray)):
        text = bytes(text).decode("latin-1")
    tracks = []
    for line in text.replace("\r", "\n").split("\n"):
        line = line.strip(SPACE)
        if not line or line.startswith("#"):
            continue
        _, found, rest = line.partition("::")
        if not found or rest[:4].upper() != "NSF,":
            continue
        fields = _fields(rest[4:])
        number = _number(fields[0])
        if number is None or not 1 <= number <= 256:
            continue
        title = fields[1].strip(SPACE) if len(fields) > 1 else ""
        title = title.encode("latin-1")[:TITLE_MAX].decode("latin-1")
        tracks.append(Track(
            song=number - 1,
            title=title,
            length_ms=time_ms(fields[2]) if len(fields) > 2 else None,
            fade_ms=time_ms(fields[4]) if len(fields) > 4 else None,
        ))
    lead = _common_lead([track.title for track in tracks])
    if lead:
        tracks = [dataclasses.replace(track, title=track.title[len(lead):]) for track in tracks]
    return tracks


def _common_lead(titles):
    """What every one of two or more titles begins with, to its last " - ",
    where each has more after it: the game and who made its music, which
    some playlists put ahead of every track's name ("Mega Man II - Ogeretsu
    Kun, Manami Matsumae, Yoshihiro Sakaguchi - Introduction"). "" if
    none."""
    if len(titles) < 2:
        return ""
    common = os.path.commonprefix(titles)
    cut = common.rfind(" - ")
    if cut < 0:
        return ""
    lead = common[:cut + 3]
    return lead if all(len(title) > len(lead) for title in titles) else ""
