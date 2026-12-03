"""Two consoles on the netplay ROM, each with a nesp32, and a network between
the nesp32s.

The nesp32s are the firmware's own link and services, built for this
computer (nesp32's host/nesp.py), each on a simulated serial line
(wire.py). What the firmware asks of its hardware for a connection to
another nesp32 is answered here: Lan is the network, on which a call is
answered and bytes cross, each after a delay. It is the Internet too, as
far as rooms need one: the rendezvous is nesp32's stand-in for it, asked
directly, and two nesp32s that each punch toward the other meet.

The consoles have a clock each (console.py) and the table has one more,
which the network's delay is counted on. A slice at a time, each console is
run up to the table's clock and its nesp32 is polled.

What a test asks of a game is that it is the same on both consoles. They do
not take a tick at the same moment, so the states are compared tick by
tick: `trace` is each console's digest of the game's memory as it stood
before each tick.
"""

import hashlib
import random

import nesp_proto as p
from console import FRAME_CYCLES
from drive import to_title
from nesp import CONN_ANSWERED, CONN_CALLED, CONN_CALLING, CONN_FAILED, CONN_LISTENING
from nesp import ARQ_BYE, CONN_LOST, CONN_MEETING, CONN_MET, CONN_UP, Arq, Stick
from rendezvous import Rooms
from nesp_proto import NESP_CPU_HZ
from wire import SLICE, link, ms

APP = b"RCP2"
PEER = p.NESP_SVC_PEER
PLAYERS_STATES = (p.NESP_LOBBY_HOST, p.NESP_LOBBY_GUEST)
NET_MODE, NET_TICK, NET_DELAY = "net_mode", "net_tick", "net_delay"
NET_STALLED = "net_stalled"
NET_CODE_BANK = 8               # net/session.inc's bank
# Memory that is not the game's: the link library's zero page ($89, $9A,
# $9B, $AC, $FE, $FF; and net_nt, $AD; the rest of the netplay's memory is the PRG RAM,
# which is not compared). What keeps the frames' time, which is each
# console's own in a session, as the sound engine runs in every NMI, a
# stall's too: its zero page ($81, $83-$88) and page 3. The scratch the
# game's routines leave, written before it is read again ($83-$8F,
# $98-$A9, $D6-$FA, as net_digest leaves out). And page 1, the stack:
# below it, dead bytes that depend on where an NMI landed.
NOT_GAME = ((0x81, 0x82), (0x83, 0x90), (0x98, 0xAA), (0xAC, 0xAE), (0xD6, 0xFB),
            (0xFE, 0x100), (0x100, 0x200), (0x300, 0x400))


def game_state(console):
    ram = bytearray(console.ram)
    for start, end in NOT_GAME:
        ram[start:end] = bytes(end - start)
    return hashlib.sha1(ram).hexdigest()


SESSION = 0x5EED1234
GONE_US = 3000000               # conn.c: nothing heard for this long, and the other is gone


