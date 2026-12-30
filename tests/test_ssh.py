"""NESterm's SSH client (firmware/components/nesp_ssh), built for this
computer with the firmware's wolfSSL, wolfSSH and settings
(build/ssh_try), against an SSH server here (asyncssh): the key exchange
and the server's key, trusted the first time and then only that key; the
login by password and by keyboard-interactive, and a refusal; the
terminal's type and size, and bytes both ways."""

import asyncio
import hashlib
import os
import subprocess
import threading
import warnings

import pytest
from conftest import BUILD, ROOT, make

with warnings.catch_warnings():
    warnings.simplefilter("ignore")         # asyncssh's import warns of DSA
    asyncssh = pytest.importorskip("asyncssh")

CONNECTED, AGAIN, KEY_CHANGED, LOGIN_FAILED, FAILED, CLOSED = 0, -1, -2, -3, -4, -5
USER, PASSWORD = "nes", "nintendo"
BIG = 100000                                # several windows' worth


@pytest.fixture(scope="module")
def ssh_try():
    make("ssh-try")
    return f"{BUILD}/ssh_try"


class Server:
    """An SSH server on a port of its own, in a thread: what it was asked
    for is kept, what it is sent is echoed back as "got ...", and it ends
    the session when it gets "bye"."""

    def __init__(self, keyboard=False, key_type="ssh-ed25519", **options):
        self.keyboard = keyboard
        self.options = options
        self.key = asyncssh.generate_private_key(key_type)
        self.terms = []
        self.sizes = []
        self.got = b""
        self.ready = threading.Event()
        self.loop = asyncio.new_event_loop()
        self.thread = threading.Thread(target=self._run, daemon=True)
        self.thread.start()
        assert self.ready.wait(10)

    def _run(self):
        asyncio.set_event_loop(self.loop)
        self.loop.run_until_complete(self._start())
        self.ready.set()
        self.loop.run_forever()

    async def _start(self):
        server = self

        class Auth(asyncssh.SSHServer):
            def begin_auth(self, username):
                return True

            def password_auth_supported(self):
                return not server.keyboard

            def validate_password(self, username, password):
                return username == USER and password == PASSWORD

            def kbdint_auth_supported(self):
                return server.keyboard

            def get_kbdint_challenge(self, username, lang, submethods):
                return "", "", "", [("Password: ", False)]

            def validate_kbdint_response(self, username, responses):
                return username == USER and responses == [PASSWORD]

        self.listener = await asyncssh.create_server(
            Auth, "127.0.0.1", 0, server_host_keys=[self.key], process_factory=self._session,
            line_editor=False, **self.options)
        self.port = self.listener.sockets[0].getsockname()[1]

    async def _session(self, process):
        self.terms.append(process.get_terminal_type())
        self.sizes.append(process.get_terminal_size()[:2])
        process.stdout.write("hello\r\n")
        while True:
            try:
                data = await process.stdin.read(256)
            except asyncssh.TerminalSizeChanged:
                continue
            if not data:
                break
            self.got += data.encode() if isinstance(data, str) else data
            if "big" in data:
                process.stdout.write("y" * BIG + "\r\n")
                await process.stdout.drain()
                break
            process.stdout.write(f"got {data!r}\r\n")
            if b"bye" in self.got:
                break
        process.exit(0)

    def close(self):
        self.loop.call_soon_threadsafe(self.listener.close)
        self.loop.call_soon_threadsafe(self.loop.stop)
        self.thread.join(5)


@pytest.fixture
def server():
    servers = []

    def make_server(**options):
        servers.append(Server(**options))
        return servers[-1]

    yield make_server
    for one in servers:
        one.close()


