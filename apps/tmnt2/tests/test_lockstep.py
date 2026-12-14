"""A session between two simulated consoles: the game is the same on both,
whatever the network and the nesp32s do to the timing. Contra's tests
(apps/contra/tests/test_lockstep.py), on TMNT II, with what this game has
that Contra has not: the IRQs that split its screen."""

import collections
import random

import pytest

from drive import PAD_A, PAD_B, PAD_RIGHT, STATE_LEVELS, STATE_TITLE, STATE_TURTLE_SELECT, moves
from netplay import Table
from wire import ms


def _net_rate():
    """NET_RATE, the Makefile's: the session's line the netplay ROM asks for."""
    import os
    import re
    with open(os.path.join(os.path.dirname(__file__), "..", "Makefile")) as handle:
        return int(re.search(r"^NET_RATE \?= (\d+)", handle.read(), re.M).group(1))


RATE = _net_rate()
PLAY_FRAMES = 400
SOUND_ENGINE = "SOUND_FORWARD"
LEVEL_FRAMES = 300              # from the turtles chosen to the level under way
CHECK_AT = 0xF7                 # the tick whose NMI takes the digest (net/net_ram.inc)


def to_game(table):
    """A session starts at the turtle select, with no title. Each player
    picks with A on their own console, and the level begins."""
    for _ in range(600):
        if all(console.byte("STATE_SWITCH_INITIAL_MENUS") == STATE_TURTLE_SELECT
               and console.byte("STATE_TURTLE_SELECT") >= 4 for console in table.consoles):
            break
        table.run(1)
    for console in table.consoles:
        assert console.byte("STATE_SWITCH_INITIAL_MENUS") == STATE_TURTLE_SELECT
        assert console.byte("TWO_PLAYERS_FLAG") == 1 or console.byte("TITLE_PLAYERS_COUNT_CURSOR_0_1") == 1
    # In a stall no controller is read, so A is held until both games
    # have taken it, however slow the network.
    for _ in range(3000):
        if all(console.byte("STATE_SWITCH_INITIAL_MENUS") == STATE_LEVELS
               for console in table.consoles):
            break
        table.run(1, pads=(PAD_A, PAD_A))
    table.run(LEVEL_FRAMES)
    for console in table.consoles:
        assert console.byte("STATE_SWITCH_INITIAL_MENUS") == STATE_LEVELS
        assert console.byte("TWO_PLAYERS_FLAG") == 1


def play(table, frames=PLAY_FRAMES, seed=3):
    """Start a session and play. Returns the ticks both consoles took."""
    table.start()
    to_game(table)
    table.play(frames, moves(seed))
    return table.same_game()


@pytest.mark.parametrize("apart", [0.1, 0.5, 0.9])
def test_two_consoles_play_the_same_game(net_console, apart):
    """A press is used one tick after it was read, and on a network that
    takes 5 ms to cross no frame waits for one, wherever the one
    console's frames fall in the other's. The delay is the nesp32s' advice
    from the first, and stays."""
    table = Table(net_console, delay=ms(5))
    table.start(apart)
    to_game(table)
    table.play(PLAY_FRAMES, moves(seed=3))
    assert table.same_game() > 0.9 * table.frames()
    assert table.stalls() <= 2
    assert table.delays() == (1, 1)


def test_both_players_buttons_reach_both_games(net_console):
    """The same session with other buttons on player 2's console alone is
    another game, on both."""
    def final(seed):
        table = Table(net_console)
        table.start()
        to_game(table)
        first = table.ticks(0)
        mine, theirs = moves(seed=3), moves(seed)
        for _ in range(200):
            table.run(1, pads=(next(mine)[0], next(theirs)[1]))
        assert table.same_game() > first + 150
        return table.traces[0][first + 150]
    assert final(4) != final(5)


@pytest.mark.parametrize("delay_ms, ticks", [(20, 2), (35, 3)])
def test_a_slower_network_begins_with_a_longer_delay(net_console, delay_ms, ticks):
    """The nesp32s know how long the network takes before the session
    starts, and say what delay covers it: no frame waits."""
    table = Table(net_console, delay=ms(delay_ms))
    assert play(table) > 0.9 * table.frames()
    assert table.stalls() <= 2
    assert table.delays() == (ticks, ticks)


