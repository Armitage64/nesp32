#!/usr/bin/env python3
"""NESterm's colours against a C64's, picture by picture (PLAN.md, "Colour
reproduction and the palettes' search").

    tools/colour_check.py SEQ_OR_CAPTURE... [--out DIR] [--images]
                          [--build DIR] [--detail]

For each file (a .seq, or a capture of a telnet session such as the
bridge's term-in.bin: telnet's commands are taken out) and each screen in
it (the screen before each CLR, and the last; those with nothing on them
are left out, as c64_reference.py does):

- the C64's: what VICE shows when a C64 prints it (c64_reference.py, run
  with the c64-test-harness's Python when DIR/ref has no reference yet;
  C64_PYTHON names that Python);
- NESterm's: the firmware's code on this computer (the host library, built
  by `make proto host` into --build) fed the file as a BBS sends it, and
  its batches applied to the tests' model of the PPU and MMC5
  (tests/term_ppu.py), sprites and all.

The figures, for each screen:

- text: whether TERM's characters and colours are those of the C64's
  screen memory and colour memory (cells that differ, if any);
- right: lit pixels shown in their own colour (the C64 colour's NES one,
  `nes_colours` in term.c), of all lit pixels (a pixel of a character's,
  in its colour; a black one is lit too, in black);
- dE: how far what the NES shows is from what the C64 shows, as the eye
  sees it (CIEDE2000, the C64's palette against an NES palette, Mesen's
  unless --nes-palette says another: kitrinx or fbx, the MiSTer's), the
  mean over lit pixels; "floor" is that mean were every pixel its own
  colour, the part that is `nes_colours`' alone; "far" is the share of
  lit pixels more than 10 apart;
- why each wrong pixel is wrong: its colour in no palette ("none"), or
  not in its place's ("place"); and, of those, why no sprite gave it: the
  sprite palettes lack the colour ("spal"), the row's 7 sprites are taken
  ("row"), all 63 are ("all"), or none was put there ("unpicked"); and
  "nearest", the mean dE of the wrong pixels from their own NES colour,
  which is the nearest colour's choice;
- the search's profile: places lit (tiles of 8 by 8 with a lit pixel),
  places alike (the same pixels by colour), colours (term.c's
  CANDIDATE_COLOURS most used are the candidates), the sets of three
  tried, and colour sprites; and on this computer, in microseconds, the
  slowest background search and sprite planning while the screen was
  made (term.c's "palettes searched" and "sprites planned").

--apart prints term.c's colour_apart, made from its nes_colours.

--images writes DIR/NAME.png for each screen: the C64's (VICE's frame),
NESterm's were every pixel its own NES colour, NESterm's as shown, and
its wrong pixels by why (red none, orange place and sprite palettes lack
it, yellow the row's sprites taken, magenta all sprites taken, blue none
picked; the right ones grey).

DIR is build/colour-check by default. --detail lists each screen's
colours and palettes.
"""

import argparse
import json
import math
import os
import re
import struct
import subprocess
import sys
import zlib
from itertools import combinations

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", "..", ".."))
TERM_C = os.path.join(ROOT, "firmware", "components", "nesp_services", "term.c")
C64_PYTHON = os.environ.get(
    "C64_PYTHON", os.path.expanduser("~/.local/share/c64-test-harness/venv/bin/python3"))
COLUMNS, ROWS, TILES = 40, 25, 30
CLR = 0x93
FAR = 10                            # dE past which a pixel is far from its colour
# term.c's TIME_*: those of the colours' choosing.
TIMES = {"head": 10, "plan": 11, "ahead": 20, "tally": 22, "search": 23, "pick": 24}
CANDIDATES = int(re.search(r"#define CANDIDATE_COLOURS (\d+)", open(TERM_C).read()).group(1))


def rgb_table(text):
    values = [int(word, 16) for word in text.split()]
    assert len(values) == 64
    return [(value >> 16, value >> 8 & 255, value & 255) for value in values]


