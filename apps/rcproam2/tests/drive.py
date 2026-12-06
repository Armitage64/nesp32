"""Playing the game on the simulated console: from power-on to a race for
two, and the race after it.

A game is a list of the buttons held on the two controllers, a frame at a
time. `play` runs one through and keeps the digest of the game at every
frame.
"""

import random

PAD_A, PAD_B, PAD_SELECT, PAD_START = 0x80, 0x40, 0x20, 0x10
PAD_UP, PAD_DOWN, PAD_LEFT, PAD_RIGHT = 0x08, 0x04, 0x02, 0x01

# From power-on, as probes/common.lua has it: Rare's screen, then Start at
# 300 for the title, and Start at 500 for the initials screen. Player 2
# joins by holding Start there (560), and a new press (600) confirms its
# initials; player 1's Start at 900 and 1100 confirms its own and starts
# the race, which is under way by some 1250. B is the gas.
TITLE_AT = 300
INITIALS_AT = 500
JOIN_AT = 560
JOIN_CONFIRM_AT = 600
CONFIRM_AT = (900, 1100)
RACE_FRAMES = 1250
# Where the race may be poked in (RACE): on the initials screen, before the
# track loads.
POKE_AT = 600


def press_at(frames, length=3):
    return [(at, at + length) for at in frames]


def title_script(players=2):
    """From power-on to the start of the first race, for one player or
    two."""
    one = press_at((TITLE_AT, INITIALS_AT) + CONFIRM_AT)
    two = press_at((JOIN_AT, JOIN_CONFIRM_AT), 8) if players == 2 else []
    script = []
    for frame in range(1, RACE_FRAMES + 1):
        pads = [0, 0]
        if any(start <= frame < end for start, end in one):
            pads[0] = PAD_START
        if any(start <= frame < end for start, end in two):
            pads[1] = PAD_START
        script.append(tuple(pads))
    return script


TITLE_MODE = 6                      # NMI_MODE_NUMBER on the title
TITLE_SEEN_AT = 332                 # the frame the title comes in, from Start at 300


def to_title(nes, frames=1000):
    """From power-on to the title: Rare's screens, which a busy loop in the
    main code times (so they last longer on a board with slower bank
    switches), cut short by Start at TITLE_AT, as title_script has it.
    Returns once the title's NMI has run."""
    for frame in range(1, frames + 1):
        start = TITLE_AT <= frame < TITLE_AT + 3
        nes.run(1, pads=(PAD_START if start else 0, 0))
        if frame > TITLE_AT + 3 and nes.ram[0x0755] == TITLE_MODE:
            return
    raise AssertionError("no title")


def from_title(players=2):
    """title_script from the frame the title came in at."""
    return title_script(players)[TITLE_SEEN_AT:]


def local_game(nes, players=2):
    """On the netplay ROM, from the title: Start, which is its menu, then
    LOCAL GAME (Down twice and A), and the rest of title_script from the
    initials screen on, to a race."""
    script = [(PAD_START, 0)] * 3 + [(0, 0)] * 60
    for pad in (PAD_DOWN, PAD_DOWN, PAD_A):
        script += [(pad, 0)] * 3 + [(0, 0)] * 10
    script += title_script(players)[INITIALS_AT + 3:]
    for pads in script:
        nes.run(1, pads=pads)


def press(buttons, frames=3, rest=30, other=0):
    """Buttons on controller 1 for a few frames, and then none for a while."""
    return [(buttons, other)] * frames + [(0, 0)] * rest


STEER = (0, 0, 0, PAD_LEFT, PAD_RIGHT, PAD_A, PAD_DOWN)


def moves(seed, hold=12):
    """Both players' buttons, changed every `hold` frames, for ever: the
    gas held most of the time, some steering, now and then a missile (A)."""
    rng = random.Random(seed)
    while True:
        pads = tuple((PAD_B if rng.random() < 0.85 else 0) | rng.choice(STEER)
                     for _ in range(2))
        for _ in range(hold):
            yield pads


def probe_driving(start=RACE_FRAMES, frames=10000):
    """probes/common.lua's buttons after the title: the gas from 1500, a
    tap of steering each way every 360 frames from 1700 (the two players
    the other way round), and from 4000 Start every 150 frames for the
    screens after a race. In Mesen a race takes some 2,400 frames so."""
    script = []
    for frame in range(start + 1, start + frames + 1):
        pads = []
        for port in (0, 1):
            buttons = PAD_B if frame >= 1500 else 0
            turn = frame // 90 % 4
            if frame >= 1700 and frame % 90 < 12 and turn in (1, 3):
                left = (turn == 1) == (port == 0)
                buttons |= PAD_LEFT if left else PAD_RIGHT
            if frame >= 4000 and frame % 150 < 3:
                buttons = PAD_START | buttons & ~PAD_B
            pads.append(buttons)
        script.append(tuple(pads))
    return script


def play(nes, game):
    """Run the game a frame at a time. The digest after each."""
    states = []
    for pads in game:
        nes.run(1, pads=pads)
        states.append(nes.state())
    return states


# The netplay menu's font (tools/font.py): tile = ASCII less $20.
MENU_CURSOR_TILE = ord(">") - 0x20


def screen_row(console, row):
    """A row of the menu's screen as text, with ? for any other tile."""
    return "".join(chr(tile + 0x20) if tile < 0x40 else "?"
                   for tile in console.tiles(32 * row, 32, nametable=0))


def screen_text(console):
    return "\n".join(screen_row(console, row) for row in range(30))


def marker_row(console):
    """The row of the menu's screen the cursor is beside; None with it
    hidden."""
    y, tile = console.oam[0], console.oam[1]
    if y >= 0xEF or tile != MENU_CURSOR_TILE:
        return None
    return (y + 1) // 8


# play_ticks' frames to spare: the screens' loading.
MAX_WAIT_FRAMES = 3000
READ_PADS = 0xCF20                  # bank 0: every screen's read of the controllers
READ_PADS_BANK = 0


def play_ticks(nes, game, digest=None):
    """Run the game a tick at a time: each tick's buttons are on the
    controllers when the game reads them (READ_PADS), so a frame that
    overran does not move them to another tick. The digest at the start of
    each read, before it: nes.state(), or digest(nes).

    A tick is an NMI that finds the game waiting for it (nes.tick).
    The race's work is all in its NMI, but on other screens it is in the
    main code, a frame of it at a time, and while a screen loads, the main
    code is busy for many frames: the NMIs then read the controllers, but
    the game does nothing with what they read, and how many there are
    depends on how fast the board is. Those reads see the last tick's
    buttons again. (The netplay ROM in a session sees none in them:
    net/ticks.inc.)"""
    states = []
    step = nes.mpu.step
    held = [(0, 0)]

    def stepped():
        if nes.mpu.pc == READ_PADS and nes.bank == READ_PADS_BANK and len(states) < len(game):
            if not nes.tick:
                nes.pads = list(held[0])
            else:
                held[0] = game[len(states)]
                nes.pads = list(held[0])
                states.append(digest(nes) if digest else nes.state())
        step()
    nes.mpu.step = stepped
    try:
        for _ in range(2 * len(game) + MAX_WAIT_FRAMES):
            if len(states) == len(game):
                break
            nes.run(1)
        else:
            raise AssertionError(f"the game stopped reading its controllers after {len(states)} reads")
    finally:
        nes.mpu.step = step
    return states