def test_a_delay_too_short_is_made_longer_as_the_game_goes(net_console):
    """Both consoles begin with a delay of 1 on a network that needs 2.
    Each nesp32 finds the network slower than that covers, and advises a
    tick more. The game is the same on both throughout, and stops
    waiting."""
    table = Table(net_console, delay=ms(20), input_delay=1)
    table.start()
    to_game(table)
    table.play(500, moves(seed=3))
    assert table.delays() == (2, 2)
    before = table.stalls(), table.frames()
    table.play(300, moves(seed=4))
    assert table.stalls() - before[0] <= 3
    assert table.same_game() > 400


def test_a_delay_longer_than_it_need_be_is_made_shorter(net_console):
    """Both begin with 2 where 1 will do. After a while of a network that
    1 covers each is advised a tick less, and no frame waits for it: a tick
    a frame. (A frame the game nearly fills on one console can have its
    buttons late for the other, which then stands still where it would
    have overrun with a slower exchange; that is the game's own lag, not
    the network's, and is a frame either way.)"""
    table = Table(net_console, delay=ms(3), input_delay=2)
    table.start()
    to_game(table)
    table.play(1300, moves(seed=3))
    assert table.delays() == (1, 1)
    before = table.ticks(0)
    table.play(200, moves(seed=4))
    assert table.ticks(0) - before >= 198
    assert table.same_game() > 1200


def test_the_two_consoles_need_not_keep_the_same_delay(net_console):
    """One is started with 1 and the other with 3. The game is the same
    on both, through the tick that carries the digests too; and the one
    that began too long is told so in its first report."""
    table = Table(net_console, delay=ms(3))
    table.start()
    for console, delay in zip(table.consoles, (1, 3)):
        console.mpu.x = delay
    table.run(4)
    assert table.delays() == (1, 3)
    to_game(table)
    table.play(350, moves(seed=3))
    assert table.delays() == (1, 1)
    assert table.same_game() > 300
    assert all(console.byte("net_mode") == 1 for console in table.consoles)


@pytest.mark.parametrize("delay_ms, drift", [(150, 0.0005), (250, -0.0005)])
def test_a_network_slower_than_any_delay_slows_the_game_and_does_not_change_it(
        net_console, delay_ms, drift):
    """The buttons take longer to cross than the longest delay allows, and
    one console's clock is fast. Both stall for what is missing."""
    table = Table(net_console, delay=ms(delay_ms), drift=drift)
    ticks = play(table)
    assert 100 < ticks < 0.9 * table.frames()
    assert table.delays() == (5, 5)


def test_the_music_keeps_time_when_the_game_does_not(net_console):
    """On a network that slow most frames are stalls. The sound engine
    still runs once in every frame, on both consoles, and the game is
    still the same on both."""
    table = Table(net_console, delay=ms(250))
    table.start()
    to_game(table)
    before = []
    for side, console in enumerate(table.consoles):
        console.count_calls(SOUND_ENGINE)
        before.append((len(console.frames), table.ticks(side)))
    table.play(300, moves(seed=3))
    for side, console in enumerate(table.consoles):
        frames_run = len(console.frames) - before[side][0]
        assert table.ticks(side) - before[side][1] < 0.7 * frames_run
        assert abs(console.calls_of(SOUND_ENGINE) - frames_run) <= 1
    assert table.same_game() > 100


def test_a_network_that_comes_and_goes(net_console):
    rng = random.Random(7)
    table = Table(net_console, delay=lambda: ms(rng.choice((3, 8, 20, 60, 150))))
    assert play(table) > 100


def test_a_nesp32_that_is_sometimes_too_slow_to_answer(net_console):
    """The console waits about 4.1 ms for a reply. Later ones are missed,
    or fall across the next exchange, and are asked for again."""
    rng = random.Random(11)
    table = Table(net_console, turnaround=lambda: ms(rng.choice((0.5, 1, 2, 4, 7, 12, 19))))
    assert play(table) > 100
    assert any(stick.peer_repeats for stick in table.sticks)


def test_replies_lost_and_damaged_on_the_line(net_console):
    rng = random.Random(5)

    def spoil(data):
        roll = rng.random()
        if roll < 0.1:
            return None                 # lost
        if roll < 0.2:
            data = bytearray(data)      # a bit turned
            data[rng.randrange(len(data))] ^= 1 << rng.randrange(8)
        elif roll < 0.25:
            data = data[:rng.randrange(1, len(data))]   # cut short
        return bytes(data)

    table = Table(net_console, port_options=({"to_console": spoil}, {"to_console": spoil}))
    assert play(table) > 100