# NES palettes: Mesen's default (as its settings have it); and the MiSTer
# NES core's (rtl/video.sv), its default, Kitrinx's, and FirebrandX's
# Smooth.
NES_PALETTES = {
    "mesen": rgb_table("""
666666 002A88 1412A7 3B00A4 5C007E 6E0040 6C0600 561D00 333500 0B4800 005200 004F08 00404D 000000 000000 000000
ADADAD 155FD9 4240FF 7527FE A01ACC B71E7B B53120 994E00 6B6D00 388700 0C9300 008F32 007C8D 000000 000000 000000
FFFEFF 64B0FF 9290FF C676FF F36AFF FE6ECC FE8170 EA9E22 BCBE00 88D800 5CE430 45E082 48CDDE 4F4F4F 000000 000000
FFFEFF C0DFFF D3D2FF E8C8FF FBC2FF FEC4EA FECCC5 F7D8A5 E4E594 CFEF96 BDF4AB B3F3CC B5EBF2 B8B8B8 000000 000000
"""),
    "kitrinx": rgb_table("""
666666 01247B 1B1489 39087C 520257 5C0725 571300 472300 2D3300 0E4000 004500 004124 003456 000000 000000 000000
ADADAD 2759C9 4845DB 6F34CA 922B9B A1305A 9B4018 885400 686700 3E7A00 1B8213 0D7C57 136C99 000000 000000 000000
FFFFFF 78ABFF 9897FF C086FF E27DEF F281AF ED916D DBA43B BDB825 92CB33 6DD463 5ECEA8 65BEEA 525252 000000 000000
FFFFFF CADBFF D8D2FF E7CCFF F4C9F9 FACBDF F7D2C4 EEDAAF E1E3A5 D0EBAB C2EEBF BDEBDB C0E4F7 B8B8B8 000000 000000
"""),
    "fbx": rgb_table("""
6A6D6A 001380 1E008A 39007A 550056 5A0018 4F1000 3D1C00 253200 003D00 004000 003924 002E55 000000 000000 000000
B9BCB9 1850C7 4B30E3 7322D6 951FA9 9D285C 983700 7F4C00 5E6400 227700 027E02 007645 006E8A 000000 000000 000000
FFFFFF 68A6FF 8C9CFF B586FF D975FD E377B9 E58D68 D49D29 B3AF0C 7BC211 55CA47 46CB81 47C1C5 4A4D4A 000000 000000
FFFFFF CCEAFF DDDEFF ECDAFF F8D7FE FCD6F5 FDDBCF F9E7B5 F1F0AA DAFAA9 C9FFBC C3FBD7 C4F6F6 BEC1BE 000000 000000
"""),
}
NES_RGB = NES_PALETTES["mesen"]     # --nes-palette chooses


def nes_colours():
    """term.c's nes_colours: each C64 colour's NES one."""
    text = open(TERM_C).read()
    found = re.search(r"nes_colours\[16\]\s*=\s*\{([^}]*)\}", text)
    return [int(word, 16) for word in re.findall(r"0x[0-9A-Fa-f]+", found.group(1))]


# --- colours as the eye sees them -------------------------------------------------

def lab(rgb):
    def linear(channel):
        channel /= 255
        return channel / 12.92 if channel <= 0.04045 else ((channel + 0.055) / 1.055) ** 2.4
    r, g, b = (linear(channel) for channel in rgb)
    x = (0.4124 * r + 0.3576 * g + 0.1805 * b) / 0.95047
    y = 0.2126 * r + 0.7152 * g + 0.0722 * b
    z = (0.0193 * r + 0.1192 * g + 0.9505 * b) / 1.08883

    def f(t):
        return t ** (1 / 3) if t > 0.008856 else 7.787 * t + 16 / 116
    return 116 * f(y) - 16, 500 * (f(x) - f(y)), 200 * (f(y) - f(z))


