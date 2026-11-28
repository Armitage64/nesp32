"""How loud each channel of the APU is, frame by frame: enough to fade a
track out and to hear that it has ended.

This is not an audio emulator either (apu_model is the model of what a
write does to the order of a frame's). It follows what decides a channel's
volume: the pulse and noise channels' envelopes and their constant volumes,
the length counters, and the triangle's linear counter, clocked as an
NTSC console's frame sequencer clocks them in its four steps: four quarter
frames and two half frames a frame. Where a frame's writes fall within it,
and $4017's own clocking, are not followed. The pulse's sweep is not
followed either, but for a period too low to sound.

nesp32's nsf.c has the same, and the tests hold the two to the same tracks.
"""

LENGTHS = (10, 254, 20, 2, 40, 4, 80, 6, 160, 8, 60, 10, 14, 12, 26, 14,
           12, 16, 24, 18, 48, 20, 96, 22, 192, 24, 72, 26, 16, 28, 32, 30)

PULSE1, PULSE2, TRIANGLE, NOISE = range(4)
VOLUME_REGISTERS = {0x00: PULSE1, 0x04: PULSE2, 0x0C: NOISE}
LENGTH_LOADS = {0x03: PULSE1, 0x07: PULSE2, 0x0B: TRIANGLE, 0x0F: NOISE}
PULSE_MUTE_BELOW = 8


class Channel:
    __slots__ = ("length", "halt", "constant", "volume", "start", "divider", "decay", "period")

    def __init__(self):
        self.length = 0
        self.halt = False
        self.constant = False
        self.volume = 0         # the constant volume, or the envelope's period
        self.start = False
        self.divider = 0
        self.decay = 0
        self.period = 0         # a pulse's timer

    def level(self):
        """Its volume, by its envelope or constant, whether it sounds or not:
        what a fade scales."""
        if self.constant:
            return self.volume
        return 15 if self.start else self.decay

    def quarter(self):
        if self.start:
            self.start = False
            self.decay = 15
            self.divider = self.volume
        elif self.divider == 0:
            self.divider = self.volume
            if self.decay:
                self.decay -= 1
            elif self.halt:     # the envelope loops
                self.decay = 15
        else:
            self.divider -= 1

    def half(self):
        if self.length and not self.halt:
            self.length -= 1


class Level:
    """The APU's channels, as far as their volume goes. A track begins with
    the four enabled, as the jukebox's do (vgm2jbs.enable_channels)."""

    def __init__(self):
        self.channels = [Channel() for _ in range(4)]
        self.enabled = 0x0F
        self.linear = 0
        self.linear_reload = 0
        self.linear_control = False
        self.reload = False

    def write(self, register, value):
        channels = self.channels
        if register in VOLUME_REGISTERS:
            channel = channels[VOLUME_REGISTERS[register]]
            channel.halt = bool(value & 0x20)
            channel.constant = bool(value & 0x10)
            channel.volume = value & 0x0F
        elif register in (0x02, 0x06):
            channel = channels[register >> 2]
            channel.period = channel.period & 0x700 | value
        elif register == 0x08:
            self.linear_control = bool(value & 0x80)
            channels[TRIANGLE].halt = self.linear_control
            self.linear_reload = value & 0x7F
        elif register == 0x15:
            self.enabled = value & 0x0F
            for index, channel in enumerate(channels):
                if not self.enabled & 1 << index:
                    channel.length = 0
        if register in LENGTH_LOADS:
            index = LENGTH_LOADS[register]
            channel = channels[index]
            if self.enabled & 1 << index:
                channel.length = LENGTHS[value >> 3]
            if index == TRIANGLE:
                self.reload = True
            else:
                channel.start = True
                if index != NOISE:
                    channel.period = channel.period & 0xFF | (value & 0x07) << 8

    def frame(self):
        """A frame's clocking of them: quarter, half, quarter, half."""
        for step in range(4):
            for index in (PULSE1, PULSE2, NOISE):
                self.channels[index].quarter()
            if self.reload:
                self.linear = self.linear_reload
            elif self.linear:
                self.linear -= 1
            if not self.linear_control:
                self.reload = False
            if step & 1:
                for channel in self.channels:
                    channel.half()

    def audible(self):
        """Whether anything sounds."""
        for index in (PULSE1, PULSE2, NOISE):
            channel = self.channels[index]
            if not channel.length or not channel.level():
                continue
            if index != NOISE and channel.period < PULSE_MUTE_BELOW:
                continue
            return True
        return bool(self.channels[TRIANGLE].length and self.linear)
