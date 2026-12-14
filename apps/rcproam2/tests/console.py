"""R.C. Pro-Am II's ROM on py65, with as much of an NES round it as the ROM
uses.

After Rescue Rangers' console (apps/rescuerangers/tests/console.py), with
what this game has of its own:

- A frame clock. A vblank comes every 29780.5 CPU cycles, and with it an
  NMI if the ROM has them on. The game runs in its NMI: the race's handler
  (NMI_RACE) turns the NMI off as it starts and back on as it ends,
  reading PPUSTATUS just before so as not to be interrupted at once. A
  frame whose work runs past the next vblank misses that vblank's NMI: the
  frame after it says `lag`. Meanwhile the main loop waits in a loop that
  reads a byte the NMI sets (RACE_WAIT, and others like it), which is
  skipped rather than stepped.
- The PPU's registers as far as the game's logic can tell: the vblank flag
  of PPUSTATUS; the sprite-0 hit, which the race waits for at the foot of
  the status bar, set on the line below sprite 0's Y while the picture is
  on and cleared as the vblank ends; and PPUADDR and PPUDATA writing to
  the pattern tables (CHR RAM), nametables and palettes, which the tests
  can read back. Nothing is drawn. AxROM's one screen: the nametable is
  the first or second of the console's two, by bit 4 of the bank's write.
- OAM filled by the DMA at $4014, with the cycles it takes.
- Controllers 1 and 2 as shift registers loaded from `pads`. Port 2 can be
  given to a serial line instead (joy2_level, on_joy1), as in nes-wiki.
  Controllers 3 and 4 (a Four Score) are not there: what the game reads of
  them is the console's 1s after the eighth bit.
- The cartridge, as the ROM's header says. The original's is an AxROM: a
  write to $8000-$FFFF picks the 32 KB bank of $8000-$FFFF by its bits 0
  to 2, and the nametable by bit 4. The game writes its banks' numbers to
  a table of them (BANK_TABLE), so that what it writes is what the ROM has
  there: no bus conflict. The netplay ROM's is an MMC5 (net/cart.inc), as
  far as the ROM uses it: PRG modes 0 to 3 by $5113-$5117, powered on in
  mode 3 with $5117 = $FF; 8 KB of PRG RAM at $6000, written while $5102
  and $5103 allow it; the four nametables by $5105, each the console's
  first or second; the multiplier; ExRAM as RAM; and the scanline IRQ
  ($5203, $5204), at the start of each line of the picture while it is
  on. Each frame notes which nametable its first 8 lines began with
  (top_pages), where R.C. Pro-Am II's race has its status bar. Its CHR
  banks are only kept: the CHR is the console's 8 KB here whatever they
  say.

Time is in CPU cycles. The main loop's waits for the NMI and the serial
receiver's looks at a line that rests at mark are skipped rather than
stepped. (The reset's waits for the vblank flag are stepped: it counts
them.) Each
frame's record says how many cycles the game was busy for, which is what
the link has to fit beside.

Two consoles do not share a clock. `frame_cycles` sets how long this one's
frames are, and run_until runs it to a cycle of its own, so a test can run
two side by side, a slice at a time, with one a little fast.
"""

import hashlib
import math

from py65.devices.mpu6502 import MPU

FRAME_CYCLES = 29780.5
LINE_CYCLES = 341 / 3           # 113.67: a line of the picture
VBLANK_CYCLES = 20 * LINE_CYCLES    # 2273: the vblank flag stands this long
PRG_START = 0x8000
BANK_SIZE = 0x8000              # AxROM's banks: all of $8000-$FFFF
WINDOW = 0x2000                 # the CPU's $8000-$FFFF as four of 8 KB
INES_HEADER = 16
PRG_RAM_START = 0x6000
PRG_RAM_SIZE = 0x2000
RAM_SIZE = 0x800
MAPPER_AXROM, MAPPER_MMC5 = 7, 5
MMC5_START = 0x5000
NET_TICK = 0x0000               # in the PRG RAM: net/ticks.inc's net_tick
EXRAM_START = 0x5C00

