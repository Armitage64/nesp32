"""NESterm's ROM on py65, joined by the serial line model to a nesp32.

The console and the line are nesp32's own tests' (its tests/console.py, with
its MMC5, and tests/wire.py), and the nesp32's end is its firmware's code,
built for this computer. The screen the console shows is
drawn from its PPU's memory by nesp32's tests/term_ppu.py, and what it
should be by a Terminal there, fed the same text as the nesp32.
"""

import nesp
import nesp_proto as p
from console import Console
from term_ppu import Ppu, Terminal, differences, glyph
from wire import link

PPUCTRL_ON = 0x88
QUIET_FRAMES = 8                    # with no new batch: the nesp32 has nothing more
MESSAGE_ROWS = (11, 13)             # the text's rows a message has (nesterm.s's MESSAGE_ROW)


class Session:
    def __init__(self, rom_path, labels_path, demo=0, **port_options):
        self.c = Console(rom_path, labels_path)
        self.stick, self.port = link(self.c, nesp.Stick, **port_options)
        self.stick.term_demo(demo)
        self.stick.term_settings_first(False)     # the terminal at once, not the settings
        self.stick.term_emulation(1)     # ASCII: the test's Terminal is a plain one
        self.stick.kbd_state = p.NESP_KEYBOARD_CONNECTED   # no message about one
        self.terminal = Terminal()

    def run(self, frames=1):
        self.c.run(frames)

    def run_until(self, condition, frames=600):
        for count in range(frames):
            if condition():
                return count
            self.run(1)
        raise AssertionError("still waiting after %d frames" % frames)

    def feed(self, data):
        """Text from the connection: to the nesp32's terminal, and to the
        one the test keeps."""
        self.stick.term_feed(data)
        self.terminal.feed(data)

    @property
    def greeted(self):
        return self.c.byte("greeted") != 0

    def settle(self, frames=900):
        """Frames until the console shows the terminal's screen and the
        nesp32 has had nothing more to send for QUIET_FRAMES."""
        start = len(self.c.frames)
        self.run_until(lambda: self.greeted, frames)
        last = None
        still = 0                   # frames in a row with no new batch
        drawn = None
        for _ in range(frames):
            self.run(1)
            applied = self.c.byte("applied")
            still = still + 1 if (applied == last and self.c.byte("staged") == 0
                                     and self.c.byte("drawn") == 0) else 0
            last = applied
            if still == 1 and drawn is None and not self.differences():
                drawn = len(self.c.frames) - start - 1
            if still == QUIET_FRAMES and drawn is not None:
                return drawn
        raise AssertionError("still drawing after %d frames: %s"
                             % (frames, self.differences()))

    def ppu(self):
        """The console's PPU as term_ppu.Ppu, to draw its picture."""
        ppu = Ppu()
        ppu.vram[:] = self.c.vram
        ppu.chr[:] = self.c.chr_ram
        ppu.exram[:] = self.c.exram
        ppu.scroll = self.c.byte("scroll_y") // 8
        return ppu

    def differences(self):
        return differences(self.ppu(), self.terminal)

    def message(self):
        """The ROM's message before the nesp32 takes over: its two lines,
        read from the screen in the upper case font, stripped."""
        glyphs = {}
        for code in range(0x40):
            rows = glyph(code, p.NESP_TERM_FONT_UPPER)
            shape = tuple(bool(rows[y] & 0x80 >> x) for y in range(8) for x in range(6))
            glyphs.setdefault(shape, chr(code + 0x40) if 1 <= code <= 26 else chr(code))
        lit = self.ppu().lit()
        lines = []
        for row in MESSAGE_ROWS:
            line = ""
            for column in range(p.NESP_TERM_COLUMNS):
                shape = tuple(lit[8 * row + y][6 * column + x] for y in range(8) for x in range(6))
                line += glyphs.get(shape, "?")
            lines.append(line.strip())
        return lines