def ciede2000(lab1, lab2):
    l1, a1, b1 = lab1
    l2, a2, b2 = lab2
    c1, c2 = math.hypot(a1, b1), math.hypot(a2, b2)
    c_mean = (c1 + c2) / 2
    g = 0.5 * (1 - math.sqrt(c_mean ** 7 / (c_mean ** 7 + 25 ** 7)))
    a1p, a2p = (1 + g) * a1, (1 + g) * a2
    c1p, c2p = math.hypot(a1p, b1), math.hypot(a2p, b2)
    h1p = math.degrees(math.atan2(b1, a1p)) % 360
    h2p = math.degrees(math.atan2(b2, a2p)) % 360
    dl, dc = l2 - l1, c2p - c1p
    if c1p * c2p == 0:
        dh = 0
    elif abs(h2p - h1p) <= 180:
        dh = h2p - h1p
    elif h2p - h1p > 180:
        dh = h2p - h1p - 360
    else:
        dh = h2p - h1p + 360
    dH = 2 * math.sqrt(c1p * c2p) * math.sin(math.radians(dh / 2))
    l_mean, cp_mean = (l1 + l2) / 2, (c1p + c2p) / 2
    if c1p * c2p == 0:
        h_mean = h1p + h2p
    elif abs(h1p - h2p) <= 180:
        h_mean = (h1p + h2p) / 2
    elif h1p + h2p < 360:
        h_mean = (h1p + h2p + 360) / 2
    else:
        h_mean = (h1p + h2p - 360) / 2
    t = (1 - 0.17 * math.cos(math.radians(h_mean - 30)) + 0.24 * math.cos(math.radians(2 * h_mean))
         + 0.32 * math.cos(math.radians(3 * h_mean + 6))
         - 0.20 * math.cos(math.radians(4 * h_mean - 63)))
    d_theta = 30 * math.exp(-(((h_mean - 275) / 25) ** 2))
    rc = 2 * math.sqrt(cp_mean ** 7 / (cp_mean ** 7 + 25 ** 7))
    sl = 1 + 0.015 * (l_mean - 50) ** 2 / math.sqrt(20 + (l_mean - 50) ** 2)
    sc = 1 + 0.045 * cp_mean
    sh = 1 + 0.015 * cp_mean * t
    rt = -math.sin(math.radians(2 * d_theta)) * rc
    return math.sqrt((dl / sl) ** 2 + (dc / sc) ** 2 + (dH / sh) ** 2
                     + rt * (dc / sc) * (dH / sh))


# --- the C64's --------------------------------------------------------------------

def untelnet(data):
    """The data a telnet stream carries, its commands taken out."""
    out = bytearray()
    at = 0
    while at < len(data):
        byte = data[at]
        if byte != 255:
            out.append(byte)
            at += 1
            continue
        verb = data[at + 1] if at + 1 < len(data) else None
        if verb == 255:
            out.append(255)
            at += 2
        elif verb == 250:
            end = data.find(bytes([255, 240]), at + 2)
            at = len(data) if end < 0 else end + 2
        elif verb is not None and verb >= 251:
            at += 3
        else:
            at += 2
    return bytes(out)


def references(paths, folder):
    """Each file's screens as the C64 shows them, made where missing: for
    each path, a list of dicts (c64_reference.py's)."""
    def found(path):
        name = os.path.splitext(os.path.basename(path))[0]
        whole = os.path.join(folder, name + ".c64.json")
        if os.path.exists(whole):
            return [whole]
        numbered = []
        while os.path.exists(os.path.join(folder, "%s.%d.c64.json" % (name, len(numbered) + 1))):
            numbered.append(os.path.join(folder, "%s.%d.c64.json" % (name, len(numbered) + 1)))
        return numbered

    missing = [path for path in paths if not found(path)]
    if missing:
        os.makedirs(folder, exist_ok=True)
        subprocess.run([C64_PYTHON, os.path.join(HERE, "c64_reference.py"), "--out", folder]
                       + missing, check=True, stdout=subprocess.DEVNULL)
    out = []
    for path in paths:
        screens = []
        for name in found(path):
            with open(name) as handle:
                screen = json.load(handle)
            screen["label"] = os.path.basename(name)[:-len(".c64.json")]
            for key in ("screen", "colours", "picture"):
                screen[key] = bytes.fromhex(screen[key])
            screens.append(screen)
        out.append(screens)
    return out