PPUCTRL, PPUMASK, PPUSTATUS = 0x2000, 0x2001, 0x2002
PPUSCROLL, PPUADDR, PPUDATA = 0x2005, 0x2006, 0x2007
OAMDMA, JOY1, JOY2 = 0x4014, 0x4016, 0x4017
PPUCTRL_NMI, PPUCTRL_DOWN = 0x80, 0x04
PPUMASK_SHOW = 0x18             # the background or the sprites on
VBLANK_FLAG, SPRITE0_FLAG = 0x80, 0x40
DMA_CYCLES = 513
RTI = 0x40

PAD_A, PAD_B, PAD_SELECT, PAD_START = 0x80, 0x40, 0x20, 0x10
PAD_UP, PAD_DOWN, PAD_LEFT, PAD_RIGHT = 0x08, 0x04, 0x02, 0x01

# The main loop's waits for the NMI: a byte read and compared, and a
# branch back to the read while it is not what is waited for. The NMI
# alone changes it, so the time to the next vblank is skipped.
#   lda abs / cmp #n / bne back       lda abs / beq back, bne back
#   lda zp / cmp #n / bne back        lda zp / beq back, bne back
LDA_ABS, LDA_ZP, CMP_IMM, BEQ, BNE = 0xAD, 0xA5, 0xC9, 0xF0, 0xD0
RESET_STUB = 0xFF80             # every bank's reset, the stub's
# The main code's other waits for the NMI, by bank and address: the
# title's, for its timer ($04CF) or Start ($044B), which the NMI moves.
WAITS = frozenset((0, address) for address in (
    0x89B5, 0x89B8, 0x89BA, 0x89BD, 0x89CA, 0x89CD, 0x89CF, 0x89D2))
# The serial receiver's wait for a start bit: four looks, each bit $4017 /
# bne, then dex / bne, 29 cycles in all. X counts those. (A run of looks
# with no dex after the fourth is where a frame's next byte is due, and is
# not skipped.)
HUNT = bytes((0x2C, 0x17, 0x40, 0xD0))
HUNT_LOOKS = 4
HUNT_REST = (0xCA, 0xD0)        # after the last look
HUNT_CYCLES = 29


def load_labels(path):
    """Every name in ld65's debug file with its value: labels, and the
    constants that name the game's memory."""
    labels = {}
    with open(path) as handle:
        for line in handle:
            if not line.startswith("sym\t"):
                continue
            fields = dict(field.split("=", 1) for field in line[4:].strip().split(","))
            name = fields["name"].strip('"')
            if "val" in fields and not name.startswith("@"):
                labels[name] = int(fields["val"], 16)
    return labels


def idle_loop(code):
    """Whether the seven bytes at an address are a wait for the NMI: a
    byte of RAM read, and a branch back to the read until it changes."""
    if code[0] == LDA_ABS:
        size = 3
        if code[1] | code[2] << 8 >= RAM_SIZE:
            return False
    elif code[0] == LDA_ZP:
        size = 2
    else:
        return False
    if code[size] == CMP_IMM:
        return code[size + 2] == BNE and code[size + 3] == 0x100 - (size + 4)
    return code[size] in (BEQ, BNE) and code[size + 1] == 0x100 - (size + 2)


class Frame:
    """One frame, from the vblank that began it to the next."""

    def __init__(self, start):
        self.start = start
        self.nmi_cycles = 0     # the handler's length; 0 if no NMI fired
        self.busy = 0           # cycles not spent waiting for the next NMI
        self.lag = False        # its vblank came with the NMI off, or in the NMI
        self.top_pages = set()  # the nametable pages lines 0 to 7 began with
        self.scrolled = None    # the picture on as it began: the PPU took its scroll
        self.dma_end = None     # the cycle of the frame its OAM DMA ended at, if one
        self.late_writes = 0    # writes to the PPU's memory while it drew (garbled)
        self.turned_on = None   # the cycle of the frame the picture was last turned on at
        self.pads = (0, 0)