class Lan:
    """The network the two nesp32s are on. `delay` is how long anything
    takes to cross it, in cycles: a number or a function returning one.

    By default a connection is a stream: what one nesp32 sends comes to the
    other in order, all of it, each piece after a delay. With `datagrams`,
    it is what the firmware makes of the Internet instead: each nesp32's
    stream goes through its own arq.c (the firmware's, as conn.c drives it),
    and each datagram crosses on its own, after its own delay, so that two
    can come the wrong way round. `loss` and `duplicate` are the chances
    that one is lost or comes twice, and `outage(ms)`, of the table's clock
    in milliseconds, says whether the network is down, losing everything."""

    def __init__(self, table, delay, datagrams=False, loss=0.0, duplicate=0.0, outage=None,
                 seed=1):
        self.table = table
        self.delay = delay
        self.datagrams = datagrams
        self.loss = loss
        self.duplicate = duplicate
        self.outage = outage
        self.rng = random.Random(seed)
        self.arqs = None            # each one's arq.c, once connected with datagrams
        self.sent = self.lost = self.doubled = 0
        self.sticks = []
        self.addresses = []
        self.calls = []             # each one's calls, as last seen
        self.answer_at = []
        self.arriving = []          # for each: (cycle, data) on their way to it
        self.last_due = []
        self.noted = []             # how many notes each had left, as last seen
        self.notes = []             # for each: (cycle, note) on their way to it
        self.up = False
        # Seeded: a room's code is drawn on the menu and crosses the link, so a
        # code drawn at random made each run's frames a little different.
        self.rooms = Rooms(rng=random.Random(6502))
        self.meets = []             # each one's meetings, fetches and punches, as last seen
        self.fetches = []
        self.punches = []
        self.punched = []           # each one's punch: (listen, session, addresses), or None
        self.reachable = True       # whether two that punch toward each other meet

    def add(self, stick, address):
        self.sticks.append(stick)
        self.addresses.append(bytes(address) if address else None)
        self.calls.append(stick.calls)
        self.answer_at.append(None)
        self.arriving.append([])
        self.last_due.append(0.0)
        self.noted.append(stick.notes)
        self.notes.append([])
        self.meets.append(stick.meets)
        self.fetches.append(stick.fetches)
        self.punches.append(stick.punches)
        self.punched.append(None)

    def latency(self):
        return self.delay() if callable(self.delay) else self.delay

    def cut(self):
        """The connection is gone, with whatever was on its way."""
        for side, stick in enumerate(self.sticks):
            if stick.conn in CONN_UP:
                stick.conn = CONN_LOST
            self.arriving[side].clear()
        self.up = False
        self.arqs = None

    # --- datagrams ----------------------------------------------------------------

    def _carry(self):
        """Each nesp32's side of conn.c's carry(): the services' bytes and
        note into its arq, what has come taken, the stream and the note and
        the network's time out to the services, and a datagram sent if one
        is due."""
        now = self.table.now
        us = int(now * 1e6 / NESP_CPU_HZ)
        if self.arqs is None:
            self.arqs = [Arq(SESSION), Arq(SESSION)]
            self.going = [b"", b""]         # the services' bytes, not yet in the arq
            self.coming = [b"", b""]        # the arq's, not yet taken by the services
            self.measured = [0, 0]
            self.heard = [us, us]
            self.flying = ([], [])          # for each: (cycle, datagram) on their way to it
            for side in (0, 1):
                self.arriving[side].clear()
        for side, stick in enumerate(self.sticks):
            arq = self.arqs[side]
            self.going[side] += stick.conn_take()
            if self.going[side]:
                taken = arq.write(self.going[side])
                self.going[side] = self.going[side][taken:]
            if stick.notes != self.noted[side]:
                self.noted[side] = stick.notes
                arq.note(stick.note_take())
            flying = self.flying[side]
            flying.sort(key=lambda item: item[0])
            while flying and flying[0][0] <= now:
                kind = arq.take(us, flying.pop(0)[1])
                if kind < 0:
                    continue
                self.heard[side] = us
                if kind == ARQ_BYE:
                    self.cut()
                    return
            if arq.rtt_count != self.measured[side]:
                self.measured[side] = arq.rtt_count
                stick.took(arq.rtt_last)
            stick.rtt = arq.rtt_least
            if us - self.heard[side] >= GONE_US:
                self.cut()
                return
            self.coming[side] += arq.read()
            if self.coming[side]:
                given = stick.conn_give(self.coming[side])
                self.coming[side] = self.coming[side][given:]
            stick.note_give(arq.noted)
            if arq.due(us):
                self._send(1 - side, arq.packet(us))

    def _send(self, to, datagram):
        """One datagram onto the network: lost, or on its way once or twice,
        each copy after its own delay."""
        now = self.table.now
        self.sent += 1
        down = self.outage is not None and self.outage(now * 1000.0 / NESP_CPU_HZ)
        if down or self.rng.random() < self.loss:
            self.lost += 1
            return
        copies = 1
        if self.rng.random() < self.duplicate:
            copies = 2
            self.doubled += 1
        for _ in range(copies):
            self.flying[to].append((now + self.latency(), datagram))

    def _meet(self):
        """Rooms: each socket's address is found at once, the rendezvous
        answers at once, and two that punch toward each other with one
        session are connected a trip there and back later."""
        now = self.table.now
        for side, stick in enumerate(self.sticks):
            if stick.meets != self.meets[side]:
                self.meets[side] = stick.meets
                self.punched[side] = None
                if stick.conn == CONN_MEETING:
                    stick.candidates = [(self.addresses[side], 6502)]
                    stick.conn = CONN_MET
            if stick.fetches != self.fetches[side]:
                self.fetches[side] = stick.fetches
                if stick.fetching:
                    _, line = self.rooms.answer("/v1/" + stick.fetch_url.split("/v1/", 1)[1])
                    stick.fetch_body(line.encode() + b"\n")
                    stick.fetch_done()
            if stick.punches != self.punches[side]:
                self.punches[side] = stick.punches
                listen, session, others = stick.punch
                self.punched[side] = (listen, session, [address for address, _ in others])
                self.answer_at[side] = now + 2 * self.latency()
        caller = next((side for side, punch in enumerate(self.punched)
                       if punch and not punch[0] and self.sticks[side].conn == CONN_CALLING), None)
        if caller is None or now < self.answer_at[caller]:
            return
        host = 1 - caller
        theirs = self.punched[host]
        if (self.reachable and theirs and theirs[0] and theirs[1] == self.punched[caller][1]
                and self.sticks[host].conn == CONN_LISTENING
                and self.addresses[host] in self.punched[caller][2]):
            self.sticks[caller].conn, self.sticks[host].conn = CONN_CALLED, CONN_ANSWERED
            self.punched = [None, None]
            self.up = True
        elif not self.reachable:
            # Routers neither of which lets the other in: the call is given
            # up (after seconds, on a nesp32: no matter here).
            self.sticks[caller].conn = CONN_FAILED
            self.punched[caller] = None

    def poll(self):
        now = self.table.now
        self._meet()
        for side, stick in enumerate(self.sticks):
            if stick.conn != CONN_CALLING or self.punched[side] is not None:
                continue
            if stick.calls != self.calls[side]:     # a new call: there and back
                self.calls[side] = stick.calls
                self.answer_at[side] = now + 2 * self.latency()
            elif now >= self.answer_at[side]:
                self._answer(side)
        if not self.up:
            return
        if any(stick.conn not in CONN_UP for stick in self.sticks):
            self.cut()              # one of them hung up
            return
        if self.datagrams:
            self._carry()
            return
        for side, stick in enumerate(self.sticks):
            other = 1 - side
            # What a nesp32 knows of the network: how long it takes there
            # and back, now and as every packet has found it. And its notes
            # for the other, of which only the latest matters.
            there_and_back = 2 * self.latency() * 1e6 / NESP_CPU_HZ
            stick.rtt = there_and_back
            if self.up:
                stick.took(there_and_back)      # every packet measures it
            if stick.notes != self.noted[side]:
                self.noted[side] = stick.notes
                self.notes[other].append((now + self.latency(), stick.note_take()))
            notes = self.notes[side]
            while notes and notes[0][0] <= now:
                stick.note_give(notes.pop(0)[1])
            data = stick.conn_take()
            if data:
                # A stream: nothing overtakes what was sent before it.
                due = max(now + self.latency(), self.last_due[other])
                self.last_due[other] = due
                self.arriving[other].append((due, data))
            arriving = self.arriving[side]
            while arriving and arriving[0][0] <= now:
                stick.conn_give(arriving.pop(0)[1])

    def _answer(self, side):
        caller, other = self.sticks[side], self.sticks[1 - side]
        if (other.conn == CONN_LISTENING and self.addresses[1 - side] is not None
                and caller.conn_target == self.addresses[1 - side]):
            caller.conn, other.conn = CONN_CALLED, CONN_ANSWERED
            self.up = True
        else:
            caller.conn = CONN_FAILED