# --- NESterm's --------------------------------------------------------------------

def load_firmware(build):
    os.makedirs(build, exist_ok=True)
    subprocess.run(["make", "-s", "BUILD=%s" % os.path.abspath(build), "proto", "host"],
                   cwd=ROOT, check=True)
    os.environ["NESP_BUILD"] = os.path.abspath(build)
    sys.path[:0] = [os.path.abspath(build), os.path.join(ROOT, "host"),
                    os.path.join(ROOT, "tests"), HERE]


def nesterm_screens(data):
    """The screens NESterm shows for the data: for each, (cells, colours,
    lower, ppu, picture, times), before each CLR and at the end, those with
    nothing on them left out; times the slowest of TERM's parts (TIMES)
    while it was made, in microseconds of this computer's."""
    import nesp_proto as p
    from nesp import Stick
    from term_ppu import Ppu
    from test_term import Console

    stick = Stick()
    stick.term_demo(0)
    stick.term_settings_first(False)
    stick.term_emulation(0)
    assert stick.hello(services=[p.NESP_SVC_TERM]).ok
    console = Console(stick)
    console.ppu = Ppu()
    out = []

    def feed(chunk):
        while chunk:
            taken = stick.term_feed(chunk)
            chunk = chunk[taken:]
            console.settle(most=20000)

    def take():
        console.settle(most=20000)
        cells, _, _, lower, _ = stick.term_screen()
        times = stick.term_slowest()
        if any(cell not in (0x20, 0x60) for line in cells for cell in line):
            picture = console.ppu.picture()
            out.append((cells, stick.term_colours(), lower, console.ppu, picture,
                        {name: times[at] for name, at in TIMES.items()}))
            fresh = Ppu()
            fresh.__dict__.update({key: (value.copy() if hasattr(value, "copy") else value)
                                   for key, value in console.ppu.__dict__.items()})
            fresh.oam = [list(sprite) for sprite in console.ppu.oam]
            console.ppu = fresh

    start = 0
    for at, byte in enumerate(data):
        if byte == CLR:
            feed(data[start:at])
            take()
            start = at
    feed(data[start:])
    take()
    return out


# --- the figures ------------------------------------------------------------------

