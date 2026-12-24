"""The nesp32's files on ESP-IDF's wear levelling (firmware/main/wear.c):
no read or write crosses from one sector of the flash into the next, as
ESP-IDF's own code then loses part of it."""

import os
import shutil
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
WEAR = ROOT / "firmware" / "main" / "wear.c"
FIXTURES = Path(__file__).resolve().parent / "fixtures" / "wear"
IDF = Path(os.environ.get("IDF_PATH") or Path.home() / "esp" / "esp-idf")
LEVELLING = IDF / "components" / "wear_levelling"


def run(*command):
    return subprocess.run([str(part) for part in command], check=True,
                          capture_output=True, text=True).stdout


def test_each_piece_stays_inside_a_sector(tmp_path):
    program = tmp_path / "pieces"
    run("cc", "-Wall", "-Werror", "-I", FIXTURES, FIXTURES / "pieces.c", WEAR, "-o", program)
    lines = run(program).splitlines()
    pieces = ["3 2560 1536", "3 4096 4096", "3 8192 4096", "3 12288 272"]
    assert lines[:4] == pieces          # the write
    assert lines[4:8] == pieces         # the read
    assert lines[8] == "same"
    assert lines[9:] == ["3 0 4096", "3 4096 4096", "-1"]       # stops at an error, and says so


@pytest.fixture(scope="module")
def copy(tmp_path_factory):
    if not (LEVELLING / "WL_Flash.cpp").exists() or shutil.which("c++") is None:
        pytest.skip("needs ESP-IDF's source")
    folder = tmp_path_factory.mktemp("wear")
    run("cc", "-c", "-I", FIXTURES, WEAR, "-o", folder / "wear.o")
    run("c++", "-O2", "-std=gnu++17", "-w", "-I", FIXTURES,
        "-I", LEVELLING / "private_include", FIXTURES / "copy.cpp", folder / "wear.o",
        *(LEVELLING / name for name in ("WL_Flash.cpp", "WL_Ext_Perf.cpp",
                                       "WL_Ext_Safe.cpp", "crc32.cpp")),
        "-o", folder / "copy")
    return lambda wrapped: int(run(folder / "copy", int(wrapped)))


def test_a_file_copied_in_4_kb_pieces_comes_back_whole(copy):
    assert copy(True) == 0


def test_esp_idf_by_itself_still_loses_some_of_it(copy):
    """If this fails ESP-IDF may have put it right, and wear.c can go."""
    assert copy(False) > 0
