"""A stand-in BBS for TERM's tests: the server's end of the host's TCP
connection, speaking telnet (or nothing, for raw TCP), with what it is
sent kept to be looked at."""

NONE, CONNECTING, OPEN, NO_HOST, FAILED, CLOSED = range(6)     # NESP_TCP_*

IAC, DONT, DO, WONT, WILL, SB, SE, NOP = 255, 254, 253, 252, 251, 250, 240, 241
BINARY, ECHO, SGA, TTYPE, NAWS, LINEMODE = 0, 1, 3, 24, 31, 34


class Bbs:
    def __init__(self, stick, telnet=True):
        self.stick = stick
        self.telnet = telnet
        self.now = 1000
        self.typed = bytearray()        # the data the nesp32 sent
        self.heard = []                 # its commands: (verb, option) and (SB, bytes)
        self.pending = bytearray()      # what the network has not yet taken
        self._raw = bytearray()

    def answer(self):
        self.stick.tcp = OPEN

    def tick(self, frames=1):
        for _ in range(frames):
            self.now += 16
            if self.pending:
                taken = self.stick.tcp_give(bytes(self.pending))
                del self.pending[:taken]
            self.stick.tick(self.now)
            self._hear(self.stick.tcp_take())

    def send(self, data):
        """Data for the terminal, as the server sends it."""
        data = bytes(data)
        if self.telnet:
            data = data.replace(bytes([IAC]), bytes([IAC, IAC]))
        self.pending.extend(data)

    def command(self, *codes):
        """Telnet's own bytes, sent as they are."""
        self.pending.extend(bytes([IAC]) + bytes(codes))

    def _hear(self, data):
        if not self.telnet:
            self.typed.extend(data)
            return
        self._raw.extend(data)
        raw = self._raw
        at = 0
        while at < len(raw):
            if raw[at] != IAC:
                self.typed.append(raw[at])
                at += 1
                continue
            if at + 1 >= len(raw):
                break
            verb = raw[at + 1]
            if verb == IAC:
                self.typed.append(IAC)
                at += 2
            elif verb in (DO, DONT, WILL, WONT):
                if at + 2 >= len(raw):
                    break
                self.heard.append((verb, raw[at + 2]))
                at += 3
            elif verb == SB:
                end = raw.find(bytes([IAC, SE]), at + 2)
                if end < 0:
                    break
                self.heard.append((SB, bytes(raw[at + 2:end])))
                at = end + 2
            else:
                at += 2
        del raw[:at]

    def take_heard(self):
        heard, self.heard = self.heard, []
        return heard
