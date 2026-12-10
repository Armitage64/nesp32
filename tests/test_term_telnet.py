"""TERM's terminal connected to a BBS: telnet's negotiation, the data both
ways, the connection's news on the screen, and a server faster than the
console held back rather than any of it lost."""

import nesp_proto as p
import pytest
from term_bbs import (BINARY, CLOSED, DO, DONT, ECHO, FAILED, IAC, LINEMODE, NAWS, NO_HOST,
                      NOP, OPEN, SB, SGA, TTYPE, WILL, WONT, Bbs)
from test_term import Console
from test_term_petscii import Shown, petscii

TERM = p.NESP_SVC_TERM
PETSCII, ASCII = 0, 1
TELNET, RAW = 0, 1
IDLE, CONNECTING, ONLINE = 0, 1, 2


@pytest.fixture
def term(stick):
    stick.term_demo(240)
    stick.term_settings_first(False)     # the terminal at once, not the settings
    stick.term_emulation(PETSCII)
    assert stick.hello(services=[TERM]).ok
    return stick


def lines(stick):
    shown = Shown(stick)
    return [shown.text(row).rstrip() for row in range(25)]


def online(term, protocol=TELNET):
    bbs = Bbs(term, telnet=protocol == TELNET)
    assert term.term_connect("bbs.example", 6400, protocol)
    bbs.tick()
    bbs.answer()
    bbs.tick()
    assert term.term_link == ONLINE
    return bbs


def test_it_calls_and_says_so(term):
    assert term.term_connect("bbs.example", 6400)
    assert term.tcp_target() == ("bbs.example", 6400)
    bbs = Bbs(term)
    bbs.tick()
    assert term.term_link == CONNECTING
    assert "CONNECTING TO BBS.EXAMPLE:6400" in lines(term)
    bbs.answer()
    bbs.tick()
    assert term.term_link == ONLINE and "CONNECTED" in lines(term)
    # Binary both ways asked for, and the window's size offered, at once.
    assert bbs.take_heard() == [(WILL, BINARY), (DO, BINARY), (WILL, NAWS)]


def test_the_demo_stops_when_it_calls(term):
    online(term)
    before = lines(term)
    for frame in range(60):
        term.tick(5000 + 16 * frame)
    assert lines(term) == before


@pytest.mark.parametrize("state, said", [(NO_HOST, "NO SUCH HOST"), (FAILED, "NO ANSWER")])
def test_a_call_that_fails_says_why(term, state, said):
    bbs = Bbs(term)
    assert term.term_connect("nowhere.example", 23)
    term.tcp = state
    bbs.tick()
    assert term.term_link == IDLE and said in lines(term)


def test_the_options_it_takes_and_those_it_refuses(term):
    bbs = online(term)
    bbs.take_heard()
    bbs.command(DO, BINARY)             # the answers to its own requests: not answered
    bbs.command(WILL, BINARY)
    bbs.command(DO, NAWS)
    bbs.tick()
    assert bbs.take_heard() == [(SB, bytes([NAWS, 0, 40, 0, 25]))]
    bbs.command(WILL, ECHO)
    bbs.command(WILL, SGA)
    bbs.command(DO, SGA)
    bbs.command(DO, TTYPE)
    bbs.command(SB, TTYPE, 1, IAC, 0xF0)        # SEND
    bbs.command(DO, LINEMODE)
    bbs.command(WILL, LINEMODE)
    bbs.tick()
    assert bbs.take_heard() == [(DO, ECHO), (DO, SGA), (WILL, SGA), (WILL, TTYPE),
                                (SB, bytes([TTYPE, 0]) + b"PETSCII"),
                                (WONT, LINEMODE), (DONT, LINEMODE)]
    bbs.command(WILL, ECHO)             # already on: nothing
    bbs.command(WONT, ECHO)             # off: agreed once
    bbs.command(WONT, ECHO)
    bbs.tick()
    assert bbs.take_heard() == [(DONT, ECHO)]


