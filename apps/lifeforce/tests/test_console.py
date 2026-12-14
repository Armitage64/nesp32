"""The game on the simulated console: that it runs and splits its screen,
that the original is not the same game on two consoles, and that with its
main loop's stir left out it is (PLAN.md, "Timing")."""

from itertools import islice

from console import FRAME_CYCLES
from drive import MODE_PLAY, moves, play, title_script

PLAY_TICKS = 700


def game(seed, ticks=PLAY_TICKS):
    return title_script() + list(islice(moves(seed), ticks))


def first_difference(one, other):
    return next((tick for tick, pair in enumerate(zip(one, other)) if pair[0] != pair[1]), None)


def test_reaches_a_two_player_game_with_its_split(console):
    nes = console()
    play(nes, title_script())
    nes.count_calls("SPLIT")
    play(nes, list(islice(moves(1), 600)))
    assert nes.byte("MODE") == MODE_PLAY
    assert nes.byte("TWO_PLAYERS") == 1
    assert nes.byte("STAGE") == 0
    # The status bar is split from sprite 0's hit, every frame once the
    # stage is on the screen.
    assert nes.calls_of("SPLIT") > 400
    assert nes.samples == 0             # no drum samples


def test_original_is_not_the_same_on_two_consoles(console):
    """The original stirs RANDOM in its main loop for as long as the CPU
    is idle, so consoles whose frames differ a little play other games."""
    one = play(console(stir_idle=True), game(1))
    other = play(console(stir_idle=True, frame_cycles=FRAME_CYCLES * 0.99), game(1))
    assert first_difference(one, other) is not None


def test_without_the_stir_the_buttons_alone_make_the_game(console):
    """With the main loop's stir left out (the console skips the loop),
    the game hangs on the buttons alone: not on the length of the frames,
    which moves where its work is cut by the next NMI, where the split's
    budget runs out, and how long it waits for sprite 0."""
    one = play(console(), game(1))
    assert first_difference(one, play(console(frame_cycles=FRAME_CYCLES * 0.93), game(1))) is None
    assert first_difference(one, play(console(frame_cycles=FRAME_CYCLES * 1.05), game(1))) is None


def test_other_buttons_other_game(console):
    assert play(console(), game(1))[-1] != play(console(), game(2))[-1]
