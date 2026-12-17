"""TERM by SSH, as the settings screen and the terminal have it, on a
board whose hal has SSH (the S3's): the Protocol and Key lines; the
login at the terminal, as an SSH client's: "login as:" at each login,
then the server's own prompts (its password's) asked there and
the answers never shown or kept; the login the hal is asked for; the
server's key trusted the first time and refused when it changes; and the
terminal's size told when it changes. The session itself is nesp_ssh's
(tests/test_ssh.py); here the test is the hal."""

import base64
import hashlib

import nesp_proto as p
import pytest
from test_term_menu import IDLE, ONLINE, Session

TERM = p.NESP_SVC_TERM
CONNECTING_TCP, OPEN, KEY_CHANGED, LOGIN_FAILED, SSH_FAILED = 1, 2, 6, 7, 8
PETSCII, ASCII, ASCII80, ANSI80 = 0, 1, 2, 3
CONNECTING = 1
KEY = hashlib.sha256(b"a server's key").digest()
OTHER_KEY = hashlib.sha256(b"another server's key").digest()


def fingerprint(key):
    return "SHA256:" + base64.b64encode(key).decode().rstrip("=")


@pytest.fixture
def session(stick):
    stick.term_demo(0)
    assert stick.hello(services=[TERM]).ok
    return Session(stick)


def to_ssh(session, host="shell.example"):
    """The settings for host by SSH: the Connect line chosen."""
    session.choose("Host")
    session.type(*host)
    session.choose("Protocol")
    session.type(p.NESP_KEY_RIGHT)
    session.choose("Connect")


def connect(session, user="nes"):
    """Connect, and the name typed at "login as:": the hal asked to open."""
    session.type(p.NESP_KEY_ENTER, *user, p.NESP_KEY_ENTER)


def answer_prompt(session, answer="hunter2", prompt="nes's password: ", echo=False):
    """The server asks (through the hal), and the answer is typed at the terminal."""
    session.stick.ssh_ask(prompt, echo)
    session.frames(2)
    session.type(*answer, p.NESP_KEY_ENTER)


def logged_in(session, key=KEY):
    session.stick.ssh_set_key(key)
    session.bbs.answer()
    session.frames(2)


def text(session):
    """The screen, a few frames on: a prompt ends no line, and the console
    draws it a frame or two after the line before it."""
    session.frames(20)
    return "\n".join(session.screen())


def test_ssh_is_a_protocol_with_its_port_and_key(session):
    assert session.line("Key") is None
    session.choose("Protocol")
    session.type(p.NESP_KEY_RIGHT)
    assert session.line("Protocol").rstrip(" >").endswith("SSH")
    assert session.line("Port").rstrip().endswith("22")
    assert session.line("Key").rstrip().endswith("(not set)")
    assert session.line("User") is None                     # asked at each login
    session.choose("Protocol")
    session.type(p.NESP_KEY_LEFT)                           # back to telnet
    assert session.line("Port").rstrip().endswith("23")
    assert session.line("Key") is None


def test_a_board_without_ssh_does_not_offer_it(stick):
    stick.ssh_able(False)
    stick.term_demo(0)
    assert stick.hello(services=[TERM]).ok
    session = Session(stick)
    session.choose("Protocol")
    session.type(p.NESP_KEY_RIGHT)
    assert session.line("Protocol").rstrip(" >").endswith("Raw TCP")


def test_connect_asks_login_as_at_the_terminal(session):
    to_ssh(session)
    session.type(p.NESP_KEY_ENTER)
    stick = session.stick
    assert not stick.term_menu_on
    assert "LOGIN AS:" in text(session).upper()
    assert stick.ssh_opens == 0                             # not until it is typed
    session.type(*"nes", p.NESP_KEY_ENTER)
    assert stick.ssh_opens == 1
    assert stick.tcp_target() == ("shell.example", 22)
    assert stick.ssh_login()["user"] == "nes"
    assert "LOGIN AS: NES" in text(session).upper()         # shown as it was typed
    assert stick.ssh_login() == {"user": "nes", "term": "PETSCII", "columns": 40, "rows": 25,
                                 "key": None}


def test_the_servers_prompt_is_asked_at_the_terminal_and_its_answer_hidden(session):
    to_ssh(session)
    connect(session)
    stick = session.stick
    stick.ssh_ask("nes's password: ")
    session.frames(2)
    assert "NES'S PASSWORD:" in text(session).upper()
    session.type(*"hunter2")
    shown = text(session).upper()
    assert "PASSWORD: *******" in shown and "HUNTER2" not in shown
    assert stick.ssh_answers() == []                        # not until Enter
    session.type(p.NESP_KEY_ENTER)
    assert stick.ssh_answers() == ["hunter2"]
    assert stick.tcp_take() == b""                          # never the server's bytes


