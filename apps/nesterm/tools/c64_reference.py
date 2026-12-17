#!/usr/bin/env python3
"""What a C64 shows for PETSCII as a BBS sends it: each .seq printed by
the KERNAL's CHROUT in VICE, as a terminal on a C64 prints it, and its
screen kept.

    c64_reference.py SEQ... --out DIR

Run with the c64-test-harness's Python (~/.local/share/c64-test-harness/
venv/bin/python3): it starts one VICE (x64sc, PAL, in warp) through the
harness and, for each file, writes
DIR/NAME.c64.json (NAME.N.c64.json for its Nth screen, counted from 1,
when it has more than one: the screen before each CLR, and the last, as
tools/colour_check.py counts them; those with nothing on them are not
counted):

- "screen", "colours": screen memory ($0400) and colour memory ($D800,
  its low 4 bits), 1,000 bytes each, as hex;
- "lower": whether the lower case set is on ($D018 bit 1);
- "palette": the C64's 16 colours, as RGB, and "palette_name" which they
  are (--palette: a VICE palette file, colodore by default, its colours
  as the file has them);
- "picture": the 320 by 200 pixels of the text, each a colour 0 to 15,
  as hex, from VICE's own frame.

The screen starts as NESterm's does at Connect: black border and
background, white text, the upper case set, not reversed, cleared. Quote
mode and insert mode are turned off after each character, as a C64
terminal program does (a BBS's quote is not a program's), and the cursor
does not blink while it prints.

tools/colour_check.py runs this when a reference is missing.
"""

import argparse
import json
import os
import shutil
import sys
import time

from c64_test_harness import ViceConfig, ViceInstanceManager, goto, jsr, read_bytes, \
    wait_for_text, write_bytes

DATA = 0x2000
CODE = 0xC000
PRINT = CODE + 0x40                 # CHROUT each byte from ($FB) to (END)
IDLE = CODE + 0x100                 # JMP to itself: the screen left alone while VICE draws it
END = 0xFD                          # the data's end, in zero page
CLR = 0x93


def routine():
    """At CODE, set up the screen; at PRINT, CHROUT each byte from ($FB)
    to (END)."""
    code = bytearray()
    code += bytes([0xA9, 0x01, 0x85, 0xCC])                 # LDA #1, STA $CC: no blinking
    code += bytes([0xA9, 0x00, 0x8D, 0x20, 0xD0, 0x8D, 0x21, 0xD0])     # black, black
    code += bytes([0xA9, 0x01, 0x8D, 0x86, 0x02])           # white text
    code += bytes([0xA9, 0x15, 0x8D, 0x18, 0xD0])           # the upper case set
    code += bytes([0xA9, 0x00, 0x85, 0xD4, 0x85, 0xD8, 0x85, 0xC7])  # quote, insert, reverse off
    code += bytes([0x20, 0x44, 0xE5])                       # JSR $E544: clear the screen
    code += bytes([0x60])                                   # RTS
    assert len(code) <= PRINT - CODE
    code += bytes(PRINT - CODE - len(code))
    loop = len(code)
    code += bytes([0xA5, 0xFB, 0xC5, END, 0xD0, 0x07])      # at the end?
    code += bytes([0xA5, 0xFC, 0xC5, END + 1, 0xD0, 0x01])
    code += bytes([0x60])                                   # RTS
    code += bytes([0xA0, 0x00, 0xB1, 0xFB])                 # LDY #0, LDA ($FB),Y
    code += bytes([0x20, 0xD2, 0xFF])                       # JSR CHROUT
    code += bytes([0xA9, 0x00, 0x85, 0xD4, 0x85, 0xD8])     # quote and insert off
    code += bytes([0xE6, 0xFB, 0xD0, 0x02, 0xE6, 0xFC])     # the next
    code += bytes([0x4C, (CODE + loop) & 0xFF, (CODE + loop) >> 8])  # JMP loop
    return bytes(code)


def untelnet(data):
    """The data a telnet stream carries, its commands taken out (a .seq
    has none, a capture of a session may)."""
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


def frame_after(transport):
    """VICE's frame once the C64 has idled a moment: (width, pixels)."""
    goto(transport, IDLE)
    time.sleep(0.3)
    frame = transport.read_framebuffer()
    assert frame["bpp"] == 8, frame["bpp"]
    return frame["debug_rect"][2], frame["bytes"]