def run(ssh_try, server, password=PASSWORD, term="ansi", size=(80, 25), key="-", send="",
        resize=None, user=USER, answers=None):
    """A session of ssh_try's. password None: none given, each prompt
    answered from answers in turn, as typed (a list; none left, given up)."""
    args = [ssh_try, str(server.port), user, password or "-", term, str(size[0]), str(size[1]),
            key]
    if send or resize:
        args.append(send)
    if resize:
        args.append("%dx%d" % resize)
    env = dict(os.environ)
    env.pop("SSH_TRY_ANSWERS", None)
    if answers is not None:
        env["SSH_TRY_ANSWERS"] = ",".join(answers)
    out = subprocess.run(args, capture_output=True, text=True, timeout=60, check=True,
                         env=env).stdout
    result = {"data": b"", "prompts": [], "echoes": []}
    for line in out.splitlines():
        what, _, value = line.partition(" ")
        if what == "data":
            result["data"] += bytes.fromhex(value)
        elif what == "prompt":
            result["prompts"].append(bytes.fromhex(value).decode())
        elif what == "echo":
            result["echoes"].append(value == "1")
        elif what in ("connect", "end"):
            result[what] = int(value)
        else:
            result[what] = value
    return result


def test_the_password_is_asked_for_with_the_servers_prompt(ssh_try, server):
    one = server()
    result = run(ssh_try, one, password=None, answers=[PASSWORD], send="bye")
    assert result["connect"] == CONNECTED
    assert result["prompts"] == ["nes's password: "] and result["echoes"] == [False]


def test_keyboard_interactive_asks_the_servers_own_prompts(ssh_try, server):
    one = server(keyboard=True)
    result = run(ssh_try, one, password=None, answers=[PASSWORD], send="bye")
    assert result["connect"] == CONNECTED
    assert result["prompts"] == ["Password: "] and result["echoes"] == [False]


@pytest.mark.parametrize("keyboard", [False, True])
def test_a_wrong_answer_is_asked_again_three_times_at_most(ssh_try, server, keyboard):
    one = server(keyboard=keyboard)
    result = run(ssh_try, one, password=None, answers=["wrong", PASSWORD], send="bye")
    assert result["connect"] == CONNECTED
    assert len(result["prompts"]) == 2
    result = run(ssh_try, one, password=None, answers=["one", "two", "three", PASSWORD])
    assert result["connect"] == LOGIN_FAILED
    assert len(result["prompts"]) == 3


def test_a_login_given_up_at_the_prompt_fails(ssh_try, server):
    result = run(ssh_try, server(), password=None, answers=[])
    assert result["connect"] == LOGIN_FAILED


def test_a_login_by_password_a_terminal_and_bytes_both_ways(ssh_try, server):
    one = server()
    result = run(ssh_try, one, send="hi bye")
    assert result["connect"] == CONNECTED
    assert b"hello\r\n" in result["data"]
    assert b"got 'hi bye'" in result["data"]
    assert result["end"] == CLOSED
    assert one.got == b"hi bye"


def test_a_login_by_keyboard_interactive(ssh_try, server):
    one = server(keyboard=True)
    result = run(ssh_try, one, send="bye")
    assert result["connect"] == CONNECTED
    assert b"got 'bye'" in result["data"]


@pytest.mark.parametrize("keyboard", [False, True])
def test_a_wrong_password_is_a_failed_login_tried_once(ssh_try, server, keyboard):
    one = server(keyboard=keyboard)
    result = run(ssh_try, one, password="wrong")
    assert result["connect"] == LOGIN_FAILED
    assert one.terms == []


def test_a_wrong_user_is_a_failed_login(ssh_try, server):
    assert run(ssh_try, server(), user="mario")["connect"] == LOGIN_FAILED


@pytest.mark.parametrize("term", ["ansi", "dumb", "PETSCII"])
def test_the_terminal_type_is_the_one_asked_for_not_xterm(ssh_try, server, term):
    one = server()
    assert run(ssh_try, one, term=term, send="bye")["connect"] == CONNECTED
    assert one.terms == [term]