@pytest.mark.parametrize("clock_error", [-0.015, 0.015])
def test_a_nesp32_whose_baud_rate_is_off(net_console, clock_error):
    """With the samples taking their cycles besides: a reply that one
    spoils is asked for again."""
    table = Table(net_console, port_options=({"clock_error": clock_error}, {}))
    assert play(table, frames=200) > 0.85 * table.frames()


def test_the_other_console_goes_away(net_console):
    """Its nesp32 says so, and this console starts again from the title,
    out of the session."""
    table = Table(net_console)
    play(table, frames=60)
    table.lan.cut()
    table.run(30)
    console = table.consoles[0]
    assert console.byte("net_mode") == 0
    table.run(120)
    assert console.byte("STATE_SWITCH_INITIAL_MENUS") <= STATE_TITLE


def test_the_nesp32_goes_quiet(net_console):
    """With no answer at all the console gives up after SILENT_FRAMES."""
    table = Table(net_console)
    play(table, frames=60)
    table.ports[0].deaf = True
    table.run(table.consoles[0].labels["SILENT_FRAMES"] - 30)
    assert table.consoles[0].byte("net_mode") == 1
    table.run(60)
    assert table.consoles[0].byte("net_mode") == 0


def test_two_games_that_differ_end_the_session(net_console):
    """One tick in 256 carries a digest of each console's game in place of
    its buttons. Here one console's random number is changed under it: the
    digests differ at the next such tick, and both give the session up."""
    table = Table(net_console)
    assert play(table, frames=300) > 256        # past one check, the games alike
    for console in table.consoles:
        assert console.byte("net_mode") == 1
    console = table.consoles[0]
    console.ram[console.labels["INF_LOOP_COUNTER"]] ^= 0x55
    # A digest is taken a few ticks before it is compared, so the next one
    # that sees this may be the one after next.
    table.play(560, moves(seed=4))
    for console in table.consoles:
        assert console.byte("net_mode") == 0


def test_a_check_tick_takes_the_buttons_of_the_tick_before(net_console):
    """The games stay alike through it, with both players' buttons held."""
    table = Table(net_console)
    table.start()
    to_game(table)
    first = table.ticks(0)
    held = (PAD_RIGHT | PAD_B, PAD_RIGHT | PAD_A)
    for _ in range(300):
        table.run(1, pads=held)
    assert table.same_game() > first + 256
    assert all(console.byte("net_mode") == 1 for console in table.consoles)


def test_a_network_with_spikes_does_not_drag_the_delay_up(net_console):
    """One packet in twelve takes 150 ms or more, which no delay covers.
    The delay stays where it covers the rest, and the game waits out the
    spikes."""
    rng = random.Random(21)
    table = Table(net_console, delay=lambda: ms(rng.choice((4,) * 11 + (150,))))
    table.start()
    to_game(table)
    table.play(700, moves(seed=3))
    assert max(table.delays()) <= 2
    assert table.same_game() > 300


def test_a_reply_misheard_is_asked_for_again_in_the_same_frame(net_console):
    """One reply in ten is spoiled on the line. The console asks again at
    once, and next to no frame waits for it."""
    rng = random.Random(8)

    def spoil(data):
        if rng.random() < 0.1:
            data = bytearray(data)
            data[rng.randrange(len(data))] ^= 1 << rng.randrange(8)
        return bytes(data)

    table = Table(net_console, delay=ms(3),
                  port_options=({"to_console": spoil}, {"to_console": spoil}))
    assert play(table) > 0.9 * table.frames()
    assert table.stalls() <= 0.03 * table.frames()
    assert sum(stick.peer_repeats for stick in table.sticks) > 40