class Bus:
    """The CPU's address space. py65 reads and writes it by index."""

    def __init__(self, console, prg):
        self.console = console
        self.ram = bytearray(RAM_SIZE)
        self.prg_ram = bytearray(PRG_RAM_SIZE)
        self.prg_ram_on = False         # read and written: AxROM has none
        self.prg_ram_writable = True    # the MMC5's $5102 and $5103
        self.prg = prg
        # Where each 8 KB of $8000-$FFFF is in the PRG.
        self.windows = [0, WINDOW, 2 * WINDOW, 3 * WINDOW]
        self.written = None         # a bytearray: the RAM written since (watch_writes)

    def __getitem__(self, address):
        if address >= PRG_START:
            return self.prg[self.windows[(address - PRG_START) >> 13] + (address & 0x1FFF)]
        if address < 0x2000:
            return self.ram[address & 0x7FF]
        if address >= PRG_RAM_START:
            return self.prg_ram[address - PRG_RAM_START] if self.prg_ram_on else address >> 8
        return self.console.read_io(address)

    def __setitem__(self, address, value):
        if address < 0x2000:
            self.ram[address & 0x7FF] = value
            if self.written is not None:
                self.written[address & 0x7FF] = 1
        elif address >= PRG_START:
            self.console.write_mapper(address, value)
        elif address >= PRG_RAM_START:
            if self.prg_ram_on and self.prg_ram_writable:
                self.prg_ram[address - PRG_RAM_START] = value
        else:
            self.console.write_io(address, value)

    def code(self, address, length):
        """Bytes of the program as they are mapped now."""
        return bytes(self[(address + offset) & 0xFFFF] for offset in range(length))

    def map_mmc5(self, mode, registers):
        """The MMC5's PRG mode and its registers $5114-$5117 (ROM only:
        no PRG RAM is mapped above $8000 here)."""
        windows = len(self.prg) // WINDOW
        r4, r5, r6, r7 = registers
        if mode == 0:
            banks = [(r7 & ~3) + n for n in range(4)]
        elif mode == 1:
            banks = [(r5 & ~1), (r5 & ~1) + 1, (r7 & ~1), (r7 & ~1) + 1]
        elif mode == 2:
            banks = [(r5 & ~1), (r5 & ~1) + 1, r6, r7]
        else:
            banks = [r4, r5, r6, r7]
        self.windows = [((bank & 0x7F) % windows) * WINDOW for bank in banks]

    def map_32k(self, bank):
        banks = len(self.prg) // BANK_SIZE
        start = (bank % banks) * BANK_SIZE
        self.windows = [start + window * WINDOW for window in range(4)]

    def bank_at(self, address):
        """The 32 KB bank at an address."""
        return self.windows[(address - PRG_START) >> 13] // BANK_SIZE


