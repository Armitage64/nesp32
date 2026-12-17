#!/usr/bin/env python3
"""Screens for the 80-column test: can text 3 pixels wide be read?

    tools/wide_test.py OUT.bin [--png DIR]

Draws eight still screens from the CP437 fonts (fonts/cp437-3x8.txt and
cp437-4x8.txt), monochrome, as NESterm would lay them out: text from
column 1 of 32 tiles and row 2 of 30, 240 by 200 pixels. Four pictures,
each twice:

    80 columns of 3 pixels, letters touching: legible, cramped (a real
    NES by composite and the MiSTer by RGB, 2026-12-14); the art good
    60 columns of 4 pixels, a column of gap: comfortable, but not a width
    NESterm will have

(A narrow font, letters 2 pixels and a gap where they could be, was tried
too and read no better.)

The pictures: a BBS's menu, a message to read, ANSI-style art in blocks
and lines, and the character set with samples. A label for each is in the
border under the text, at 60 columns.

OUT.bin is the ROM's (nes/wide_test.s): for each screen, 8 KB, its 960
tiles' first planes (8 bytes each; the second plane is 0) and padding;
4 slots a picture, the last empty.
--png draws each screen to DIR, 3 times the size, to look at on the
computer before a television.
"""

import argparse
import os
import struct
import textwrap
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
FONTS = os.path.join(HERE, "..", "fonts")

COLUMNS = {3: 80, 4: 60}
LEFT, TOP = 8, 16                   # the text's first pixel: tile 1, row 2
REVERSE_ON, REVERSE_OFF = "\x01", "\x02"


def load_font(width):
    """{code: [8 strings of width '.'/'#']}."""
    path = os.path.join(FONTS, "cp437-%dx8.txt" % width)
    glyphs = {}
    with open(path) as handle:
        lines = [line.rstrip("\n") for line in handle]
    at = 0
    while at < len(lines):
        line = lines[at]
        at += 1
        if not line.startswith("@"):
            continue
        first = int(line[1:].strip(), 16)
        rows = [row.split(" ") for row in lines[at:at + 8]]
        at += 8
        for index in range(16):
            glyph = [row[index] for row in rows]
            if any(len(r) != width or set(r) - set(".#") for r in glyph):
                raise ValueError("%s: @ %02X + %d" % (path, first, index))
            glyphs[first + index] = glyph
    return glyphs


# --- the pictures, 80 columns by 25 lines, in Unicode -----------------------

def pad(text, width=80):
    if len(text.replace(REVERSE_ON, "").replace(REVERSE_OFF, "")) > width:
        raise ValueError("too long: %r" % text)
    return text + " " * (width - len(text.replace(REVERSE_ON, "").replace(REVERSE_OFF, "")))


def boxed(title, lines, width):
    top = "┌─ " + title + " " + "─" * (width - len(title) - 5) + "┐"
    body = ["│ " + pad(line, width - 4) + " │" for line in lines]
    return [top] + body + ["└" + "─" * (width - 2) + "┘"]


def menu():
    status = (" The Lamplight BBS │ Node 2 of 4 │ Mon 14 Dec 2026 21:47 │"
              " Time left: 58 min ")
    title = [
        "  █    ▄▀▄ █▄ ▄█ █▀▄ █   █ ▄▀▀ █ █ ▀█▀",
        "  █▄▄ █▀█ █ ▀ █ █▀  █▄▄ █ ▀▄█ █▀█  █   "
        "░▒▓ since 1989, still on the line ▓▒░",
    ]
    left = boxed("Main Menu", [
        "[M] Message bases          (12 new)",
        "[F] File areas             (3 new)",
        "[D] Door games",
        "[C] Chat with the sysop",
        "[W] Who is online",
        "[B] Bulletins and news",
        "[U] Your settings",
        "[G] Goodbye (log off)",
    ], 40)
    right = boxed("Today", [
        "Callers today:        41",
        "Messages posted:      17",
        "Uploads:               2",
        "Last caller: Wanderer of Leeds",
        "Oldest user: Margaret, 1991",
        "Top door: Trade Wars 2002",
        "Weather: 4°C, light rain",
        "",
    ], 39)
    lines = [REVERSE_ON + pad(status) + REVERSE_OFF, ""] + title + [""]
    lines += [l + " " + r for l, r in zip(left, right)]
    lines += [
        "",
        "  Bulletin #7: The file areas move to the new disk on Saturday morning; expect",
        "  them to be away from 08:00 to 11:30. Doors are not affected. -- Sysop",
        "",
        "  Command (M,F,D,C,W,B,U,G,?): _",
    ]
    return lines