def text_window(transport):
    """Where the text's 320 by 200 pixels are in VICE's frame: the black
    of an empty screen inside a white border."""
    write_bytes(transport, 0x00CC, bytes([1]))        # no cursor
    write_bytes(transport, 0xD020, bytes([1]))
    write_bytes(transport, 0xD021, bytes([0]))
    jsr(transport, 0xE544)
    width, data = frame_after(transport)
    write_bytes(transport, 0xD020, bytes([0]))
    height = len(data) // width
    border = [y for y in range(height) if 1 in data[y * width:(y + 1) * width]]
    line = data[border[0] * width:(border[0] + 1) * width]
    first, last = line.index(1), width - 1 - line[::-1].index(1)
    inside = [y for y in border if 0 in data[y * width + first:y * width + last]]
    top = inside[0]
    left = data.index(0, top * width + first) - top * width
    assert len(inside) == 200 and data[top * width + left + 319] == 0 \
        and data[top * width + left + 320] == 1, "no text window of 320 by 200"
    return width, left, top


def picture(transport, window):
    """The text's 320 by 200 pixels, each a VIC colour, from VICE's frame."""
    width, left, top = window
    _, data = frame_after(transport)
    out = bytearray()
    for y in range(200):
        start = (top + y) * width + left
        out += bytes(pixel & 15 for pixel in data[start:start + 320])
    return bytes(out)


def palette_file(name):
    """A VICE palette file's 16 colours, as the file has them: VICE shows
    them through its CRT model's settings (saturation and the rest), which
    are its own, not the C64's."""
    where = os.path.join(os.path.dirname(os.path.realpath(shutil.which("x64sc"))), "..",
                         "share", "vice", "C64", name + ".vpl")
    if not os.path.exists(where):
        where = os.path.join("/opt/homebrew/share/vice/C64", name + ".vpl")
    colours = []
    for line in open(where):
        words = line.split("#")[0].split()
        if len(words) >= 3:
            colours.append([int(word, 16) for word in words[:3]])
    assert len(colours) == 16, where
    return colours


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("seqs", nargs="+")
    parser.add_argument("--out", required=True)
    parser.add_argument("--palette", default="colodore",
                        help="VICE's palette file for the C64's colours (default colodore, "
                        "Pepto's of 2017; \"internal\" for VICE's own, made by its CRT model)")
    args = parser.parse_args()
    os.makedirs(args.out, exist_ok=True)
    extra = [] if args.palette == "internal" else \
        ["-VICIIextpal", "-VICIIpalette", args.palette + ".vpl"]
    config = ViceConfig(warp=True, ntsc=False, sound=False, extra_args=extra)
    with ViceInstanceManager(config=config) as manager:
        instance = manager.acquire()
        transport = instance.transport
        if wait_for_text(transport, "READY.", timeout=60.0, verbose=False) is None:
            sys.exit("VICE did not come to READY.")
        write_bytes(transport, CODE, routine())
        write_bytes(transport, IDLE, bytes([0x4C, IDLE & 0xFF, IDLE >> 8]))
        window = text_window(transport)
        palette = [list(rgb) for rgb in transport.read_palette()][:16]
        if args.palette != "internal":
            palette = palette_file(args.palette)
        for path in args.seqs:
            data = untelnet(open(path, "rb").read())
            if len(data) > 0x9000 - DATA:
                sys.exit("%s: too long" % path)
            write_bytes(transport, DATA, data)
            jsr(transport, CODE)
            stops = [at for at, byte in enumerate(data) if byte == CLR] + [len(data)]
            name = os.path.splitext(os.path.basename(path))[0]
            screens = []
            start = 0
            for stop in stops:
                write_bytes(transport, 0xFB, bytes([(DATA + start) & 0xFF, (DATA + start) >> 8]))
                end = DATA + stop
                write_bytes(transport, END, bytes([end & 0xFF, end >> 8]))
                jsr(transport, PRINT, timeout=60.0)
                start = stop
                screen = read_bytes(transport, 0x0400, 1000)
                if all(code in (0x20, 0x60) for code in screen):
                    continue
                colours = bytes(b & 15 for b in read_bytes(transport, 0xD800, 1000))
                lower = bool(read_bytes(transport, 0xD018, 1)[0] & 2)
                shown = picture(transport, window)
                screens.append({"seq": os.path.abspath(path), "screen": screen.hex(),
                                "colours": colours.hex(), "lower": lower, "palette": palette,
                                "palette_name": args.palette,
                                "picture": shown.hex()})
            for number, screen in enumerate(screens, 1):
                label = name if len(screens) == 1 else "%s.%d" % (name, number)
                with open(os.path.join(args.out, label + ".c64.json"), "w") as handle:
                    json.dump(screen, handle)
                print(label)
        manager.release(instance)


if __name__ == "__main__":
    main()
