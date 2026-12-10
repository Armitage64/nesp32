"""The firmware's copy of NESterm's fonts (term_font.h), which TERM draws
tiles from to know which are alike, is the fonts' text as the ROM has it."""

import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..")
sys.path.insert(0, os.path.join(ROOT, "apps", "nesterm", "tools"))

import font  # noqa: E402


def test_term_font_h_is_made_from_the_fonts():
    path = os.path.join(ROOT, "firmware", "components", "nesp_services", "term_font.h")
    with open(path, "rb") as handle:
        kept = handle.read()
    assert kept == font.c_header(font.load_all()), \
        "remake it: apps/nesterm/tools/font.py --c " + path