class Console:
    def __init__(self, rom_path, labels_path=None, frame_cycles=FRAME_CYCLES, nmi_extra=None):
        with open(rom_path, "rb") as handle:
            rom = handle.read()
        # The names of several debug files; the first to have a name wins.
        self.labels = {}
        for path in ([labels_path] if isinstance(labels_path, str) else labels_path or []):
            for name, value in load_labels(path).items():
                self.labels.setdefault(name, value)
        self.prg = bytes(rom[INES_HEADER:INES_HEADER + rom[4] * 0x4000])
        self.mapper = rom[6] >> 4 | (rom[7] & 0xF0)
        assert self.mapper in (MAPPER_AXROM, MAPPER_MMC5), self.mapper
        self.bus = Bus(self, self.prg)
        self.ram = self.bus.ram
        self.vram = bytearray(0x4000)
        self.oam = bytearray(256)
        self.ctrl = self.mask = 0
        self.t = self.v = self.w = 0
        self.read_buffer = 0
        self.vblank_unread = False
        self.pages = [0, 0, 0, 0]   # each nametable's page of the console's two
        self.pads = [0, 0]
        self._pad_shift = [0, 0]
        self._strobe = 0
        self.frames = []
        self.frame = Frame(0.0)     # the time before the first vblank
        self.frame_cycles = frame_cycles
        # Cycles each NMI takes more, by the frame's number (a function), as
        # a session's exchanges would: a slower board, or an uneven one.
        self.nmi_extra = nmi_extra
        self.next_vblank = frame_cycles
        self.nmi_depth = 0          # NMI handlers not yet returned from
        # Port 2 as a serial line (wire.py): the level of D0 at a cycle,
        # when it next leaves mark, and where OUT0's writes go. None leaves
        # controller 2 on the port.
        self.joy2_level = None
        self.joy2_quiet_until = None
        self.on_joy1 = None
        self.on_vblank = None       # called with the console before each NMI
        self.host = None            # called every host_every cycles
        self.host_every = 0
        self._host_at = 0
        self.calls = {}             # address: times the program has come to it (count_calls)
        self.call_banks = {}        # address: the bank it must be in to count, if one
        self.marks = {}             # address: [(frame, cycle in it)] (mark)
        self.hooks = {}             # address: (bank or None for any, function called with the console)
        self._idle = {}             # (bank, address): whether it is a wait for the NMI
        # AxROM powers on in bank 0 on most boards; the stub is in every
        # bank, so any would do. The MMC5 in PRG mode 3, with the last 8 KB
        # at $E000.
        self.prg_mode = 3
        self.prg_registers = [0xFF, 0xFF, 0xFF, 0xFF]
        self.mmc5 = {}              # the MMC5's other registers, as written
        self.exram = bytearray(0x400)
        self.multiplier = [0xFF, 0xFF]
        self.irq_pending = False    # the MMC5's scanline IRQ, until $5204 is read
        self.irq_depth = 0          # IRQ handlers not yet returned from
        self.irqs = 0               # IRQs taken
        self.line = 0               # the next line of the picture to begin
        if self.mapper == MAPPER_MMC5:
            self.bus.prg_ram_on = True
            self.bus.prg_ram_writable = False
            self.bus.map_mmc5(self.prg_mode, self.prg_registers)
        else:
            self.bus.map_32k(0)
        self.mpu = MPU(memory=self.bus)
        self.mpu.pc = self.bus[0xFFFC] | self.bus[0xFFFD] << 8

    @property
    def in_nmi(self):
        return self.nmi_depth > 0

    @property
    def now(self):
        return self.mpu.processorCycles

    # --- the registers ---------------------------------------------------------

    def sprite0_at(self):
        """The cycle of this frame that sprite 0's hit comes at, or None."""
        y = self.oam[0]
        if y >= 239 or not self.mask & PPUMASK_SHOW:
            return None
        return self.frame.start + VBLANK_CYCLES + LINE_CYCLES * (y + 2) + self.oam[3] / 3

    def read_io(self, address):
        if address < 0x4000:
            address &= 0x2007
            if address == PPUSTATUS:
                value = 0
                now = self.now + 3
                if self.vblank_unread and now < self.frame.start + VBLANK_CYCLES:
                    value = VBLANK_FLAG
                hit = self.sprite0_at()
                if hit is not None and hit <= now and self.now < self.next_vblank:
                    value |= SPRITE0_FLAG
                self.vblank_unread = False
                self.w = 0
                return value
            if address == PPUDATA:
                value = self.read_buffer
                self.read_buffer = self.vram[self._mirror(self.v)]
                self._step_v()
                return value
            return 0
        if address == JOY1:
            return 0x40 | self._read_pad(0)
        if address == JOY2:
            if self.joy2_level is not None:
                # Bit 0 is D0 inverted; the rest is the $40 the bus held.
                return 0x40 | (self.joy2_level(self.now + 3) ^ 1)
            return 0x40 | self._read_pad(1)
        if self.mapper == MAPPER_MMC5 and address >= MMC5_START:
            if address >= EXRAM_START:
                return self.exram[address - EXRAM_START]
            if address == 0x5204:
                value = 0x80 if self.irq_pending else 0
                self.irq_pending = False
                return value
            if address == 0x5205:
                return self.multiplier[0] * self.multiplier[1] & 0xFF
            if address == 0x5206:
                return self.multiplier[0] * self.multiplier[1] >> 8
        return 0

    def write_io(self, address, value):
        if address < 0x4000:
            address &= 0x2007
            if address == PPUCTRL:
                self.ctrl = value
                self.t = (self.t & ~0x0C00) | (value & 3) << 10
            elif address == PPUMASK:
                if value & PPUMASK_SHOW and not self.mask & PPUMASK_SHOW:
                    self.frame.turned_on = self.now - self.frame.start
                self.mask = value
            elif address == PPUSCROLL:
                self.w ^= 1
            elif address == PPUADDR:
                if self.w == 0:
                    self.t = (self.t & 0x00FF) | (value & 0x3F) << 8
                else:
                    self.t = (self.t & 0x7F00) | value
                    self.v = self.t
                self.w ^= 1
            elif address == PPUDATA:
                if self.drawing():
                    self.frame.late_writes += 1
                self.vram[self._mirror(self.v)] = value
                self._step_v()
        elif address == OAMDMA:
            page = value << 8
            for offset in range(256):
                self.oam[offset] = self.bus[page | offset]
            self.mpu.processorCycles += DMA_CYCLES
            self.frame.dma_end = self.now - self.frame.start
        elif address == JOY1:
            if self.on_joy1 is not None:
                self.on_joy1(self.now + 3, value & 1)
            # While OUT0 is high the controllers keep loading their buttons,
            # so what they shift out is what was held when OUT0 fell.
            if self._strobe or value & 1:
                self._pad_shift = list(self.pads)
            self._strobe = value & 1
        elif self.mapper == MAPPER_MMC5 and address >= MMC5_START:
            self.write_mmc5(address, value)

    def write_mmc5(self, address, value):
        if address >= EXRAM_START:
            self.exram[address - EXRAM_START] = value
            return
        self.mmc5[address] = value
        if address == 0x5100:
            self.prg_mode = value & 3
        elif 0x5114 <= address <= 0x5117:
            self.prg_registers[address - 0x5114] = value
        elif address == 0x5105:
            self.pages = [value >> (2 * quarter) & 3 for quarter in range(4)]
            assert all(page < 2 for page in self.pages), "ExRAM or fill as a nametable"
            return
        elif address in (0x5102, 0x5103):
            self.bus.prg_ram_writable = (self.mmc5.get(0x5102) == 2
                                         and self.mmc5.get(0x5103) == 1)
            return
        elif address in (0x5205, 0x5206):
            self.multiplier[address - 0x5205] = value
            return
        else:
            return
        self.bus.map_mmc5(self.prg_mode, self.prg_registers)

    @property
    def tick(self):
        """Whether the NMI under way, or the last, is a tick: on the netplay
        ROM as it says (net/ticks.inc, net_tick in the PRG RAM); on the
        original, if its vblank found the game waiting for it."""
        if self.mapper == MAPPER_MMC5:
            return bool(self.bus.prg_ram[NET_TICK] & 0x80)
        return not self.frame.lag

    @property
    def nametable(self):
        """The page of the console's two that the first nametable is."""
        return self.pages[0]

    def drawing(self):
        """Whether the PPU is drawing the picture now: on, and past the
        vblank and the line before the picture."""
        return bool(self.mask & PPUMASK_SHOW) and \
            self.now >= self.frame.start + VBLANK_CYCLES + LINE_CYCLES

    def write_mapper(self, address, value):
        if self.mapper == MAPPER_MMC5:
            return
        self.bus.map_32k(value & 7)
        self.pages = [value >> 4 & 1] * 4

    @property
    def bank(self):
        """The 32 KB bank whose stub is at $FF80."""
        return self.bus.bank_at(0xFF80)

    def _step_v(self):
        self.v = (self.v + (32 if self.ctrl & PPUCTRL_DOWN else 1)) & 0x7FFF

    def _mirror(self, address):
        """A PPU address as this console keeps it: the palettes' mirrors
        folded, and the four nametables all AxROM's one screen."""
        address &= 0x3FFF
        if address >= 0x3F00:
            address = 0x3F00 | (address & 0x1F)
            if address & 0x13 == 0x10:
                address &= ~0x10
            return address
        if address >= 0x2000:
            return 0x2000 | self.pages[address >> 10 & 3] << 10 | (address & 0x3FF)
        return address

    def _read_pad(self, port):
        if self._strobe:
            return self.pads[port] >> 7
        bit = self._pad_shift[port] >> 7
        self._pad_shift[port] = (self._pad_shift[port] << 1 | 1) & 0xFF
        return bit

    # --- what the tests look at --------------------------------------------------

    def byte(self, name, offset=0):
        return self.bus[self.labels[name] + offset]

    def tiles(self, address, length, nametable=None):
        """Bytes of a nametable: AxROM's screen the game shows now, or the
        console's first or second."""
        if nametable is None:
            nametable = self.nametable
        start = 0x2000 | nametable << 10 | (address & 0x3FF)
        return bytes(self.vram[start:start + length])

    def count_calls(self, name, bank=None):
        """Count from now how often the program comes to a label: read it
        back with calls_of. Every bank has code at every address: name the
        bank, or the label is counted in all of them."""
        address = self.labels.get(name, name)
        self.calls[address] = 0
        if bank is None:
            self.call_banks.pop(address, None)
        else:
            self.call_banks[address] = bank

    def calls_of(self, name):
        return self.calls[self.labels.get(name, name)]

    def watch_writes(self):
        """Note from now which bytes of the RAM the program writes: read
        them back with written."""
        self.bus.written = bytearray(RAM_SIZE)

    def written(self):
        return [address for address, hit in enumerate(self.bus.written) if hit]

    def mark(self, name):
        """Note from now the frame and the cycle in it of each time the
        program comes to a label, or an address: read them back with
        marks_of."""
        self.marks[self.labels.get(name, name)] = []

    def marks_of(self, name):
        return self.marks[self.labels.get(name, name)]

    def state(self):
        """A digest of the RAM. Left out, to be narrowed to what the game's
        logic keeps as it is learned: the stack's page (its dead bytes
        depend on where an NMI landed)."""
        ram = self.ram
        return hashlib.sha1(bytes(ram[:0x100]) + bytes(ram[0x200:])).hexdigest()

    # --- running -----------------------------------------------------------------

    def run(self, frames=1, pads=None):
        """Run until this many more vblanks have passed. `pads` sets the
        buttons held on the two controllers from now on."""
        if pads is not None:
            self.pads = list(pads)
        target = len(self.frames) + frames
        while len(self.frames) < target:
            self._advance(float("inf"), target)

    def run_until(self, cycle, pads=None):
        """Run to a cycle of this console's clock, or an instruction past."""
        if pads is not None:
            self.pads = list(pads)
        self._advance(cycle, float("inf"))

    def is_idle(self, pc):
        """Whether the instruction at pc begins a wait for the NMI, and the
        byte it waits on says to go on waiting."""
        key = (self.bank, pc)
        idle = self._idle.get(key)
        if idle is None:
            code = self.bus.code(pc, 7)
            idle = self._idle[key] = idle_loop(code) and code
        if not idle:
            return False
        if idle[0] == LDA_ABS:
            value, after = self.ram[idle[1] | idle[2] << 8], idle[3:]
        else:
            value, after = self.ram[idle[1]], idle[2:]
        if after[0] == CMP_IMM:
            return value != after[1]
        return (value == 0) == (after[0] == BEQ)

    def _advance(self, limit, frames):
        mpu = self.mpu
        bus = self.bus
        mmc5 = self.mapper == MAPPER_MMC5
        while mpu.processorCycles < limit and len(self.frames) < frames:
            if mpu.processorCycles >= self.next_vblank:
                self._vblank()
                continue
            if mmc5:
                if self.line < 240 and mpu.processorCycles >= self._line_at(self._next_line()):
                    self._begin_line()
                    continue
                if (self.irq_pending and self.mmc5.get(0x5204, 0) & 0x80
                        and not mpu.p & mpu.INTERRUPT):
                    self.irq_depth += 1
                    self.irqs += 1
                    mpu.irq()
                    continue
            if self.host is not None and mpu.processorCycles >= self._host_at:
                self._host_at = mpu.processorCycles + self.host_every
                self.host()
            pc = mpu.pc
            if pc in self.calls and (pc not in self.call_banks
                                     or self.bank == self.call_banks[pc]):
                self.calls[pc] += 1
            if pc in self.marks:
                self.marks[pc].append((len(self.frames), mpu.processorCycles - self.frame.start))
            if pc in self.hooks and self.hooks[pc][0] in (None, self.bank):
                self.hooks[pc][1](self)
            if PRG_RAM_START <= pc < PRG_START and self.irq_depth and bus[pc] == RTI:
                self.irq_depth -= 1         # net_irq runs from the PRG RAM
            elif pc >= PRG_START:
                if pc == RESET_STUB:
                    # The stub's reset, which the netplay's code jumps to from
                    # an NMI to start again (net_start_session, net_drop): no
                    # NMI is under way after it, though none returned.
                    self.nmi_depth = 0
                opcode = bus[pc]
                if opcode == RTI:
                    if self.irq_depth:
                        self.irq_depth -= 1
                    elif self.nmi_depth:
                        self.nmi_depth -= 1
                        if not self.nmi_depth:
                            self.frame.nmi_cycles = mpu.processorCycles + 6 - self._nmi_at
                elif opcode in (LDA_ABS, LDA_ZP) and not self.nmi_depth and \
                        self.ctrl & PPUCTRL_NMI and self.is_idle(pc):
                    self._wait(limit)
                    continue
                elif opcode == HUNT[0]:
                    if self._skip_hunt(pc, limit):
                        continue
            mpu.step()

    def waiting(self):
        """The game is waiting for the NMI: in one of its idle loops, or its
        other waits (WAITS), with the NMI on. Not in its delays, which wait
        for a time counted in the main code's own cycles."""
        pc = self.mpu.pc
        return bool(not self.nmi_depth and self.ctrl & PPUCTRL_NMI and pc >= PRG_START
                    and ((self.bank, pc) in WAITS or self.is_idle(pc)))

    def _wait(self, limit):
        """Pass the time to the next vblank, or to the host's next turn."""
        mpu = self.mpu
        until = min(int(self.next_vblank) + 1, limit)
        if self.host is not None:
            until = min(until, self._host_at)
        if self.mapper == MAPPER_MMC5 and self.line < 240:
            until = min(until, math.ceil(self._line_at(self._next_line())))
        # Up to a whole cycle: a limit between two (run_until's, on a clock
        # that runs fast or slow) is passed, not fallen short of.
        until = math.ceil(until) if until != float("inf") else until
        if until > mpu.processorCycles:
            self.frame.busy -= until - mpu.processorCycles
            mpu.processorCycles = until

    def _skip_hunt(self, pc, limit):
        """Pass over whole looks of the receiver's hunt while the line rests
        at mark, so its phase against the next start bit is kept. True if
        it did."""
        if self.joy2_quiet_until is None:
            return False
        code = self.bus.code(pc, 5 * HUNT_LOOKS + 2)
        if (any(code[5 * look:5 * look + 4] != HUNT for look in range(HUNT_LOOKS))
                or tuple(code[5 * HUNT_LOOKS:]) != HUNT_REST):
            return False
        mpu = self.mpu
        quiet = self.joy2_quiet_until(mpu.processorCycles)
        if quiet is None:
            return False
        until = min(quiet, limit)
        if self.host is not None:
            until = min(until, self._host_at)
        looks = int((until - mpu.processorCycles) // HUNT_CYCLES) - 2
        looks = min(looks, (mpu.x or 256) - 2)
        if looks <= 0:
            return False
        mpu.processorCycles += looks * HUNT_CYCLES
        mpu.x = (mpu.x - looks) & 0xFF
        return True

    def _line_at(self, line):
        """The cycle a line of the picture begins at, in this frame."""
        return self.frame.start + VBLANK_CYCLES + LINE_CYCLES * (line + 1)

    def _next_line(self):
        """The next line anything is noted at: the first 8, and the
        scanline IRQ's."""
        if self.line < 8:
            return self.line
        target = self.mmc5.get(0x5203, 0)
        return target if self.line <= target < 240 else 240

    def _begin_line(self):
        """A line of the picture begins: the nametable it shows noted for
        the first 8, and the MMC5's IRQ at its line, if the picture is on.
        The lines between those that matter are passed over."""
        line = self._next_line()
        if line >= 240:
            self.line = 240
            return
        on = self.mask & PPUMASK_SHOW
        if line == 0:
            # A picture turned on later in the frame has no scroll of its
            # own: the PPU takes it as the picture begins (MMC5 games only
            # are watched, here).
            self.frame.scrolled = bool(on)
        if line < 8 and on:
            self.frame.top_pages.add(self.pages[0])
        if on and line == self.mmc5.get(0x5203, 0) and line:
            self.irq_pending = True
        self.line = line + 1

    def _vblank(self):
        mpu = self.mpu
        if self.on_vblank is not None:
            self.on_vblank(self)
        frame = self.frame
        frame.busy += mpu.processorCycles - frame.start
        frame.pads = tuple(self.pads)
        self.frames.append(frame)
        self.frame = Frame(self.next_vblank)
        self.line = 0
        # The cycles past the vblank that the last instruction ran on belong
        # to the new frame, and are counted when it ends.
        self.next_vblank += self.frame_cycles
        self.vblank_unread = True
        nmi = self.ctrl & PPUCTRL_NMI
        self.frame.lag = bool(self.nmi_depth) or not (nmi and self.waiting())
        if nmi:
            if not self.nmi_depth:
                self._nmi_at = mpu.processorCycles
            self.nmi_depth += 1
            mpu.nmi()
            if self.nmi_extra is not None:
                mpu.processorCycles += self.nmi_extra(len(self.frames))