def measure(c64, nes, to_nes, detail=False):
    """The figures for a screen: a dict."""
    import nesp_proto as p
    from term_ppu import LEFT, TEXT_TOP, glyph

    cells, colours, lower, ppu, picture, times = nes
    font = p.NESP_TERM_FONT_LOWER if lower else p.NESP_TERM_FONT_UPPER
    c64_lab = [lab(rgb) for rgb in c64["palette"]]
    nes_lab = [lab(rgb) for rgb in NES_RGB]
    differ = sum(1 for row in range(ROWS) for column in range(COLUMNS)
                 if cells[row][column] != c64["screen"][40 * row + column]
                 or (cells[row][column] not in (0x20, 0x60)
                     and colours[row][column] & 15 != c64["colours"][40 * row + column]))
    if c64["lower"] != bool(lower):
        differ += 1000
    background = [set(ppu.vram[0x3F01 + 4 * at:0x3F04 + 4 * at]) for at in range(4)]
    sprite_palettes = set()
    for at in range(4):
        sprite_palettes |= set(ppu.vram[0x3F11 + 4 * at:0x3F14 + 4 * at])
    in_any = set().union(*background)
    # Colour sprites by text row, and in all.
    by_row = [0] * ROWS
    count = 0
    for sprite in ppu.oam[p.NESP_TERM_SPRITE_FIRST:]:
        if sprite[0] == 0xFF:
            continue
        count += 1
        row = (sprite[0] + 1) // 8 - p.NESP_TERM_TOP
        if 0 <= row < ROWS:
            by_row[row] += 1
    distance = {}

    def apart(c64_colour, nes_colour):
        key = (c64_colour, nes_colour)
        if key not in distance:
            distance[key] = ciede2000(c64_lab[c64_colour], nes_lab[nes_colour])
        return distance[key]

    lit = right = far = stray = 0
    de = floor = nearest = 0.0
    why = {"none": 0, "place": 0, "spal": 0, "row": 0, "all": 0, "unpicked": 0}
    wrong_map = {}
    used = {}
    place_tally = {}
    for row in range(ROWS):
        for y in range(8):
            for column in range(COLUMNS):
                code = cells[row][column]
                bits = glyph(code, font)[y]
                colour = colours[row][column] & 15
                for x in range(6):
                    px, py = 6 * column + x, 8 * row + y
                    shown = picture[TEXT_TOP + py][LEFT + px][0]
                    if not bits & (0x80 >> x):
                        if shown != ppu.background:
                            stray += 1
                        continue
                    lit += 1
                    used[colour] = used.get(colour, 0) + 1
                    place = (row, (px // 8))
                    place_tally.setdefault(place, {})
                    place_tally[place][colour] = place_tally[place][colour] + 1 \
                        if colour in place_tally[place] else 1
                    want = to_nes[colour]
                    de += apart(colour, shown)
                    floor += apart(colour, want)
                    if apart(colour, shown) > FAR:
                        far += 1
                    if shown == want:
                        right += 1
                        continue
                    nearest += ciede2000(nes_lab[want], nes_lab[shown])
                    cause = "none" if want not in in_any else "place"
                    why[cause] += 1
                    if want not in sprite_palettes:
                        sprite_cause = "spal"
                    elif by_row[row] >= p.NESP_TERM_SPRITES_A_ROW:
                        sprite_cause = "row"
                    elif count >= p.NESP_TERM_SPRITES:
                        sprite_cause = "all"
                    else:
                        sprite_cause = "unpicked"
                    why[sprite_cause] += 1
                    wrong_map[px, py] = (cause, sprite_cause)
    wrong = lit - right
    # The search's profile: places lit, alike, the candidate colours.
    alike = {tuple(sorted(tally.items())) for tally in place_tally.values()}
    candidates = min(CANDIDATES, len(used))
    figures = {
        "differ": differ, "lit": lit, "right": right, "wrong": wrong, "stray": stray,
        "de": de / lit if lit else 0, "floor": floor / lit if lit else 0,
        "far": far, "nearest": nearest / wrong if wrong else 0, "why": why,
        "places": len(place_tally), "alike": len(alike), "colours": len(used),
        "sets": len(list(combinations(range(candidates), 3))) if candidates > 3 else 1,
        "sprites": count, "wrong_map": wrong_map, "times": times,
    }
    if detail:
        figures["detail"] = {
            "used": sorted(used.items(), key=lambda item: -item[1]),
            "palettes": ["%02X %02X %02X" % tuple(ppu.vram[0x3F01 + 4 * at:0x3F04 + 4 * at])
                         for at in range(4)],
            "sprite palettes": ["%02X %02X %02X" % tuple(ppu.vram[0x3F11 + 4 * at:0x3F14 + 4 * at])
                                for at in range(4)],
            "rows full": sum(1 for n in by_row if n >= p.NESP_TERM_SPRITES_A_ROW),
        }
    return figures


# --- the pictures -----------------------------------------------------------------

def png(path, width, height, rgb_rows):
    raw = b"".join(b"\0" + bytes(value for pixel in line for value in pixel) for line in rgb_rows)

    def chunk(kind, data):
        return (struct.pack(">I", len(data)) + kind + data
                + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF))
    with open(path, "wb") as handle:
        handle.write(b"\x89PNG\r\n\x1a\n")
        handle.write(chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)))
        handle.write(chunk(b"IDAT", zlib.compress(raw, 9)))
        handle.write(chunk(b"IEND", b""))