MESSAGE = """\
Wanderer wrote, about old terminals on new televisions:

> Is it true that a composite picture can't show eighty columns? My old
> computer did, but only on its green monitor, never on the telly.

Mostly true. A television's picture is made from one signal carrying both
brightness and colour, and the colour rides on a 3.58 MHz wave. A column of
pixels only one dot wide is nearly as fine as that wave, so the set takes
it for colour: thin strokes blur, and fringe with rainbows that crawl as
you watch. Wide letters with a gap of one dot between them survive; letters
of three dots with no gap at all may not.

Try reading these: minimum, summer swimming, illicit lilies, 1Il| O0o,
"rn" and "m", WWW.MMM.NNN, (parens) [brackets] {braces} <angles>, and the
quick brown fox who jumps over the lazy dog at 9:41 on 12/14/2026.

THE QUICK BROWN FOX JUMPS OVER THE LAZY DOG, 0123456789 TIMES.
"""


def message(columns):
    header = [
        REVERSE_ON + pad(" Msg 1,204 of 1,377   General Chat", columns) + REVERSE_OFF,
        "From: Sysop                To: Wanderer",
        "Subj: Re: Old terminals on new TVs",
        "Date: 14 Dec 2026 21:10",
        "─" * columns,
    ]
    body = []
    for para in MESSAGE.split("\n\n"):
        lines = para.split("\n")
        if lines[0].startswith(">"):
            body += [line for line in lines]
        else:
            body += textwrap.wrap(" ".join(lines), columns - 1)
        body.append("")
    footer = REVERSE_ON + pad(" [R]eply  [N]ext  [P]revious  [Q]uit", columns) + REVERSE_OFF
    lines = header + body
    lines = lines[:24] + [""] * (24 - len(lines)) + [footer]
    return lines


def art():
    big = {     # 5 rows of 5 cells
        "N": ["██  █", "██▄ █", "█ ▀▄█",
              "█  ▀█", "█   █"],
        "E": ["█████", "██   ", "████ ",
              "██   ", "█████"],
        "S": ["▄███▄", "██   ", "▀███▄",
              "   ██", "▀███▀"],
        "T": ["█████", " ██  ", " ██  ",
              " ██  ", " ██  "],
        "R": ["████▄", "██  █", "████▀",
              "██ ▀▄", "██  █"],
        "M": ["█▄ ▄█", "██▀██", "██ ██",
              "██ ██", "██ ██"],
    }
    word = "NESTERM"
    logo = ["  " + " ".join(big[c][r] for c in word) for r in range(5)]
    shades = "░▒▓█▓▒░"
    lines = [
        "╔" + "═" * 78 + "╗",
    ]
    for row in logo:
        lines.append("║" + pad(row, 78) + "║")
    lines.append("╟" + "─" * 78 + "╢")
    ramp = ("░" * 10 + "▒" * 10 + "▓" * 10 + "█" * 18
            + "▓" * 10 + "▒" * 10 + "░" * 10)
    lines.append("║" + ramp + "║")
    # a moon and hills
    sky = [
        "       ▄███▄                         ·       *            ·          ",
        "      ███▓▒░        *         ·                         ▄▄        *    ",
        "      ███▓▒░                         ▄▄▄           ▄████▄            ",
        "       ▀███▀        ▄▄▄           ▄██▓▓██▄     ▄██▓▒▒▓██▄          ",
        "                ▄█▓▒▒▓█▄     ▄██▓▒░░▒▓██▄ ▄█▓▒░░  ░░▒▓█▄        ",
        "▄▄▄▄▄▄▄▄▄▄▄▄▄▄█▓▒░    ░▒▓█▄▄█▓▒░        ░▒▓█▒░          ░▒▓█▄▄▄▄▄▄▄",
    ]
    for row in sky:
        lines.append("║" + pad(row, 78) + "║")
    lines.append("╚" + "═" * 78 + "╝")
    # line drawing sampler
    table = [
        "┌───┬───┐  ╔═══╦═══╗  ╒═══╤═══╕  ╓───╥───╖   ▐█▌ ▀▄▀▄ ▄▀▄▀ ■ • ▲▼►◄",
        "│ 1 │ 2 │  ║ 1 ║ 2 ║  │ 1 │ 2 │  ║ 1 ║ 2 ║   ▐█▌ ░░░░ ▒▒▒▒ ▓▓▓▓ ████",
        "├───┼───┤  ╠═══╬═══╣  ╞═══╪═══╡  ╟───╫───╢   ▐█▌ ♥ ♦ ♣ ♠ ☺ ☻ ♪",
        "│ 3 │ 4 │  ║ 3 ║ 4 ║  │ 3 │ 4 │  ║ 3 ║ 4 ║   ▐█▌ ░▒▓█▓▒░",
        "└───┴───┘  ╚═══╩═══╝  ╘═══╧═══╛  ╙───╨───╜   ▐█▌ " + shades,
    ]
    lines.append("")
    lines += table
    return lines


