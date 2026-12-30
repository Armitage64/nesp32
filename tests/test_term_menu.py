"""TERM's settings screen: shown at a hello and by Select or Ctrl and
Escape; the settings changed with the keys or the controller; the phone
book kept over power-off; and a connection that goes on while it shows."""

import nesp
import nesp_proto as p
import pytest
from term_bbs import Bbs
from term_ppu import differences, read_screen
from test_term import Console
from test_term_petscii import Shown, petscii

TERM = p.NESP_SVC_TERM
IDLE, CONNECTING, ONLINE = 0, 1, 2
A, B, SELECT, START, UP, DOWN, LEFT, RIGHT = 0x80, 0x40, 0x20, 0x10, 0x08, 0x04, 0x02, 0x01


class Session:
    """A console, its nesp32 and the BBS, in frames."""

    def __init__(self, stick):
        self.stick = stick
        self.console = Console(stick)
        self.console.pad = 0
        self.bbs = Bbs(stick)

    def frames(self, count=1):
        for _ in range(count):
            self.bbs.tick()
            self.console.step()

    def type(self, *keys):
        """Keys typed, each a character or a NESP_KEY_*, a frame apart."""
        for key in keys:
            data = key.encode() if isinstance(key, str) else bytes((key,))
            self.stick.kbd_type(data)
            self.frames()

    def press(self, *buttons):
        """Buttons pressed and let go, a frame each."""
        for button in buttons:
            self.console.pad = button
            self.frames(2)
            self.console.pad = 0
            self.frames(2)

    def screen(self):
        """The console's screen, once nothing more comes to it."""
        quiet = 0
        for _ in range(600):
            self.bbs.tick()
            quiet = 0 if self.console.step() else quiet + 1
            if quiet == 3:
                return read_screen(self.console.ppu)
        raise AssertionError("still drawing")

    def choose(self, start):
        """Up, a line at a time, until the line that starts so is chosen."""
        for _ in range(40):
            line = self.line(start)
            if line is not None and line.startswith("> "):
                return
            self.type(p.NESP_KEY_UP)
        raise AssertionError("no line %r to choose" % start)

    def line(self, start):
        """The screen's line that starts so, after the marker's column."""
        for line in self.screen():
            if line[2:].startswith(start):
                return line
        return None


@pytest.fixture
def session(stick):
    stick.term_demo(0)
    assert stick.hello(services=[TERM]).ok
    return Session(stick)


def test_the_settings_screen_comes_first(session):
    assert session.stick.term_menu_on
    assert session.line("Host").startswith("> Host")
    assert session.line("Port").rstrip().endswith("23")
    assert session.line("Terminal").rstrip().endswith("PETSCII/40")
    assert session.line("Connect") is not None
    assert any(line.startswith("Phone book") for line in session.screen())


def test_a_host_and_port_typed_and_the_settings_changed(session):
    session.type(*"bbs.example")
    session.type(p.NESP_KEY_DOWN, p.NESP_KEY_BACKSPACE, p.NESP_KEY_BACKSPACE, *"6400")
    session.type(p.NESP_KEY_DOWN, p.NESP_KEY_LEFT)          # the protocol: Telnet, SSH, Raw TCP
    assert session.line("Host").rstrip().endswith("bbs.example")
    assert session.line("Port").rstrip().endswith("6400")
    assert session.line("Protocol").rstrip(" >").endswith("Raw TCP")
    session.press(DOWN, DOWN, RIGHT, RIGHT)                  # the speed, by the controller
    assert session.line("Speed").rstrip(" >").endswith("1200 baud")
    assert session.line("Charset") is None                   # the BBS chooses the set


def test_connect_calls_and_shows_the_terminal(session):
    session.type(*"bbs.example", p.NESP_KEY_ENTER)           # Enter on Host: the next line
    for _ in range(6):
        session.type(p.NESP_KEY_DOWN)
    assert session.line("Connect").startswith("> ")
    session.type(p.NESP_KEY_ENTER)
    stick = session.stick
    assert not stick.term_menu_on
    assert stick.tcp_target() == ("bbs.example", 23)
    session.bbs.answer()
    session.frames(2)
    assert stick.term_link == ONLINE
    assert any("CONNECTED" in line for line in session.screen())


def test_the_settings_screen_shows_again_when_opened_again_unchanged(session):
    """Closed and opened with nothing in it changed: still drawn again,
    over the terminal's screen."""
    assert session.line("Host") is not None
    session.press(B)
    assert not session.stick.term_menu_on
    assert session.line("Host") is None
    session.press(SELECT)
    assert session.stick.term_menu_on
    assert session.line("Host") is not None


