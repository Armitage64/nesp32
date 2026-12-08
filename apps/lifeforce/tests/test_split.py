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
