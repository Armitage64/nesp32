import atexit
import os
import shutil
import subprocess
import sys
import tempfile

import pytest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..")
sys.path.insert(0, os.path.join(ROOT, "tools"))
sys.path.insert(0, HERE)

# The ROM's host is a nesp32, whose firmware is at the top of this
# repository. Its link and services are built for this computer, into a
# directory of their own, and the tests run the ROM against them. The
# console, the serial line and the model of TERM's screen are its tests'
# too (tests/console.py, tests/wire.py and tests/term_ppu.py there).
NESP32 = os.path.abspath(os.environ.get("NESP32", os.path.join(ROOT, "..", "..")))
NESP_BUILD = tempfile.mkdtemp(prefix="nesterm-nesp32-")
atexit.register(shutil.rmtree, NESP_BUILD, ignore_errors=True)
subprocess.run(["make", "-s", "BUILD=%s" % NESP_BUILD, "proto", "host"], cwd=NESP32, check=True)
os.environ["NESP_BUILD"] = NESP_BUILD
sys.path.insert(0, NESP_BUILD)
sys.path.insert(0, os.path.join(NESP32, "host"))
sys.path.insert(0, os.path.join(NESP32, "tests"))


@pytest.fixture(scope="session")
def rom(tmp_path_factory):
    """(ROM path, labels path), built from this tree."""
    if not (shutil.which("ca65") and shutil.which("ld65")):
        pytest.skip("cc65 not installed")
    build = tmp_path_factory.mktemp("nesterm_build")
    subprocess.run(["make", "-s", "BUILD=%s" % build, "NESP32=%s" % NESP32,
                    "NESP_BUILD=%s" % NESP_BUILD, "verify"], cwd=ROOT, check=True)
    return str(build / "nesterm.nes"), str(build / "nesterm.labels")


@pytest.fixture
def nesterm(rom):
    """Make a console on the ROM with a nesp32: nesterm(**options) is a
    Session."""
    from session import Session

    def make(**options):
        return Session(rom[0], rom[1], **options)
    return make