def online(session):
    stick = session.stick
    stick.term_settings_first(False)
    assert stick.hello(services=[TERM]).ok
    session.console = Console(stick)
    session.console.pad = 0
    assert stick.term_connect("bbs.example", 6400)
    session.bbs.answer()
    session.frames(2)
    assert stick.term_link == ONLINE


def test_select_and_back_leave_the_connection_up_and_skip_nothing(session):
    online(session)
    session.press(SELECT)
    assert session.stick.term_menu_on
    assert session.line("Hang up") is not None
    session.bbs.send(petscii("while the settings showed") + bytes([0x0D]))
    session.frames(30)
    assert not any("WHILE THE" in line for line in session.screen())
    session.press(B)
    assert not session.stick.term_menu_on
    assert session.stick.term_link == ONLINE
    assert any(line.startswith("WHILE THE SETTINGS SHOWED") for line in session.screen())


def test_ctrl_and_escape_open_it_and_escape_closes_it(session):
    online(session)
    session.type(p.NESP_KEY_SELECT)
    assert session.stick.term_menu_on
    session.type(p.NESP_KEY_ESCAPE)
    assert not session.stick.term_menu_on
    assert session.bbs.typed == bytearray()     # neither went to the server


def test_hang_up_from_it(session):
    online(session)
    session.press(SELECT)
    assert session.line("Back to the terminal").startswith("> ")   # first, online
    session.choose("Hang up")
    session.type(p.NESP_KEY_ENTER)
    assert session.stick.term_link == IDLE
    assert session.line("Connect") is not None


def test_connect_starts_on_a_clean_screen(session):
    """The last call's text is not drawn again before the new one's."""
    session.type(*"bbs.example")
    session.choose("Connect")
    session.type(p.NESP_KEY_ENTER)
    session.bbs.answer()
    session.frames(2)
    assert session.stick.term_link == ONLINE
    session.bbs.send(petscii("the last call") + bytes([0x0D]))
    assert any(line.startswith("THE LAST CALL") for line in session.screen())
    session.press(SELECT)
    session.choose("Hang up")
    session.type(p.NESP_KEY_ENTER)
    session.choose("Connect")
    session.type(p.NESP_KEY_ENTER)
    assert not session.stick.term_menu_on
    for _ in range(120):
        session.frames()
        shown = read_screen(session.console.ppu)
        assert not any("THE LAST CALL" in line or "HUNG UP" in line for line in shown)
    assert any(line.startswith("CONNECTING TO") for line in session.screen())


def test_the_phone_book_is_kept_and_an_entry_fills_in_its_settings(session, stick_factory):
    session.type(*"bbs.example")
    session.choose("Save to the phone book")
    session.type(p.NESP_KEY_ENTER)
    assert any(line.startswith("Saved.") for line in session.screen())
    assert any("bbs.example:23 PETSCII" in line for line in session.screen())
    session.type(p.NESP_KEY_ESCAPE)             # leaving keeps them
    assert session.stick.term_settings_keeps >= 1
    # Another nesp32 with what this one kept, as if switched off and on.
    other = stick_factory()
    assert session.stick.term_settings_copy_to(other)
    other.term_demo(0)
    assert other.hello(services=[TERM]).ok
    fresh = Session(other)
    assert any("bbs.example:23 PETSCII" in line for line in fresh.screen())
    # Its host cleared, then the entry chosen: its settings come back.
    for _ in range(11):
        fresh.type(p.NESP_KEY_BACKSPACE)
    assert fresh.line("Host").rstrip() == "> Host"
    fresh.choose("bbs.example:23")
    fresh.type(p.NESP_KEY_ENTER)
    assert fresh.line("Host").rstrip().endswith("bbs.example")
    assert fresh.line("Connect").startswith("> ")


def test_an_entry_can_be_taken_out(session):
    session.type(*"bbs.example")
    session.choose("Save to the phone book")
    session.type(p.NESP_KEY_ENTER)
    session.choose("bbs.example:23")
    # On an entry, the screen says what Delete does.
    assert any(line.startswith("Enter: Connect  Delete: Remove entry")
               for line in session.screen())
    session.type(p.NESP_KEY_DELETE)
    assert not any("bbs.example:23" in line for line in session.screen())
    assert any(line.startswith("Taken out of the phone book.") for line in session.screen())