def test_a_server_that_answers_everything_does_not_loop(term):
    """A server that answers every request and every answer it does not
    expect, as some old ones do: the exchange ends."""
    bbs = online(term)
    rounds = 0
    while True:
        heard = bbs.take_heard()
        if not heard:
            break
        for verb, option in heard:
            if verb == WILL:
                bbs.command(DO, option)
            elif verb == DO:
                bbs.command(WILL, option)
            elif verb == WONT:
                bbs.command(DONT, option)
            elif verb == DONT:
                bbs.command(WONT, option)
        bbs.tick()
        rounds += 1
        assert rounds < 5


def test_what_comes_is_shown_without_telnets_commands(term):
    bbs = online(term)
    bbs.command(NOP)
    bbs.send(bytes([0x93]) + petscii("welcome") + bytes([0x0D, 0xFF]))   # CLR, and pi
    bbs.tick()
    shown = Shown(term)
    assert shown.text(0).startswith("WELCOME")
    assert shown.screen_codes[1][0] == 0x5E


def test_keys_go_to_the_server_as_a_c64s(term):
    bbs = online(term)
    bbs.command(DO, BINARY)
    bbs.tick()
    term.kbd_type(b"hi" + bytes((p.NESP_KEY_ENTER, p.NESP_KEY_ESCAPE, p.NESP_KEY_F1)))
    bbs.tick()
    assert bytes(bbs.typed) == bytes([0x48, 0x49, 0x0D, 0x03, 0x85])
    screen = lines(term)
    assert "HI" not in screen       # no echo of its own: the server's brings it


def test_a_return_is_cr_nul_until_binary_is_agreed(term):
    bbs = Bbs(term)
    term.term_connect("bbs.example", 23)
    bbs.answer()
    bbs.tick()
    term.kbd_type(bytes((p.NESP_KEY_ENTER,)))
    bbs.tick()
    assert bytes(bbs.typed) == b"\r\x00"
    bbs.command(DO, BINARY)
    bbs.tick()
    bbs.typed.clear()
    term.kbd_type(bytes((p.NESP_KEY_ENTER,)))
    bbs.tick()
    assert bytes(bbs.typed) == b"\r"


def test_raw_tcp_has_no_telnet(term):
    bbs = online(term, protocol=RAW)
    assert bbs.typed == bytearray()     # nothing offered
    bbs.send(bytes([0x93, 0xFF, 0xFF]))
    bbs.tick()
    assert Shown(term).screen_codes[0][:2] == [0x5E, 0x5E]


def test_the_server_closing_and_hanging_up_are_said(term):
    bbs = online(term)
    bbs.send(petscii("bye"))
    term.tcp = CLOSED
    bbs.tick(2)                         # what came before it closed, then the news
    screen = lines(term)
    assert any(line.startswith("BYE") for line in screen) and "DISCONNECTED" in screen
    assert term.term_link == IDLE
    online(term)
    term.term_hang_up()
    assert term.term_link == IDLE and "HUNG UP" in lines(term)


def test_a_server_faster_than_the_console_is_held_back_and_all_of_it_shown(term):
    """20 KB at once: the nesp32 reads only what its terminal has room
    for, the rest waits at the server, and the console shows every line."""
    term.term_emulation(ASCII)
    assert term.hello(services=[TERM]).ok
    console = Console(term)
    bbs = online(term)
    stream = b"".join(b"line %05d of the long text, all of it\r\n" % n for n in range(450))
    bbs.send(stream)
    held = False
    seen = set()
    from term_ppu import read_screen
    for frame in range(8000):
        bbs.tick()
        console.step()
        held = held or len(bbs.pending) > 0
        if frame % 8:
            continue                    # a line stays on the screen far longer
        for line in read_screen(console.ppu):
            if line.startswith("line ") and line.rstrip().endswith("all of it"):
                seen.add(int(line[5:10]))
        if not bbs.pending and 449 in seen:
            break
    print("%d frames" % frame)
    assert held
    assert seen == set(range(450))
