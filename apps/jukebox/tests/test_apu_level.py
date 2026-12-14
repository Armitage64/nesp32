"""tools/apu_level.py: how loud the APU's channels are, frame by frame, as
the documented APU has it (nesdev's wiki: APU Envelope, APU Length Counter,
APU Triangle). nesp32's tests/test_nsf.py holds nsf.c's to the same tracks.
"""

import apu_level


def level_after(writes, frames):
    level = apu_level.Level()
    for register, value in writes:
        level.write(register, value)
    for _ in range(frames):
        level.frame()
    return level


def test_a_constant_volume_is_its_own_and_an_envelope_starts_at_15():
    constant = level_after([(0x00, 0x1A), (0x02, 0x40), (0x03, 0x08)], 0)
    envelope = level_after([(0x00, 0x05), (0x02, 0x40), (0x03, 0x08)], 0)
    assert constant.channels[apu_level.PULSE1].level() == 10
    assert envelope.channels[apu_level.PULSE1].level() == 15


def test_an_envelope_comes_down_a_step_every_period_and_one_quarter_frames():
    # Period 3: a step every 4 quarter frames, one a frame. The first
    # quarter frame only starts it, at 15, so the first step is a frame on.
    writes = [(0x00, 0x03), (0x02, 0x40), (0x03, 0x08)]
    assert [level_after(writes, frames).channels[0].level() for frames in range(5)] == [
        15, 15, 14, 13, 12]


def test_an_envelope_stays_at_nothing_unless_it_loops():
    # Period 0: a step every quarter frame, so 15 steps after it starts it
    # is at nothing, at the end of the fourth frame.
    once = [(0x00, 0x00), (0x02, 0x40), (0x03, 0x08)]
    looped = [(0x00, 0x20), (0x02, 0x40), (0x03, 0x08)]
    assert level_after(once, 4).channels[0].level() == 0
    assert level_after(once, 5).channels[0].level() == 0
    assert level_after(looped, 4).channels[0].level() == 0
    assert level_after(looped, 5).channels[0].level() == 12   # round to 15, and on


def test_a_length_counter_runs_down_at_two_a_frame_unless_held():
    note = [(0x00, 0x1F), (0x02, 0x40), (0x03, 0x08)]      # 254 halves of a frame
    assert level_after(note, 126).audible() and not level_after(note, 127).audible()
    held = [(0x00, 0x3F), (0x02, 0x40), (0x03, 0x08)]
    assert level_after(held, 1000).audible()


def test_a_channel_disabled_is_silent_and_its_notes_are_not_loaded():
    assert not level_after([(0x15, 0x0E), (0x00, 0x1F), (0x02, 0x40), (0x03, 0x08)],
                           1).audible()
    assert not level_after([(0x00, 0x1F), (0x02, 0x40), (0x03, 0x08), (0x15, 0x00)],
                           1).audible()


def test_a_pulse_too_high_to_play_and_a_volume_of_nothing_are_silent():
    assert not level_after([(0x00, 0x1F), (0x02, 0x07), (0x03, 0x08)], 1).audible()
    assert not level_after([(0x00, 0x10), (0x02, 0x40), (0x03, 0x08)], 1).audible()
    assert level_after([(0x0C, 0x1F), (0x0E, 0x00), (0x0F, 0x08)], 1).audible()


def test_the_triangle_sounds_while_both_its_counters_do():
    # Linear counter 10, its control clear: 10 quarter frames, two and a half frames.
    note = [(0x08, 0x0A), (0x0B, 0x08)]
    assert level_after(note, 2).audible() and not level_after(note, 3).audible()
    held = [(0x08, 0xFF), (0x0B, 0x08)]                 # control set: reloaded each quarter
    assert level_after(held, 1000).audible()