CAUSE_RGB = {"spal": (255, 128, 0), "row": (255, 230, 0), "all": (255, 0, 255),
             "unpicked": (40, 120, 255)}


def images(path, c64, nes, to_nes, figures):
    import nesp_proto as p
    from term_ppu import LEFT, TEXT_TOP, glyph

    cells, colours, lower, ppu, picture, _ = nes
    font = p.NESP_TERM_FONT_LOWER if lower else p.NESP_TERM_FONT_UPPER
    palette = [tuple(rgb) for rgb in c64["palette"]]
    gap = 8
    scale = 2
    width = 320 + 3 * (240 + gap)
    rows = []
    for py in range(200):
        line = [palette[c64["picture"][320 * py + x]] for x in range(320)]
        ideal, shown_line, wrong_line = [], [], []
        row, y = divmod(py, 8)
        for px in range(240):
            column, x = divmod(px, 6)
            on = glyph(cells[row][column], font)[y] & (0x80 >> x)
            want = to_nes[colours[row][column] & 15]
            ideal.append(NES_RGB[want] if on else NES_RGB[ppu.background])
            shown = picture[TEXT_TOP + py][LEFT + px][0]
            shown_line.append(NES_RGB[shown])
            if (px, py) in figures["wrong_map"]:
                cause, sprite_cause = figures["wrong_map"][px, py]
                wrong_line.append((255, 0, 0) if cause == "none" else CAUSE_RGB[sprite_cause])
            else:
                wrong_line.append((96, 96, 96) if on else (0, 0, 0))
        spacer = [(48, 48, 48)] * gap
        line += spacer + ideal + spacer + shown_line + spacer + wrong_line
        wide = [pixel for pixel in line for _ in range(scale)]
        rows += [wide] * scale
    png(path, width * scale, 200 * scale, rows)


# --- term.c's table of distances --------------------------------------------------

def c64_palette(name="colodore"):
    """A VICE palette file's 16 colours (c64_reference.py's, by default)."""
    import shutil
    x64sc = shutil.which("x64sc")
    folders = [os.path.join(os.path.dirname(os.path.realpath(x64sc)), "..", "share", "vice",
                            "C64")] if x64sc else []
    for folder in folders + ["/opt/homebrew/share/vice/C64", "/usr/share/vice/C64"]:
        where = os.path.join(folder, name + ".vpl")
        if os.path.exists(where):
            colours = []
            for line in open(where):
                words = line.split("#")[0].split()
                if len(words) >= 3:
                    colours.append(tuple(int(word, 16) for word in words[:3]))
            return colours
    sys.exit("no VICE palette %s.vpl" % name)


def apart_table():
    """term.c's colour_apart: how far each C64 colour (row) is from what the
    NES shows for each (column, its nes_colours'), as the eye sees them:
    CIEDE2000, rounded, the mean over the NES palettes."""
    to_nes = nes_colours()
    c64 = [lab(rgb) for rgb in c64_palette()]
    lines = []
    for want in range(16):
        row = []
        for have in range(16):
            far = sum(ciede2000(c64[want], lab(table[to_nes[have]]))
                      for table in NES_PALETTES.values()) / len(NES_PALETTES)
            row.append(min(255, int(round(far))))
        lines.append("    {" + ", ".join("%3d" % value for value in row) + "},")
    return "\n".join(lines)


# --- the whole --------------------------------------------------------------------