def test_a_prompt_that_may_echo_shows_what_is_typed_and_backspace_takes_it_back(session):
    to_ssh(session)
    connect(session)
    stick = session.stick
    stick.ssh_ask("Verification code: ", echo=True)
    session.frames(2)
    session.type(*"1235", p.NESP_KEY_BACKSPACE, *"4")
    assert "CODE: 1234" in text(session).upper()
    session.type(p.NESP_KEY_ENTER)
    assert stick.ssh_answers() == ["1234"]


def test_each_prompt_in_turn(session):
    to_ssh(session)
    connect(session)
    answer_prompt(session, "wrong")
    answer_prompt(session, "right")
    assert session.stick.ssh_answers() == ["wrong", "right"]


def test_escape_at_a_prompt_hangs_up(session):
    to_ssh(session)
    connect(session)
    session.stick.ssh_ask("nes's password: ")
    session.frames(2)
    session.type(*"half", p.NESP_KEY_ESCAPE)
    assert session.stick.term_link == IDLE
    assert session.stick.ssh_answers() == []
    assert "HUNG UP" in text(session).upper()


def test_escape_at_login_as_does_not_connect(session):
    to_ssh(session)
    session.type(p.NESP_KEY_ENTER, *"ne", p.NESP_KEY_ESCAPE)
    assert session.stick.ssh_opens == 0
    assert "NOT CONNECTED" in text(session).upper()
    session.type(*"ls")                                     # typed on the screen, as idle
    assert session.stick.ssh_opens == 0


@pytest.mark.parametrize("emulation, term, columns", [(ASCII, "dumb", 40),
                                                      (ASCII80, "dumb", 80),
                                                      (ANSI80, "ansi", 80)])
def test_the_terminal_type_and_size_by_emulation(session, emulation, term, columns):
    session.choose("Terminal")
    for _ in range(emulation):
        session.type(p.NESP_KEY_RIGHT)
    to_ssh(session)
    connect(session)
    login = session.stick.ssh_login()
    assert (login["term"], login["columns"], login["rows"]) == (term, columns, 25)


def test_the_first_login_trusts_the_servers_key_and_keeps_it(session):
    to_ssh(session)
    session.choose("Save to the phone book")
    session.type(p.NESP_KEY_ENTER)
    session.choose("Connect")
    connect(session)
    answer_prompt(session)
    logged_in(session)
    stick = session.stick
    assert stick.term_link == ONLINE
    shown = text(session).upper()
    assert "TRUSTED FROM NOW ON" in shown
    assert "LOGGED IN" in shown
    session.press(0x20)                                     # Select: the settings
    assert fingerprint(KEY)[:24] in session.line("Key")
    session.choose("Key")
    shown = text(session)
    assert fingerprint(KEY)[:40] in shown and fingerprint(KEY)[40:] in shown
    assert "Delete: Remove key" in shown
    # The phone book's entry has it too: chosen, then called again, it is the
    # key asked for.
    session.choose("Hang up")
    session.type(p.NESP_KEY_ENTER)
    session.choose("shell.example:22")
    session.type(p.NESP_KEY_ENTER)
    session.choose("Connect")
    connect(session)
    assert stick.ssh_opens == 2
    assert stick.ssh_login()["key"] == KEY


def test_a_changed_key_is_refused_and_can_be_forgotten(session):
    to_ssh(session)
    connect(session)
    logged_in(session)
    stick = session.stick
    session.press(0x20)
    session.choose("Hang up")
    session.type(p.NESP_KEY_ENTER)
    session.choose("Connect")
    connect(session)
    assert stick.ssh_login()["key"] == KEY
    stick.ssh_set_key(OTHER_KEY)
    stick.tcp = KEY_CHANGED
    session.frames(2)
    assert stick.term_link == IDLE
    shown = text(session).upper()
    assert "THE SERVER'S KEY HAS CHANGED" in shown and "NOT LOGGED IN" in shown
    # Still the old one in the settings, until it is forgotten.
    session.press(0x20)
    assert fingerprint(KEY)[:24] in session.line("Key")
    session.choose("Key")
    session.type(p.NESP_KEY_DELETE)
    assert session.line("Key").rstrip().endswith("(not set)")
    session.choose("Connect")
    connect(session)
    assert stick.ssh_login()["key"] is None


