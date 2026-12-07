"""Playing a Console by the game's ticks rather than the picture's frames.

Life Force reads the controllers once for each tick, in its NMI, as
Contra does. A tick that overruns takes two of the picture's frames, and
which frames is a matter of cycles, so two consoles are compared tick for
tick. `play` holds each tick's buttons from before the NMI that reads
them, and keeps a digest of the game's memory as each tick finds it.
"""

import random

from console import (PAD_A, PAD_B, PAD_DOWN, PAD_LEFT, PAD_RIGHT, PAD_SELECT, PAD_START, PAD_UP,
                     PPUCTRL_NMI)

BOOT_TICKS = 150                # the title is up; its demo starts at some 240
MODE_PLAY = 5                   # MODE while a stage is played (and in the demo)
KONAMI = (PAD_UP, PAD_UP, PAD_DOWN, PAD_DOWN, PAD_LEFT, PAD_RIGHT, PAD_LEFT, PAD_RIGHT,
          PAD_B, PAD_A)


def title_script(two_players=True, konami=True):
    """The buttons, tick by tick, from power-on to a game: the Konami code
    (30 lives each), Select for 2 PLAYERS, and Start."""
    script = [(0, 0)] * BOOT_TICKS
    presses = (list(KONAMI) if konami else []) + ([PAD_SELECT] if two_players else []) + [PAD_START]
    for pad in presses:
        script += [(pad, 0)] * 3 + [(0, 0)] * 5
    return script


def moves(seed):
    """An endless run of (pad 1, pad 2), a new pair every tick: two players
    who fire, weave and drift."""
    rng = random.Random(seed)
    held = [0, 0]
    while True:
        for player in range(2):
            if rng.random() < 0.1:
                held[player] = rng.choice((0, PAD_UP, PAD_DOWN, PAD_LEFT, PAD_RIGHT,
                                           PAD_UP | PAD_RIGHT, PAD_DOWN | PAD_LEFT))
        yield tuple(held[p] | (PAD_B if rng.random() < 0.5 else 0)
                    | (PAD_A if rng.random() < 0.05 else 0) for p in range(2))


def play(console, script):
    """Play a list of each tick's buttons from where the console is. It
    returns the digest of the game's memory before each tick."""
    busy = console.labels["WORK_BUSY"]
    states = []

    def on_vblank(nes):
        # An NMI that finds WORK_BUSY set is a lag: it reads nothing. With
        # the NMI off there is no tick at all, as while the reset is under
        # way, however many vblanks it takes.
        if not nes.ctrl & PPUCTRL_NMI or nes.ram[busy] or len(states) > len(script):
            return
        states.append(nes.state())
        if len(states) <= len(script):
            nes.pads = list(script[len(states) - 1])

    console.on_vblank = on_vblank
    while len(states) <= len(script):
        console.run(1)
    console.on_vblank = None
    return states[1:]


# The netplay menu's font (tools/font.py): tile = ASCII less $20, on the
# second nametable (net/menu.inc).
MENU_NT = 0x2400
MENU_CURSOR_TILE = ord(">") - 0x20


def screen_row(console, row):
    """A row of the menu's screen as text, with ? for any other tile."""
    return "".join(chr(tile + 0x20) if tile < 0x40 else "?"
                   for tile in console.tiles(MENU_NT + 32 * row, 32))


def screen_text(console):
    return "\n".join(screen_row(console, row) for row in range(30))


def marker_row(console):
    """The row of the menu's screen the cursor is beside; None with it
    hidden. From the menu's page of sprites: the game's NMI sends its own
    to the OAM before it gives the menu the NMI, which sends the menu's,
    so the OAM itself has the game's for a moment each frame."""
    page = console.labels["menu_oam"]
    y, tile = console.bus[page], console.bus[page + 1]
    if y >= 0xEF or tile != MENU_CURSOR_TILE:
        return None
    return (y + 1) // 8
