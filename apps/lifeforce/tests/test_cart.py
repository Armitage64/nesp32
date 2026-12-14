"""The netplay ROM's cartridge, an MMC3 (net/cart.inc): with no session,
it is the original game, tick for tick, on another board, but for RANDOM's
stir, which is once a tick (net_stir) in place of the main loop's."""

from itertools import islice

from drive import moves, play, title_script

GAME_TICKS = 1500


def stir_once_a_tick(console):
    """The original, with RANDOM stirred as the netplay ROM stirs it: once
    a tick, after the controllers are read (net/net.inc, net_stir). The
    console skips the main loop, so there is no other stir."""
    labels = console.labels
    work, ram = labels["NMI_WORK"], console.ram
    random, ticks, pads = labels["RANDOM"], labels["TICK_COUNT"], labels["PAD_1"]
    step = console.mpu.step

    def stepped():
        if console.mpu.pc == work:
            value = ram[random]
            value = (5 * value + 1 + ram[ticks]) & 0xFF
            value = ((value ^ ram[pads]) + ram[pads + 1]) & 0xFF
            ram[random] = value
        step()
    console.mpu.step = stepped
    return console


def test_the_same_game_as_the_original(console, net_console):
    """The same buttons, tick by tick from power-on through stage 1, make
    the same game on both ROMs, given the same stir of RANDOM. (The MMC3's
    switches take longer than the UxROM's, the reset copies the PRG RAM's
    code first, and the read keeps OUT0 at mark, so the ticks may fall in
    other frames: they are compared tick by tick.) For one player, with
    port 2's buttons in it as the original takes them: the title's 2
    PLAYERS is the netplay menu on this ROM (test_menu.py)."""
    game = title_script(two_players=False) + list(islice(moves(3), GAME_TICKS))
    original, net = stir_once_a_tick(console()), net_console()
    assert play(original, game) == play(net, game)
    assert net.byte("TWO_PLAYERS") == 0
    assert net.irqs > len(net.frames) // 2     # the split's (net/split.inc)
    assert net.mirroring == 0           # vertical, as the game's board


def test_the_image_is_copied(net_console):
    """The reset puts net/cart.inc's and net/net.inc's code in the PRG RAM
    ($6000) as it is at $8100 in bank 8, the file's eighth, and the game's
    reset comes after, with bank 0 in. (Up to the sprite pass,
    net/sprites.inc, which writes into its own instructions as it goes.)"""
    nes = net_console()
    nes.run(20)
    end = nes.labels["net_sprites"] - 0x6000
    image = 7 * 0x4000 + 0x100
    assert bytes(nes.bus.prg_ram[:end]) == nes.bus.prg[image:image + end]
    assert nes.prg[7 * 0x4000] == 8     # bank 8's number, where the game looks for it
    assert nes.byte("MODE") == 1        # the title
    assert nes.byte("net_mode") == 0


DONE = 0x0FF0                           # a return address no code is at


def test_a_lag_that_breaks_into_a_switch_lets_it_finish(net_console):
    """A switch on the MMC3 is a register picked at $8000 and then its bank
    written to $8001, twice, and a lag's NMI, which switches to bank 3 for
    the sound engine and back, may come between any two writes. Wherever
    it comes, the switch ends with the bank it was asked for."""
    nes = net_console()
    nes.run(300)                        # the title, with the NMI on
    labels = nes.labels
    mpu = nes.mpu
    ram = nes.ram
    sp = mpu.sp
    entry = labels["net_set_bank"]
    want = 5

    def begin():
        mpu.sp = sp
        nes.bus[0x100 + mpu.sp] = (DONE - 1) >> 8
        nes.bus[0x100 + mpu.sp - 1] = (DONE - 1) & 0xFF
        mpu.sp -= 2
        mpu.pc, mpu.y = entry, want
        nes.write_mapper(0x8000, 6)     # bank 2 in, R6 picked last, as after a switch
        nes.write_mapper(0x8001, 4)
        nes.write_mapper(0x8000, 7)
        nes.write_mapper(0x8001, 5)
        # A lag (WORK_BUSY set), with the picture off: no wait for sprite 0.
        ram[labels["WORK_BUSY"]] = 1
        ram[labels["PPUMASK_COPY"]] = 0
        ram[labels["WORK_DONE"]] = 0
        nes.mask = 0
        nes.last_hit = False

    def run_to_done():
        for _ in range(200000):
            if mpu.pc == DONE:
                return
            mpu.step()
        raise AssertionError("never returned")

    begin()
    starts = []
    while mpu.pc != DONE:
        starts.append(mpu.pc)
        mpu.step()
    assert nes.banks[6:8] == [2 * want, 2 * want + 1]
    assert len(starts) == 10
    for start in starts:
        begin()
        while mpu.pc != start:
            mpu.step()
        nes.nmi_depth += 1
        mpu.nmi()
        run_to_done()
        assert nes.banks[6:8] == [2 * want, 2 * want + 1], hex(start)
        assert mpu.y == want, hex(start)