@pytest.mark.parametrize("state, said", [(LOGIN_FAILED, "LOGIN REFUSED"),
                                         (SSH_FAILED, "THE SSH SESSION FAILED")])
def test_a_refused_login_and_a_failed_session_are_said(session, state, said):
    to_ssh(session)
    connect(session)
    answer_prompt(session)
    session.stick.tcp = state
    session.frames(2)
    assert session.stick.term_link == IDLE
    assert said in text(session).upper()


def test_a_prompt_left_unanswered_goes_when_the_login_ends(session):
    to_ssh(session)
    connect(session)
    session.stick.ssh_ask("nes's password: ")
    session.frames(2)
    session.type(*"hun")
    session.stick.tcp = LOGIN_FAILED                        # the server gave up waiting
    session.frames(2)
    session.type(*"ls")                                     # on the screen, not an answer
    session.type(p.NESP_KEY_ENTER)
    assert session.stick.ssh_answers() == []


def test_a_new_host_forgets_the_key(session):
    to_ssh(session)
    connect(session)
    logged_in(session)
    session.press(0x20)
    session.choose("Host")
    session.type(p.NESP_KEY_BACKSPACE)
    assert session.line("Key").rstrip().endswith("(not set)")


def test_80_columns_chosen_while_logged_in_are_told_to_the_server(session):
    to_ssh(session)
    connect(session)
    logged_in(session)
    session.press(0x20)
    session.choose("Terminal")
    session.type(p.NESP_KEY_LEFT)                           # ANSI/80
    session.type(p.NESP_KEY_ESCAPE)
    assert session.stick.ssh_resizes() == (1, (80, 25))


def test_bytes_go_as_they_are_with_no_telnet(session):
    to_ssh(session)
    connect(session)
    session.bbs.telnet = False
    logged_in(session)
    session.bbs.send(bytes([0xFF]) + b"hello")              # telnet's IAC would be taken
    session.frames(4)
    session.type(*"ls")
    assert bytes(session.bbs.typed) == b"LS"        # PETSCII's: and no telnet of NESterm's



def trusted_in_the_book(session):
    """An SSH entry saved, and its server's key trusted at a first login."""
    to_ssh(session)
    session.choose("Save to the phone book")
    session.type(p.NESP_KEY_ENTER)
    session.choose("Connect")
    connect(session)
    logged_in(session)
    session.press(0x20)
    session.choose("Hang up")
    session.type(p.NESP_KEY_ENTER)


def test_the_books_key_is_taken_when_the_host_is_typed_and_not_overwritten(session):
    trusted_in_the_book(session)
    stick = session.stick
    session.choose("Host")
    for _ in "shell.example":
        session.type(p.NESP_KEY_BACKSPACE)
    assert session.line("Key").rstrip().endswith("(not set)")
    session.type(*"shell.example")                          # typed, not chosen from the book
    assert fingerprint(KEY)[:24] in session.line("Key")
    session.choose("Connect")
    connect(session)
    assert stick.ssh_login()["key"] == KEY                  # only the key trusted is taken
    stick.ssh_set_key(OTHER_KEY)
    stick.tcp = KEY_CHANGED
    session.frames(2)
    assert "THE SERVER'S KEY HAS CHANGED" in text(session).upper()
    session.press(0x20)
    assert fingerprint(KEY)[:24] in session.line("Key")     # still the one trusted
    session.choose("shell.example:22")
    session.type(p.NESP_KEY_ENTER)
    assert fingerprint(KEY)[:24] in session.line("Key")     # and the book's too


def test_a_port_typed_takes_the_books_key_for_that_port(session):
    trusted_in_the_book(session)
    session.choose("Port")
    session.type(p.NESP_KEY_BACKSPACE, *"3")                # 23: no key for it
    assert session.line("Key").rstrip().endswith("(not set)")
    session.type(p.NESP_KEY_BACKSPACE, *"2")                # 22 again
    assert fingerprint(KEY)[:24] in session.line("Key")


def test_remove_key_removes_it_from_the_book_too(session):
    trusted_in_the_book(session)
    session.choose("Key")
    session.type(p.NESP_KEY_DELETE)
    assert session.line("Key").rstrip().endswith("(not set)")
    session.choose("shell.example:22")
    session.type(p.NESP_KEY_ENTER)
    assert session.line("Key").rstrip().endswith("(not set)")
    session.choose("Connect")
    connect(session)
    assert session.stick.ssh_login()["key"] is None