def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("files", nargs="*")
    parser.add_argument("--apart", action="store_true",
                        help="print term.c's colour_apart, made from nes_colours, and stop")
    parser.add_argument("--out", default=os.path.join(ROOT, "build", "colour-check"))
    parser.add_argument("--build", default=None,
                        help="where the host library is built (default OUT/lib)")
    parser.add_argument("--images", action="store_true")
    parser.add_argument("--detail", action="store_true")
    parser.add_argument("--json", help="the figures, kept in this file")
    parser.add_argument("--nes-palette", choices=sorted(NES_PALETTES), default="mesen",
                        help="the NES's colours as which emulator shows them (default mesen; "
                        "kitrinx and fbx are the MiSTer's)")
    args = parser.parse_args()
    if args.apart:
        print(apart_table())
        return
    if not args.files:
        parser.error("no files")
    global NES_RGB
    NES_RGB = NES_PALETTES[args.nes_palette]
    load_firmware(args.build or os.path.join(args.out, "lib"))
    to_nes = nes_colours()
    refs = references(args.files, os.path.join(args.out, "ref"))
    print("%-24s %5s %6s %6s %5s %5s %5s %5s  %5s %5s %4s %4s %4s %4s  %5s %4s %4s %4s %3s %6s %5s" % (
        "screen", "text", "lit", "right%", "dE", "floor", "far%", "near",
        "none", "place", "spal", "row", "all", "unp",
        "places", "alike", "cols", "sets", "spr", "search", "plan"))
    total = {"lit": 0, "right": 0, "de": 0.0, "far": 0}
    kept = {}
    for path, screens in zip(args.files, refs):
        data = untelnet(open(path, "rb").read())
        shown = nesterm_screens(data)
        if len(shown) != len(screens):
            print("%s: %d screens on the C64, %d on NESterm" % (path, len(screens), len(shown)))
        for c64, nes in zip(screens, shown):
            figures = measure(c64, nes, to_nes, args.detail)
            why = figures["why"]
            lit = figures["lit"] or 1
            print("%-24s %5s %6d %6.2f %5.2f %5.2f %5.2f %5.1f  %5d %5d %4d %4d %4d %4d  %5d %4d "
                  "%4d %4d %3d %6d %5d" % (
                      c64["label"][:24], "same" if not figures["differ"] else figures["differ"],
                      figures["lit"], 100 * figures["right"] / lit, figures["de"],
                      figures["floor"], 100 * figures["far"] / lit, figures["nearest"],
                      why["none"], why["place"], why["spal"], why["row"], why["all"],
                      why["unpicked"], figures["places"], figures["alike"], figures["colours"],
                      figures["sets"], figures["sprites"], figures["times"]["search"],
                      figures["times"]["plan"]))
            if figures["stray"]:
                print("    %d unlit pixels not the background's" % figures["stray"])
            if args.detail:
                detail = figures["detail"]
                print("    colours used %s" % " ".join("%d:%d" % item for item in detail["used"]))
                print("    palettes %s; sprites' %s; rows with every sprite taken %d" % (
                    " | ".join(detail["palettes"]), " | ".join(detail["sprite palettes"]),
                    detail["rows full"]))
            if args.images:
                images(os.path.join(args.out, c64["label"] + ".png"), c64, nes, to_nes, figures)
            total["lit"] += figures["lit"]
            total["right"] += figures["right"]
            total["de"] += figures["de"] * figures["lit"]
            total["far"] += figures["far"]
            kept[c64["label"]] = {key: value for key, value in figures.items()
                                  if key not in ("wrong_map",)}
    lit = total["lit"] or 1
    print("%-24s %5s %6d %6.2f %5.2f %5s %5.2f" % (
        "all", "", total["lit"], 100 * total["right"] / lit, total["de"] / lit, "",
        100 * total["far"] / lit))
    if args.images:
        print("images in %s" % args.out)
    if args.json:
        with open(args.json, "w") as handle:
            json.dump(kept, handle, indent=1)


if __name__ == "__main__":
    main()