ADDRESSES = ((192, 168, 1, 23), (192, 168, 1, 42))


class Table:
    def __init__(self, make_console, delay=ms(10), drift=0.0, turnaround=ms(0.2),
                 port_options=None, addresses=ADDRESSES, input_delay=None,
                 console_options=({}, {}), network=None):
        self.now = 0.0
        # The delay each console begins a session with: its nesp32's advice,
        # as the menu takes it, unless a test says otherwise.
        self.input_delay = input_delay
        self.rams = None            # ({tick: RAM}, {tick: RAM}) if a test asks for them
        self.consoles = (make_console(**console_options[0]),
                         make_console(frame_cycles=FRAME_CYCLES * (1 + drift),
                                      **console_options[1]))
        self.lan = Lan(self, delay, **(network or {}))
        self.sticks = []
        self.ports = []
        self.traces = ({}, {})
        port_options = port_options or ({}, {})
        for side, console in enumerate(self.consoles):
            options = dict(turnaround=turnaround)
            options.update(port_options[side])
            stick, port = link(console, Stick, **options)
            console.host = None         # the table polls, on its own clock
            if addresses[side]:
                stick.set_wifi(p.NESP_WIFI_JOINED, rssi=-50, address=addresses[side])
            self.lan.add(stick, addresses[side])
            self.sticks.append(stick)
            self.ports.append(port)
            # The race's ticks are tried for in net_decide, in the PRG RAM;
            # the other screens' are taken at net_read_take, at the
            # controllers' read (a tick net_nmi took at once is made sure of
            # only after the screen's writes to the PPU: net_resolve).
            # net_read_take is bank 0's: the cars' pictures' code
            # (net/fast.inc) has the same address in banks 9 and 10.
            for name, bank in (("net_decide", None), ("net_read_take", 0)):
                console.hooks[console.labels[name]] = (
                    bank, lambda console, side=side: self._ticked(side, console))
        self.offsets = [0.0, 0.0]

    def restart(self, side):
        """A console's nesp32 is switched off and on: it is on the network
        again, and knows of no hello."""
        stick = Stick(self.ports[side])
        address = self.lan.addresses[side]
        if address:
            stick.set_wifi(p.NESP_WIFI_JOINED, rssi=-50, address=address)
        self.lan.cut()
        self.lan.sticks[side] = self.sticks[side] = stick
        self.lan.calls[side] = stick.calls
        self.lan.meets[side] = stick.meets
        self.lan.fetches[side] = stick.fetches
        self.lan.punches[side] = stick.punches
        self.lan.punched[side] = None
        return stick

    def boot(self, apart=0.3):
        """Both consoles to the title (drive.to_title, each on its own).
        The second's clock is `apart` of a frame behind the first's."""
        for console in self.consoles:
            to_title(console)
        self.now = max(console.now for console in self.consoles)
        for side, console in enumerate(self.consoles):
            self.offsets[side] = console.now - self.now
        self.offsets[1] -= apart * FRAME_CYCLES

    def start(self, apart=0.3):
        """Both consoles to the title, then straight into a session with no
        menu: the nesp32s are told what the menu would tell them, and the
        first console is player 1. `apart` is how far into the first
        console's frame the second one's begins."""
        self.boot(apart)
        host, guest = self.sticks
        for stick in self.sticks:
            assert stick.hello(app=APP, services=[PEER]).ok
        assert host.ask(PEER, p.NESP_PEER_HOST).ok
        assert guest.ask(PEER, p.NESP_PEER_JOIN, self.lan.addresses[0]).ok
        for _ in range(120):
            if (host.lobby, guest.lobby) == PLAYERS_STATES:
                break
            self.run(1)
        assert (host.lobby, guest.lobby) == PLAYERS_STATES
        for side, console in enumerate(self.consoles):
            mpu = console.mpu
            mpu.a = side
            advice = self.sticks[side].ask(PEER, p.NESP_PEER_STATUS).payload[5]
            mpu.x = self.input_delay or advice
            # net_start_session is in the netplay's bank 8, which the menu
            # has in, all 32 KB of it.
            console.write_mmc5(0x5117, 0x80 + NET_CODE_BANK * 4 + 2)
            console.write_mmc5(0x5115, 0x80 + NET_CODE_BANK * 4)
            mpu.pc = console.labels["net_start_session"]
            mpu.sp = 0xFF
            console.nmi_depth = 0
        self.begun()

    def begun(self):
        """A session has just begun on both consoles: what frames() and
        stalls() count from."""
        self.started = [len(console.frames) for console in self.consoles]
        for console in self.consoles:
            console.count_calls("net_decide")

    def _ticked(self, side, console):
        """The game as it is as each tick is first tried for (net_decide,
        net_read_take):
        at the controllers' read on the screens but the race, once the tick
        is sure (a lag before it changed nothing), and in the race once
        its NMI has sent the tiles the last tick's work queued. A stall
        changes nothing of the game but the music, so the first try is as
        good as the one that takes the tick; and a tick whose digests differ
        is tried for (and its RAM dumped, net_differ) but never taken."""
        tick = self.ticks(side)
        if tick in self.traces[side]:
            return
        self.traces[side][tick] = game_state(console)
        if self.rams is not None:
            self.rams[side][tick] = bytes(console.ram)

    def ticks(self, side):
        """The tick a console is at, past the 8 bits it keeps. A session
        begins a few ticks before 0, by the delay the console began with."""
        console = self.consoles[side]
        if not console.byte(NET_MODE):
            console._ticks = None
            return 0
        low = console.byte(NET_TICK)
        seen = getattr(console, "_ticks", None)
        if seen is None:
            seen = low - 256 if low >= 0x80 else low
        seen += (low - seen) & 0xFF
        console._ticks = seen
        return seen

    def delays(self):
        return tuple(console.byte(NET_DELAY) for console in self.consoles)

    def run(self, frames, pads=(0, 0)):
        """Run for about this many frames of the table's clock, with these
        buttons held on each console's controller."""
        until = self.now + frames * FRAME_CYCLES
        while self.now < until:
            self.now += SLICE
            for side, console in enumerate(self.consoles):
                console.run_until(self.now + self.offsets[side], pads=(pads[side], 0))
                self.ticks(side)
                self.sticks[side].poll()
            self.lan.poll()

    def play(self, frames, moves):
        """Run with a new pair of buttons from `moves` every frame."""
        for _ in range(frames):
            self.run(1, next(moves))

    def same_game(self):
        """How many ticks both consoles have taken, having checked that the
        game was the same on both before each of them."""
        shared = sorted(set(self.traces[0]) & set(self.traces[1]))
        for tick in shared:
            assert self.traces[0][tick] == self.traces[1][tick], "the games differ at tick %d" % tick
        return len(shared)

    def frames(self, side=0):
        """Frames a console has had since its session began."""
        return len(self.consoles[side].frames) - self.started[side]

    def stalls(self, side=0):
        """NMIs of a console's session that stopped short of the game, for
        want of the other console's buttons."""
        return self.consoles[side].byte("net_stalls")