def charset():
    lines = ["CP437    0 1 2 3 4 5 6 7 8 9 A B C D E F"]
    for high in range(16):
        cells = " ".join(bytes([high * 16 + low]).decode("cp437") if high * 16 + low >= 32
                         else "\x00" + chr(high * 16 + low) for low in range(16))
        lines.append("     %X_  %s" % (high, cells))
    lines += [
        "",
        "The quick brown fox jumps over the lazy dog. 0123456789",
        "THE QUICK BROWN FOX JUMPS OVER THE LAZY DOG! (#$%&*+-/:;<=>?@)",
        "mmmm wwww nnnn uuuu MMMM WWWW NNNN HHHH  il1|I! O0o rn m cl d",
        "Pack my box with five dozen liquor jugs; how vexingly quick daft zebras jump!",
        REVERSE_ON + " Reversed: the quick brown fox jumps over the lazy dog, 0123456789. " + REVERSE_OFF,
        "Café, naïve, über, niño, façade, Ångström, £5, ¥12, 3°C, ±1/2, πr², √2 ≈ 1.41",
    ]
    return lines


PICTURES = (("MENU", menu), ("MESSAGE", message), ("ART", art), ("CHARACTERS", charset))


def encode(line):
    """A line's (code, reversed) cells."""
    cells = []
    reverse = False
    raw = False
    for ch in line:
        if ch == REVERSE_ON:
            reverse = True
        elif ch == REVERSE_OFF:
            reverse = False
        elif ch == "\x00":
            raw = True
        elif raw:
            cells.append((ord(ch), reverse))
            raw = False
        elif ch in LOW:
            cells.append((LOW.index(ch) + 1, reverse))
        else:
            cells.append((ch.encode("cp437")[0], reverse))
    return cells


# Codes $01 to $1F as the PC draws them (Python's cp437 has them as controls).
LOW = ("☺☻♥♦♣♠•◘○◙♂♀♪♫☼"
       "►◄↕‼¶§▬↨↑↓→←∟↔▲▼")


def render(lines, width, label):
    """The 256 by 240 picture, a list of rows of 0 and 1."""
    font = load_font(width)
    columns = COLUMNS[width]
    picture = [[0] * 256 for _ in range(240)]

    def put(cells, x0, y0, glyphs, cell_width, limit):
        for column, (code, reverse) in enumerate(cells[:limit]):
            glyph = glyphs[code]
            for y in range(8):
                for x in range(cell_width):
                    lit = (glyph[y][x] == "#") != reverse
                    if lit:
                        picture[y0 + y][x0 + column * cell_width + x] = 1

    for row, line in enumerate(lines[:25]):
        put(encode(line), LEFT, TOP + 8 * row, font, width, columns)
    # the label, under the text, always at 60 columns
    put(encode(label), LEFT, TOP + 8 * 25 + 4, load_font(4), 4, 60)
    return picture


# The ROM's modes, by A: (cell width, the label's name).
MODES = ((3, "80 COLS, 3 PX"), (4, "60 COLS, 4 PX"))
SLOTS = 4                           # banks a picture: its MODES, then empty ones


def screens():
    """[(name, picture)] in the ROM's order: SLOTS a picture, its MODES
    and empty ones (None), so that screen = picture * SLOTS + mode."""
    out = []
    for number, (name, make) in enumerate(PICTURES):
        for width, title in MODES:
            columns = COLUMNS[width]
            lines = make(columns) if make is message else make()
            label = "%s  %d/4 %-10s A:WIDTH \x1b\x1a:PICTURE SEL:COLOUR" % (
                title, number + 1, name)
            out.append(("%d-%s-%d" % (number + 1, name.lower(), columns),
                        render(lines, width, label)))
        if number < len(PICTURES) - 1:
            out += [(None, None)] * (SLOTS - len(MODES))
    return out


def tiles(picture):
    """960 tiles' first planes, 8 KB with padding."""
    out = bytearray()
    for ty in range(30):
        for tx in range(32):
            for y in range(8):
                byte = 0
                for x in range(8):
                    if picture[ty * 8 + y][tx * 8 + x]:
                        byte |= 0x80 >> x
                out.append(byte)
    return bytes(out) + b"\0" * (8192 - len(out))


def png(picture, scale=3):
    height, width = len(picture), len(picture[0])
    raw = bytearray()
    for row in picture:
        line = bytearray([0])
        for pixel in row:
            line.extend((0xEC, 0xEE, 0xEC) * scale if pixel else (0, 0, 0) * scale)
        raw.extend(bytes(line) * scale)

    def chunk(kind, data):
        return (struct.pack(">I", len(data)) + kind + data
                + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF))
    return (b"\x89PNG\r\n\x1a\n"
            + chunk(b"IHDR", struct.pack(">IIBBBBB", width * scale, height * scale, 8, 2, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(bytes(raw), 9)) + chunk(b"IEND", b""))


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("out")
    parser.add_argument("--png", metavar="DIR", help="draw each screen to DIR")
    args = parser.parse_args()
    all_screens = screens()
    with open(args.out, "wb") as handle:
        for _, picture in all_screens:
            handle.write(tiles(picture) if picture else b"\0" * 8192)
    if args.png:
        os.makedirs(args.png, exist_ok=True)
        for name, picture in all_screens:
            if not picture:
                continue
            with open(os.path.join(args.png, name + ".png"), "wb") as handle:
                handle.write(png(picture))


if __name__ == "__main__":
    main()