def test_the_splits_stay_on_their_lines_in_a_session(net_console):
    """The exchange is made with the IRQs held off, after the counter's
    setup and before the first split: every IRQ is taken on the line it
    was raised on, on both consoles, ticks and stalls alike, and the tick
    that takes the digest (CHECK_AT, once in 256) in a frame that splits
    among them."""
    table = Table(net_console, delay=ms(20), input_delay=1)
    table.start()
    to_game(table)
    marks = [len(console.frames) for console in table.consoles]
    buttons = moves(seed=3)
    split = set()                               # the ticks taken in frames that split
    for _ in range(1000):
        if len(split) >= 300 and CHECK_AT in split:
            break
        ticks = [console.byte("net_tick") for console in table.consoles]
        frames = [len(console.frames) for console in table.consoles]
        table.play(1, buttons)
        split.update(tick for tick, console, frame in zip(ticks, table.consoles, frames)
                     if all(f.irqs for f in console.frames[frame:]))
    assert CHECK_AT in split
    assert table.stalls() > 0                   # stalls among them
    for console, mark in zip(table.consoles, marks):
        frames = console.frames[mark:]
        late = collections.Counter(console.scanline(taken) - console.scanline(raised)
                                   for frame in frames for raised, taken in frame.irqs)
        assert set(late) == {0}
        splits = collections.Counter(tuple(console.scanline(raised) for raised, _ in frame.irqs)
                                     for frame in frames)
        assert splits.most_common(1)[0][0] == (47, 188, 199, 202)


def test_a_reply_misheard_and_asked_again_leaves_the_splits_on_their_lines(net_console):
    """One reply in ten is spoiled, and asked for again in the same NMI.
    At the link's rate two exchanges took longer than the first split
    waits, and it came a few lines late; at the session's they fit."""
    rng = random.Random(5)

    def spoil(data):
        if rng.random() < 0.1:
            data = bytearray(data)
            data[rng.randrange(len(data))] ^= 1 << rng.randrange(8)
        return bytes(data)

    table = Table(net_console, delay=ms(3), input_delay=1,
                  port_options=({"to_console": spoil}, {"to_console": spoil}))
    table.start()
    to_game(table)
    marks = [len(console.frames) for console in table.consoles]
    table.play(400, moves(seed=3))
    assert sum(stick.peer_repeats for stick in table.sticks) > 40
    assert all(console.byte("nesp_fast") == 0x80 for console in table.consoles)
    for console, mark in zip(table.consoles, marks):
        late = collections.Counter(console.scanline(taken) - console.scanline(raised)
                                   for frame in console.frames[mark:]
                                   for raised, taken in frame.irqs)
        assert set(late) == {0}


# --- a session's line at its own rate (PEER's RATE) ---------------------------------


def rates(table):
    return [[period for _, period in port.rates] for port in table.ports]


def test_a_session_runs_its_line_at_the_rate_it_asks_for(net_console):
    """In its first NMI each console asks its nesp32 for the session's own
    rate, at the link's; from then on both ends of each line are at it. The
    NMI that asks is a stall, and its splits are on their lines."""
    table = Table(net_console, delay=ms(5))
    table.start()
    to_game(table)
    table.play(200, moves(seed=3))
    assert rates(table) == [[RATE], [RATE]]
    assert all(console.byte("nesp_fast") == 0x80 for console in table.consoles)
    assert table.same_game() > 0.8 * table.frames()
    for console in table.consoles:
        assert all(console.scanline(taken) == console.scanline(raised)
                   for frame in console.frames for raised, taken in frame.irqs)


def no_rate(data):
    """A nesp32 whose firmware has no RATE: it answers that it has no such op."""
    import nesp
    import nesp_proto as p
    try:
        reply = nesp.parse(data)
    except ValueError:
        return data                 # a short reply: a session's exchange
    if reply.svc == p.NESP_SVC_PEER and len(reply.payload) == 1:
        return nesp.reply_frame(reply.svc, p.NESP_ST_NO_OP, reply.seq, b"")
    return data


def test_with_a_nesp32_that_has_no_rate_the_line_stays_the_links(net_console):
    table = Table(net_console, delay=ms(5),
                  port_options=({"to_console": no_rate}, {"to_console": no_rate}))
    table.start()
    to_game(table)
    table.play(200, moves(seed=3))
    assert all(console.byte("nesp_fast") == 0 for console in table.consoles)
    assert table.same_game() > 0.8 * table.frames()


def test_a_line_no_good_at_its_rate_goes_back_to_the_links(net_console):
    """Every reply at the session's rate is lost. Each console goes back to
    the link's rate when it has heard none for a while, and its nesp32
    when it has heard nothing it could make out; the console asks again,
    and after a few times stays at the link's. The session goes on."""
    ports = []

    def lost_when_fast(side):
        def spoil(data):
            return None if len(ports) > side and ports[side].period == RATE else data
        return spoil

    table = Table(net_console, delay=ms(5),
                  port_options=({"to_console": lost_when_fast(0)},
                                {"to_console": lost_when_fast(1)}))
    ports += table.ports
    table.start()
    table.play(900, moves(seed=3))
    for console in table.consoles:
        assert console.byte("net_mode") == 1
        assert console.byte("nesp_fast") == 0
        assert console.byte("net_rate_tries") == console.labels["NET_RATE_TRIES"]
    assert rates(table)[0][-1] == 21 and rates(table)[1][-1] == 21
    assert table.same_game() > 300