def test_a_new_nesp32s_book_has_the_default_bbses(session):
    screen = session.screen()
    assert any("petscii.retrobits.tv:64128 PETSCII" in line for line in screen)
    assert any("theoldnet.com:6400 PETSCII" in line for line in screen)
    assert any("8bitatari.com:23 PETSCII" in line for line in screen)
    session.choose("petscii.retrobits.tv:64128")
    session.type(p.NESP_KEY_ENTER)
    assert session.line("Host").rstrip().endswith("petscii.retrobits.tv")
    assert session.line("Port").rstrip().endswith("64128")
    assert session.line("Protocol").rstrip(" >").endswith("Telnet")


def test_save_and_delete_keep_the_book_at_once(session, stick_factory):
    """Saved, or taken out, the book is kept then, not only on leaving the
    settings: a nesp32 reset with the settings still showing has it."""
    def after_reset():
        other = stick_factory()
        assert session.stick.term_settings_copy_to(other)
        other.term_demo(0)
        assert other.hello(services=[TERM]).ok
        return Session(other).screen()

    session.type(*"bbs.example")
    session.choose("Save to the phone book")
    session.type(p.NESP_KEY_ENTER)
    assert any("bbs.example:23 PETSCII" in line for line in after_reset())
    session.choose("theoldnet.com:6400")
    session.type(p.NESP_KEY_DELETE)
    assert not any("theoldnet.com" in line for line in after_reset())


def test_a_book_kept_is_not_given_the_defaults_again(session, stick_factory):
    """The defaults are only a new nesp32's: taken out and kept, they stay
    out after switching off and on."""
    for host in ("petscii.retrobits.tv:64128", "theoldnet.com:6400", "8bitatari.com:23"):
        session.choose(host)
        session.type(p.NESP_KEY_DELETE)
    assert any(line.startswith("  (empty)") for line in session.screen())
    session.type(p.NESP_KEY_ESCAPE)             # leaving keeps them
    other = stick_factory()
    assert session.stick.term_settings_copy_to(other)
    other.term_demo(0)
    assert other.hello(services=[TERM]).ok
    fresh = Session(other)
    screen = fresh.screen()
    assert any(line.startswith("  (empty)") for line in screen)
    assert not any(host in line for line in screen
                   for host in ("retrobits.tv", "theoldnet.com", "8bitatari.com"))


def test_echo_shows_what_is_typed_at_once(session):
    online(session)
    session.press(SELECT)
    session.choose("Echo")
    session.type(p.NESP_KEY_RIGHT)              # echo on
    session.press(B)
    session.type("x")
    assert session.bbs.typed == bytearray(b"X")
    assert Shown(session.stick).screen_codes[Shown(session.stick).row][0] in (0x18,)


def test_the_display_speed_holds_the_text_back(session):
    online(session)
    session.press(SELECT)
    session.choose("Speed")
    session.type(p.NESP_KEY_RIGHT)              # 300 baud: 30 characters a second
    session.press(B)
    stick = session.stick
    session.bbs.send(petscii("a" * 200))
    session.frames(60)                          # a second
    shown = sum(1 for line in Shown(stick).screen_codes for cell in line if cell == 0x01)
    assert 20 <= shown <= 45


@pytest.fixture
def stick_factory():
    def make():
        return nesp.Stick()
    return make


def test_no_demo_and_no_help_line(session):
    """The demo is gone from the settings, offline Escape no longer starts
    it, and the help line at the bottom is gone. Speed's first choice is
    Maximum."""
    screen = session.screen()
    assert not any("Demo" in line for line in screen)
    assert not any(line.startswith("Arrows:") for line in screen)
    assert session.line("Speed").rstrip().endswith("Maximum")
    session.type(p.NESP_KEY_ESCAPE)             # back to the terminal, offline
    session.type(p.NESP_KEY_ESCAPE)             # once started the demo
    for _ in range(120):
        session.frames()
    assert not any(line.strip() for line in session.screen()[:5]), "something typed itself"


def test_arrows_round_a_setting_left_and_right_change(session):
    """The chosen line, if Left and Right change it, has its value between
    < and >; other lines and the host have none."""
    session.choose("Speed")
    assert session.line("Speed").rstrip() == "> Speed    < Maximum >"
    assert session.line("Echo").rstrip() == "  Echo       Off"
    session.type(p.NESP_KEY_RIGHT)
    assert session.line("Speed").rstrip() == "> Speed    < 300 baud >"
    session.choose("Host")
    assert session.line("Host").rstrip() == "> Host"
    assert not any("<" in line for line in session.screen())


