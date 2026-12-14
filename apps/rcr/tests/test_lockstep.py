"""Two consoles in a session play one game: the same at every tick, whatever
the network, the consoles' clocks, or the screens the game goes through."""

from drive import PAD_LEFT, PAD_RIGHT, moves, moves_with_pauses
from netplay import Table
from wire import ms


def rates(table):
    return [console.byte("nesp_fast") for console in table.consoles]


def test_a_session_plays_one_game(net_console):
    table = Table(net_console, delay=ms(10))
    table.start()
    table.to_game()
    table.play(3000, moves(1))
    ticks = table.same_game()
    print("ticks", ticks, "frames", table.frames(), "waits", table.waits(), table.waits(1),
          "delays", table.delays())
    assert ticks > 0.25 * table.frames()    # the game's 30 a second, less its own slowdown
    assert rates(table) == [0x80, 0x80]     # the session's line at its own rate


def test_the_pause_and_its_screens_in_a_session(net_console):
    """The pause's screens read the controllers with the NMI off: the
    exchange is made by the read itself (net_read_pads)."""
    table = Table(net_console, delay=ms(10))
    table.start()
    table.to_game()
    table.play(4000, moves_with_pauses(2, every=500))
    ticks = table.same_game()
    print("ticks", ticks, "frames", table.frames(), "waits", table.waits(), table.waits(1))
    # Less than in play: the pause's screens are loaded with no read for
    # tens of frames, and how often the buttons by the frame come back to
    # them is the game's: ticks were 28% of the frames, and 24% with
    # net_distances, which plays the same buttons into another game.
    assert ticks > 0.2 * table.frames()
    assert rates(table) == [0x80, 0x80]


def test_a_slow_network_and_a_fast_clock(net_console):
    """40 ms each way, and the second console's frames 0.5% short: the
    delay grows to cover it, and the game is the same."""
    table = Table(net_console, delay=ms(40), drift=-0.005)
    table.start(apart=0.7)
    table.to_game()
    table.play(3000, moves(3))
    ticks = table.same_game()
    print("ticks", ticks, "frames", table.frames(), "waits", table.waits(), table.waits(1),
          "delays", table.delays())
    assert ticks > 0.25 * table.frames()
    assert min(table.delays()) >= 2


CHECK_AT = 0xFF - 8              # net/net_ram.inc: the tick a digest is taken at


def test_games_that_differ_end_the_session(net_console):
    """A byte of the game changed on one console alone, as it takes the
    tick its digest is taken at: the digests differ, and both consoles give
    the session up within seconds."""
    table = Table(net_console, delay=ms(10))
    table.start()
    table.to_game()
    table.play(60, moves(4))
    tick = table.ticks(0)
    at = tick + (CHECK_AT - tick) % 256

    def differ(console):
        console.ram[0x0300] ^= 0x01
    table.at_tick(at, differ, sides=(1,))
    while table.consoles[0].byte("net_mode") and table.ticks(0) < at + 16:
        table.play(10, moves(4))
    table.run(300)
    assert all(console.byte("net_mode") == 0 for console in table.consoles)


HELD = 0xF0                     # player 1's buttons as the game holds them


def test_a_press_is_read_late_in_the_pass(net_console):
    """On a network like a home's (2.5 ms each way, a delay of 1), this
    console's controller is read for the next tick in the NMI before the
    pass ends (net_read_late), not at the top of the pass: a press made at
    a moment chosen at random is read by the game a frame or so later than
    alone (2.2 frames), where at the top of the pass it took 5.1."""
    table = Table(net_console, delay=ms(2.5))
    table.start()
    table.to_game()
    table.run(200)
    ram = table.consoles[0].ram
    took = []
    for trial in range(8):
        table.run(60 + trial)               # standing still, a new phase each time
        for frame in range(40):
            table.run(1, (PAD_RIGHT, 0))
            if ram[HELD] & PAD_RIGHT:
                took.append(frame + 1)
                break
        table.run(30, (PAD_LEFT, 0))
        table.run(30)
    print("frames from a press to the game's read", took)
    assert len(took) == 8
    assert sum(took) / len(took) < 3.6
    assert table.delays() == (1, 1)
    table.same_game()


def the_others_buttons_kept(build, labels, have, buttons, ring):
    """The store of a tick of the other's buttons in the exchange
    (net/net.inc: lda net_have, sec, sbc net_tick, cmp #, found in the ROM by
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

    rom = (build / "rcr_net.nes").read_bytes()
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