def test_a_line_that_goes_bad_for_a_while_comes_back_to_its_rate(net_console):
    """The first 80 replies at the session's rate are lost (40 exchanges,
    each asked twice), and then none are. The console goes back to the
    link's rate, waits for its nesp32 to have gone back too, asks again,
    and is at the session's rate again."""
    lost = [0, 0]

    def spoiler(side):
        def spoil(data):
            if table.ports[side].period == RATE and lost[side] < 80:
                lost[side] += 1
                return None
            return data
        return spoil

    table = Table(net_console, delay=ms(5),
                  port_options=({"to_console": spoiler(0)}, {"to_console": spoiler(1)}))
    table.start()
    table.play(400, moves(seed=3))
    for console in table.consoles:
        assert console.byte("net_mode") == 1
        assert console.byte("nesp_fast") == 0x80
        assert console.byte("net_rate_tries") == 2
    assert rates(table) == [[RATE, 21, RATE], [RATE, 21, RATE]]
    assert table.same_game() > 250


def the_others_buttons_kept(build, labels, have, buttons, ring):
    """The store of a tick of the other's buttons in the exchange
    (net/net.asm: lda net_have, sec, sbc net_tick, cmp #, found in the ROM by
    its bytes) run on its own, in a memory of its own, with the tick that
    carries the digests next to take and the other's buttons here up to
    `have` ticks past it. Its branches are relative and its operands RAM,
    so it runs anywhere. Whether it kept `buttons`, and the ring after."""
    import re

    from py65.devices.mpu6502 import MPU

    def operand(opcode_zp, address):
        if address < 0x100:
            return re.escape(bytes([opcode_zp, address]))
        return re.escape(bytes([opcode_zp + 8, address & 0xFF, address >> 8]))

    rom = (build / "tmnt2_net.nes").read_bytes()
    code = re.compile(operand(0xA5, labels["net_have"]) + b"\\x38"
                      + operand(0xE5, labels["net_tick"]) + b"\\xC9", re.DOTALL)
    found = [m.start() for m in code.finditer(rom)]
    assert len(found) == 1
    memory = [0] * 0x10000
    start, done = 0x8000, 0x0FF0            # a return address no code is at
    memory[start:start + 48] = rom[found[0]:found[0] + 48]
    tick = labels["CHECK_TICK"]
    memory[labels["net_tick"]] = tick
    memory[labels["net_have"]] = (tick + have) & 0xFF
    memory[labels["nesp_rx"] + 3] = buttons
    remote = labels["net_remote"]
    memory[remote:remote + len(ring)] = ring
    memory[0x1FF], memory[0x1FE] = (done - 1) >> 8, (done - 1) & 0xFF
    mpu = MPU(memory=memory, pc=start)
    mpu.sp = 0xFD
    for _ in range(100):
        if mpu.pc == done:
            break
        mpu.step()
    assert mpu.pc == done
    kept = not mpu.p & mpu.CARRY
    assert memory[labels["net_have"]] == (tick + have + kept) & 0xFF
    return kept, memory[remote:remote + len(ring)]


def test_the_buttons_before_the_digests_tick_are_kept(build, net_console):
    """The tick that carries the digests takes the buttons of the tick
    before it, still in the ring: the other's buttons 7 ticks on, which
    would go in their place, wait, or the two consoles take that tick with
    different buttons. Found in R.C. Pro-Am II on two consoles at a delay
    of 5 after a network outage of nearly 3 s (2026-12-04); this game's
    ring was the same."""
    labels = net_console().labels
    ring_size = labels["RING"]
    tick = labels["CHECK_TICK"]
    before = (tick - 1) % ring_size
    ring = [0] * ring_size
    ring[before] = 0x41
    kept, after = the_others_buttons_kept(build, labels, 6, 0x99, ring)
    assert kept                                     # the 6th on: kept
    assert after[(tick + 6) % ring_size] == 0x99
    assert after[before] == 0x41
    kept, after = the_others_buttons_kept(build, labels, 7, 0x99, ring)
    assert not kept                                 # the 7th on, in its place: waits
    assert after[before] == 0x41