@pytest.mark.parametrize("speed", [2, 3])         # 1200 and 2400 baud
def test_a_page_held_back_by_the_speed_is_drawn_in_its_colours_once(session, speed):
    """At 1200 and 2400 baud on the MiSTer, colours changed far more than
    at Maximum: the page came at once and went to the terminal a few
    characters a frame, its palettes chosen from its first lines and again
    as the rest went. Now they are chosen from the page the text waiting
    will leave: nothing drawn changes colour, and all of it comes."""
    from test_term_colour import colourful_lines, recoloured
    session.choose("Speed")
    for _ in range(speed):
        session.type(p.NESP_KEY_RIGHT)
    session.type(p.NESP_KEY_ESCAPE)
    stick, console = session.stick, session.console
    assert not stick.term_menu_on
    session.screen()
    stick.term_feed(bytes([0x93]) + b"".join(colourful_lines(5)))
    picture = console.ppu.picture()
    quiet = 0
    for frame in range(3000):
        drew = console.step()
        session.bbs.tick()
        after = console.ppu.picture()
        assert recoloured(picture, after, console.ppu.background) == 0, frame
        picture = after
        quiet = 0 if drew else quiet + 1
        if quiet > 120:
            break
    assert differences(console.ppu, Shown(stick)) == []


def test_speed_offers_maximum_and_300_to_2400(session):
    """9600 is gone: the console draws less than that, so it could only
    slow it. Right goes round Maximum, 300, 1200, 2400."""
    session.choose("Speed")
    seen = []
    for _ in range(5):
        seen.append(session.line("Speed").rstrip(" >").split("< ")[-1])
        session.type(p.NESP_KEY_RIGHT)
    assert seen == ["Maximum", "300 baud", "1200 baud", "2400 baud", "Maximum"]


def test_connect_says_how_to_come_back(session):
    session.choose("Connect")
    assert any(line.startswith("Ctrl-Esc: Return to Menu") for line in session.screen())
    session.choose("Port")
    assert not any(line.startswith("Ctrl-Esc") for line in session.screen())


def test_a_speed_kept_that_is_gone_is_maximum_and_the_book_is_kept(session, stick_factory):
    """A nesp32 that kept 9600 (the fifth Speed, gone now) gives Maximum,
    and keeps the rest: its phone book with it, not thrown away."""
    session.type(*"bbs.example")
    session.choose("Save to the phone book")
    session.type(p.NESP_KEY_ENTER)
    session.type(p.NESP_KEY_ESCAPE)             # leaving keeps them
    at_maximum = bytearray(session.stick.term_settings)
    session.press(SELECT)
    session.choose("Speed")
    session.type(p.NESP_KEY_RIGHT, p.NESP_KEY_RIGHT, p.NESP_KEY_RIGHT)     # 2400
    session.type(p.NESP_KEY_ESCAPE)
    at_2400 = bytearray(session.stick.term_settings)
    differ = [at for at in range(len(at_2400)) if at_2400[at] != at_maximum[at]]
    assert len(differ) == 1 and at_2400[differ[0]] == 3, differ
    at_2400[differ[0]] = 4                      # 9600, as a nesp32 before kept it
    other = stick_factory()
    other.term_settings = bytes(at_2400)
    other.term_demo(0)
    assert other.hello(services=[TERM]).ok
    fresh = Session(other)
    assert fresh.line("Speed").rstrip().endswith("Maximum")
    assert any("bbs.example:23 PETSCII" in line for line in fresh.screen())


def test_the_terminal_line_and_80_columns_told_to_the_server(session):
    """PETSCII/40, ASCII/40, ASCII/80 and ANSI/80, Left and Right; leaving
    at another width tells the server (NAWS) and draws in the wide font."""
    from term_bbs import DO, NAWS, SB
    online(session)
    session.bbs.command(DO, NAWS)
    session.frames(2)
    assert (SB, bytes([NAWS, 0, 40, 0, 25])) in session.bbs.take_heard()
    session.press(SELECT)
    session.choose("Terminal")
    names = []
    for _ in range(4):
        session.type(p.NESP_KEY_RIGHT)
        names.append(session.line("Terminal").split()[-2])     # between < and >
    assert names == ["ASCII/40", "ASCII/80", "ANSI/80", "PETSCII/40"]
    session.type(p.NESP_KEY_LEFT)
    assert "ANSI/80" in session.line("Terminal")
    session.press(B)
    assert not session.stick.term_menu_on
    session.frames(10)
    assert (SB, bytes([NAWS, 0, 80, 0, 25])) in session.bbs.take_heard()
    session.bbs.send(b"\x1b[2J\x1b[3;70Hwide")
    session.frames(60)                  # a page after a clear is held while it may still come
    assert session.console.ppu.font == p.NESP_TERM_FONT_WIDE
    assert read_screen(session.console.ppu, wide=True)[2][69:73] == "wide"
