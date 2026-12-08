"""The status bar's split from the MMC3's IRQ (net/split.inc)."""

from itertools import islice

from drive import moves, play, title_script

LIVES = (0x34, 0x35)


def test_tiles_loaded_after_play_go_to_their_place(net_console, slow_console):
    """A screen after play loads its tiles into the CHR RAM from the work,
    where the frame's split may have left the halves swapped: the game over
    and the CONTINUE screen's tiles land where the _slow build's do (they
    went into the other half, and the screen was garbled)."""
    consoles = []
    for make in (net_console, slow_console):
        console = make()
        play(console, title_script(two_players=False) + list(islice(moves(3), 300)))
        for address in LIVES:
            console.ram[address] = 0
        console.count_calls("L7_F094")              # a screen's load of tiles
        play(console, list(islice(moves(4), 2400)))
        consoles.append(console)
    net, slow = consoles
    assert net.irqs > 200                           # the split's, in play
    assert net.calls_of("L7_F094") >= 1
    assert net.tiles(0x0000, 0x2000) == slow.tiles(0x0000, 0x2000)


SPLIT_REGISTERS = (0x2000, 0x2005, 0x2006)
DONE = 0x0FF0                           # a return address no code is at


def run_to(nes, pcs, limit=200000):
    """Step to an address of pcs; the address."""
    mpu = nes.mpu
    for _ in range(limit):
        if mpu.pc in pcs:
            return mpu.pc
        mpu.step()
    raise AssertionError("never came to %s" % [hex(p) for p in pcs])


def test_an_nmi_ends_a_split_it_breaks_into(net_console):
    """An NMI that breaks into the split's IRQ, or into the split itself,
    before any of its instructions, leaves nothing of it to be written after
    it: a split made late, then broken into, wrote the status bar's
    nametable into the next frame's from the vblank, and the next frame
    began with the status bar (on hardware, among stage 2's big asteroids).
    The NMI here is a lag's, as in the game the work is under way."""
    import copy
    nes = net_console()
    play(nes, title_script(two_players=False) + list(islice(moves(3), 300)))
    labels = nes.labels
    first, last = labels["net_irq_pushed"], labels["net_split_cancel"]
    writer = (labels["net_split"], last)

    def ready(nes):
        """The frame's split to make, with the hit come: the IRQ, as from
        the work, returning to DONE."""
        ram = nes.ram
        ram[labels["SPLIT_DONE"]] = 0
        ram[labels["PICTURE_DELAY"]] = 0
        ram[labels["SPLIT_ON"]] = 1
        ram[labels["WORK_BUSY"]] = 1
        nes.last_hit = True                 # the hit's flag set
        nes.mpu.pc = DONE
        nes.mpu.p &= ~nes.mpu.INTERRUPT
        nes.interrupts.append("irq")
        nes.mpu.irq()

    # The instructions of a whole split, from the IRQ.
    base = copy.deepcopy(nes)
    ready(base)
    steps = []
    while base.mpu.pc != DONE:
        if first <= base.mpu.pc < last:
            steps.append(base.mpu.pc)
        base.mpu.step()
    assert len(steps) > 20
    for at in sorted(set(steps)):
        trial = copy.deepcopy(nes)
        ready(trial)
        run_to(trial, {at})
        writes = []
        write_io = trial.write_io

        def watch(address, value, writes=writes, trial=trial, write_io=write_io):
            writes.append((trial.mpu.pc, address & 0x2007 if address < 0x4000 else address))
            write_io(address, value)
        trial.write_io = watch
        trial.nmi_depth += 1
        trial.interrupts.append("nmi")
        trial.mpu.nmi()
        run_to(trial, {DONE}, limit=400000)
        late = [(hex(pc), hex(a)) for pc, a in writes
                if writer[0] <= pc < writer[1] and a in SPLIT_REGISTERS]
        assert not late, "broken into at %04X: %s" % (at, late)