def test_the_size_is_told_after_the_login_and_when_it_changes(ssh_try, server, monkeypatch):
    # Noted as each comes: asyncssh 2.25 gives the session's reader only the
    # last of several that come together.
    sizes = []
    changed = asyncssh.SSHServerProcess.terminal_size_changed

    def note(process, width, height, *pixels):
        sizes.append((width, height))
        changed(process, width, height, *pixels)

    monkeypatch.setattr(asyncssh.SSHServerProcess, "terminal_size_changed", note)
    one = server()
    result = run(ssh_try, one, size=(40, 25), send="x", resize=(80, 25))
    assert result["connect"] == CONNECTED
    # Asked for at 80 by 24 (wolfSSH's), then told 40 by 25, then 80 by 25.
    assert one.sizes == [(80, 24)]
    assert sizes == [(40, 25), (80, 25)]


def server_key(server):
    return hashlib.sha256(server.key.public_data).hexdigest()


@pytest.mark.parametrize("key_type", ["ssh-ed25519", "ecdsa-sha2-nistp256", "ssh-rsa"])
def test_the_servers_key_is_reported_as_its_sha256(ssh_try, server, key_type):
    one = server(key_type=key_type)
    result = run(ssh_try, one, send="bye")
    assert result["connect"] == CONNECTED
    assert result["key"] == server_key(one)
    assert result["algorithms"].split(", ")[1] == key_type     # as the log names it


def test_the_key_trusted_is_taken_and_another_is_refused(ssh_try, server):
    one = server()
    trusted = server_key(one)
    assert run(ssh_try, one, key=trusted, send="bye")["connect"] == CONNECTED
    other = server()                            # the same address, a new key
    result = run(ssh_try, other, key=trusted)
    assert result["connect"] == KEY_CHANGED
    assert result["key"] == server_key(other)
    assert other.terms == [] and other.got == b""   # no login, nothing sent


# What the log says of each (nesp_ssh_algorithms: wolfSSH's words for them).
KEX_WORDS = {
    "curve25519-sha256": "ECDH Curve25519 SHA-256",
    "ecdh-sha2-nistp256": "ECDH nistp256 SHA-256",
    "ecdh-sha2-nistp521": "ECDH nistp521 SHA-512",
    "diffie-hellman-group14-sha256": "Diffie-Hellman SHA-256",
    "diffie-hellman-group-exchange-sha256": "Diffie-Hellman group exchange SHA-256",
}
CIPHER_WORDS = {
    "aes128-gcm@openssh.com": "AES-128 GCM",
    "aes256-gcm@openssh.com": "AES-256 GCM",
    "aes128-ctr": "AES-128 SDCTR",
    "aes256-ctr": "AES-256 SDCTR",
}


@pytest.mark.parametrize("kex", ["curve25519-sha256", "ecdh-sha2-nistp256",
                                 "ecdh-sha2-nistp521", "diffie-hellman-group14-sha256",
                                 "diffie-hellman-group-exchange-sha256"])
def test_each_key_exchange(ssh_try, server, kex):
    one = server(kex_algs=[kex])
    result = run(ssh_try, one, send="bye")
    assert result["connect"] == CONNECTED
    assert result["algorithms"].split(", ")[0] == KEX_WORDS[kex]       # as the log says it


@pytest.mark.parametrize("cipher", ["aes128-gcm@openssh.com", "aes256-gcm@openssh.com",
                                    "aes128-ctr", "aes256-ctr"])
def test_each_cipher(ssh_try, server, cipher):
    one = server(encryption_algs=[cipher])
    result = run(ssh_try, one, send="bye")
    assert result["connect"] == CONNECTED
    assert result["algorithms"].split(", ")[2] == CIPHER_WORDS[cipher]


def test_no_algorithm_in_common_fails(ssh_try, server):
    one = server(encryption_algs=["chacha20-poly1305@openssh.com"])
    assert run(ssh_try, one)["connect"] == FAILED


def test_a_server_that_sends_much_more_than_the_window(ssh_try, server):
    result = run(ssh_try, server(), send="big")
    assert result["connect"] == CONNECTED
    assert result["data"].count(b"y") == BIG
    assert result["end"] == CLOSED
