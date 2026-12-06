"""The original ROM on the simulated console: that it gets from power-on
to a race for two, that both controllers drive a car, that the same
buttons make the same game, and what its frames leave for the link."""

from itertools import islice

from drive import PAD_B, RACE_FRAMES, moves, play, title_script

NMI_MODE_NUMBER = "NMI_MODE_NUMBER"
NMI_RACE_MODE = 0
FOUR_SCORE_IN = "FOUR_SCORE_IN"
PADS_HELD = "PADS_HELD"


def test_race_for_two(console):
    """The buttons of tests/drive.py reach a race (the NMI's mode 0), with
    the race's NMI on in every frame but the odd one, and no Four Score
    found."""
    nes = console()
    play(nes, title_script(2))
    assert nes.byte(NMI_MODE_NUMBER) == NMI_RACE_MODE
    start = len(nes.frames)
    play(nes, [(PAD_B, PAD_B)] * 300)
    frames = nes.frames[start:]
    assert nes.byte(NMI_MODE_NUMBER) == NMI_RACE_MODE
    assert sum(frame.lag for frame in frames) < 5
    assert nes.byte(FOUR_SCORE_IN) == 0
    assert nes.byte(PADS_HELD) == PAD_B and nes.byte(PADS_HELD, 1) == PAD_B


def test_both_controllers_drive(console):
    """The gas held on one controller and then on the other makes a
    different race each time: two players' cars."""
    after = []
    for pads in ((PAD_B, 0), (0, PAD_B), (0, 0)):
        nes = console()
        play(nes, title_script(2))
        play(nes, [pads] * 120)
        after.append(nes.state())
    assert len(set(after)) == 3


def test_same_game_twice(console):
    """The same buttons make the same game: nothing of the digest depends
    on anything but them."""
    game = title_script(2) + list(islice(moves(1), 1000))
    first, second = console(), console()
    assert play(first, game)[RACE_FRAMES:] == play(second, game)[RACE_FRAMES:]


def test_race_frame_time(console):
    """The race's NMI, two players and two of the computer's cars, as the
    plan measured it in Mesen (some 23,700 cycles on race 1): the busy
    time of a frame, and how few frames run past the next vblank."""
    nes = console()
    play(nes, title_script(2))
    start = len(nes.frames)
    play(nes, list(islice(moves(2), 1500)))
    frames = nes.frames[start:]
    busy = sorted(frame.busy for frame in frames)
    assert 18000 < busy[len(busy) // 2] < 27000
    assert sum(frame.lag for frame in frames) < len(frames) // 50
