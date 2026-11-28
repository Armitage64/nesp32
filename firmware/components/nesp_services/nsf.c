/* NSF: a game's music as the game has it, its own sound driver, run on a
 * 6502 of the nesp32's and made into the .jbs stream JUKE plays.
 *
 * An NSF is the 6502 code and data of a game's music, for $8000-$FFFF,
 * with two addresses: INIT, which sets a song up, and PLAY, which a
 * console's player of NSFs calls at every frame. The console cannot be
 * that player: $8000-$FFFF is the jukebox's own ROM. So the nesp32 is. What
 * the driver writes to $4000-$4017 in a frame is what a rip of the game
 * holds for that frame, and from there it is the converter's second half
 * (vgm.c), as for a rip. apps/jukebox/tools/nsf.py and nsf2jbs.py are the
 * same in Python, on py65, and the tests hold the two to the same bytes
 * (tests/test_nsf.py).
 *
 * The 6502 is an NES's: no decimal mode, whatever the D flag says. It runs
 * the 151 instructions of the 6502's documentation and the undocumented
 * ones that do nothing; any other ends the call, and the song cannot be
 * played. Its memory is an NSF player's: 2 KB of RAM at $0000 (and its
 * mirrors to $1FFF), 8 KB at $6000-$7FFF, and the file at $8000-$FFFF, as
 * it is or in 4 KB banks chosen at $5FF8-$5FFF. Everything else reads as 0
 * and takes writes for nothing, but $4000-$4017, whose writes are kept.
 *
 * A call is a JSR from nowhere: the return address on the stack is $FFFF,
 * so the RTS that ends it comes to $0000, and the call is over there.
 */
#include <string.h>

#include "nesp_services.h"

#define HEADER 0x80
#define BANKS 0x5FF8
#define RETURN 0x0000               /* where the call's RTS comes to */
#define SPEED_NEAR (NESP_NSF_FRAME_US / 100u)  /* a rate this near a frame's is one a frame */

enum { C = 0x01, Z = 0x02, I = 0x04, D = 0x08, B = 0x10, U = 0x20, V = 0x40, N = 0x80 };

/* Each instruction's cycles, with no page crossed and no branch taken; 0
 * for those this 6502 does not run. */
static const uint8_t cycles[256] = {
    7, 6, 0, 0, 3, 3, 5, 0, 3, 2, 2, 0, 4, 4, 6, 0,
    2, 5, 0, 0, 4, 4, 6, 0, 2, 4, 2, 0, 4, 4, 7, 0,
    6, 6, 0, 0, 3, 3, 5, 0, 4, 2, 2, 0, 4, 4, 6, 0,
    2, 5, 0, 0, 4, 4, 6, 0, 2, 4, 2, 0, 4, 4, 7, 0,
    6, 6, 0, 0, 3, 3, 5, 0, 3, 2, 2, 0, 3, 4, 6, 0,
    2, 5, 0, 0, 4, 4, 6, 0, 2, 4, 2, 0, 4, 4, 7, 0,
    6, 6, 0, 0, 3, 3, 5, 0, 4, 2, 2, 0, 5, 4, 6, 0,
    2, 5, 0, 0, 4, 4, 6, 0, 2, 4, 2, 0, 4, 4, 7, 0,
    2, 6, 2, 0, 3, 3, 3, 0, 2, 2, 2, 0, 4, 4, 4, 0,
    2, 6, 0, 0, 4, 4, 4, 0, 2, 5, 2, 0, 0, 5, 0, 0,
    2, 6, 2, 0, 3, 3, 3, 0, 2, 2, 2, 0, 4, 4, 4, 0,
    2, 5, 0, 0, 4, 4, 4, 0, 2, 4, 2, 0, 4, 4, 4, 0,
    2, 6, 2, 0, 3, 3, 5, 0, 2, 2, 2, 0, 4, 4, 6, 0,
    2, 5, 0, 0, 4, 4, 6, 0, 2, 4, 2, 0, 4, 4, 7, 0,
    2, 6, 2, 0, 3, 3, 5, 0, 2, 2, 2, 0, 4, 4, 6, 0,
    2, 5, 0, 0, 4, 4, 6, 0, 2, 4, 2, 0, 4, 4, 7, 0,
};

/* The addressing modes. */
enum { IMM, ZP, ZPX, ZPY, ABS, ABX, ABY, IZX, IZY };

/* --- memory -------------------------------------------------------------------- */

static uint8_t rom(const nesp_nsf_t *nsf, uint16_t addr)
{
    uint32_t at;
    if (nsf->banked) {
        /* The file's first bank begins at the load address's place in a
         * bank: what is before it there is not in the file. */
        at = (uint32_t)nsf->banks[(addr - 0x8000u) >> 12] * 0x1000u + (addr & 0xFFFu);
        if (at < (nsf->load & 0xFFFu)) {
            return 0;
        }
        at -= nsf->load & 0xFFFu;
    } else {
        if (addr < nsf->load) {
            return 0;
        }
        at = (uint32_t)(addr - nsf->load);
    }
    return at < nsf->data_len ? nsf->data[at] : 0;
}

static uint8_t peek(const nesp_nsf_t *nsf, uint16_t addr)
{
    if (addr < 0x2000) {
        return nsf->ram[addr & 0x7FF];
    }
    if (addr >= 0x8000) {
        return rom(nsf, addr);
    }
    if (addr >= 0x6000) {
        return nsf->wram[addr - 0x6000];
    }
    return 0;
}

static void poke(nesp_nsf_t *nsf, uint16_t addr, uint8_t value)
{
    if (addr < 0x2000) {
        nsf->ram[addr & 0x7FF] = value;
    } else if (addr >= 0x6000 && addr < 0x8000) {
        nsf->wram[addr - 0x6000] = value;
    } else if (addr >= 0x4000 && addr < 0x4000 + NESP_JBS_REGISTERS) {
        if (nsf->count == NESP_NSF_WRITES) {
            nsf->why = NESP_NSF_MANY;
            return;
        }
        nsf->writes[nsf->count][0] = (uint8_t)(addr - 0x4000);
        nsf->writes[nsf->count][1] = value;
        nsf->count++;
    } else if (addr >= BANKS && addr < BANKS + 8) {
        nsf->banks[addr - BANKS] = value;
    }
}

static uint16_t word(const nesp_nsf_t *nsf, uint16_t addr)
{
    return (uint16_t)(peek(nsf, addr) | peek(nsf, (uint16_t)(addr + 1)) << 8);
}

/* A pointer in the zero page, whose high byte wraps round within it. */
static uint16_t zp_word(const nesp_nsf_t *nsf, uint8_t addr)
{
    return (uint16_t)(nsf->ram[addr] | nsf->ram[(uint8_t)(addr + 1)] << 8);
}

static void push(nesp_nsf_t *nsf, uint8_t value)
{
    nsf->ram[0x100 | nsf->s] = value;
    nsf->s--;
}

static uint8_t pull(nesp_nsf_t *nsf)
{
    nsf->s++;
    return nsf->ram[0x100 | nsf->s];
}

/* --- the 6502 ------------------------------------------------------------------ */

static uint8_t fetch(nesp_nsf_t *nsf)
{
    uint8_t byte = peek(nsf, nsf->pc);
    nsf->pc++;
    return byte;
}

static uint16_t fetch_word(nesp_nsf_t *nsf)
{
    uint16_t value = word(nsf, nsf->pc);
    nsf->pc = (uint16_t)(nsf->pc + 2);
    return value;
}

/* An operand's address. A read that crosses a page takes a cycle more; a
 * write or a read-modify-write takes it always, and its table has it. */
static uint16_t address(nesp_nsf_t *nsf, uint8_t mode, bool writes)
{
    uint16_t base;
    uint16_t addr;
    switch (mode) {
    case IMM:
        addr = nsf->pc;
        nsf->pc++;
        return addr;
    case ZP:
        return fetch(nsf);
    case ZPX:
        return (uint8_t)(fetch(nsf) + nsf->x);
    case ZPY:
        return (uint8_t)(fetch(nsf) + nsf->y);
    case ABS:
        return fetch_word(nsf);
    case ABX:
        base = fetch_word(nsf);
        addr = (uint16_t)(base + nsf->x);
        break;
    case ABY:
        base = fetch_word(nsf);
        addr = (uint16_t)(base + nsf->y);
        break;
    case IZX:
        return zp_word(nsf, (uint8_t)(fetch(nsf) + nsf->x));
    default:                        /* IZY */
        base = zp_word(nsf, fetch(nsf));
        addr = (uint16_t)(base + nsf->y);
        break;
    }
    if (!writes && (addr ^ base) >> 8) {
        nsf->cycles++;
    }
    return addr;
}

static void flags(nesp_nsf_t *nsf, uint8_t value)
{
    nsf->p = (uint8_t)((nsf->p & ~(N | Z)) | (value & N) | (value == 0 ? Z : 0));
}

static void add(nesp_nsf_t *nsf, uint8_t value)
{
    unsigned a = nsf->a;
    unsigned sum = a + value + (nsf->p & C);
    bool overflow = (~(a ^ value) & (a ^ sum) & 0x80u) != 0;
    nsf->p = (uint8_t)((nsf->p & ~(C | V)) | (sum > 0xFF ? C : 0) | (overflow ? V : 0));
    nsf->a = (uint8_t)sum;
    flags(nsf, nsf->a);
}

static void compare(nesp_nsf_t *nsf, uint8_t reg, uint8_t value)
{
    nsf->p = (uint8_t)((nsf->p & ~C) | (reg >= value ? C : 0));
    flags(nsf, (uint8_t)(reg - value));
}

static void branch(nesp_nsf_t *nsf, bool taken)
{
    int8_t offset = (int8_t)fetch(nsf);
    if (taken) {
        uint16_t to = (uint16_t)(nsf->pc + offset);
        nsf->cycles += (to ^ nsf->pc) >> 8 ? 2u : 1u;
        nsf->pc = to;
    }
}

/* A shift, a rotation, or one more or less, of a value. */
static uint8_t modify(nesp_nsf_t *nsf, uint8_t op, uint8_t value)
{
    uint8_t carry = nsf->p & C;
    uint8_t made;
    switch (op >> 5) {
    case 0:                         /* ASL */
        nsf->p = (uint8_t)((nsf->p & ~C) | value >> 7);
        made = (uint8_t)(value << 1);
        break;
    case 1:                         /* ROL */
        nsf->p = (uint8_t)((nsf->p & ~C) | value >> 7);
        made = (uint8_t)(value << 1 | carry);
        break;
    case 2:                         /* LSR */
        nsf->p = (uint8_t)((nsf->p & ~C) | (value & C));
        made = value >> 1;
        break;
    case 3:                         /* ROR */
        nsf->p = (uint8_t)((nsf->p & ~C) | (value & C));
        made = (uint8_t)(value >> 1 | carry << 7);
        break;
    case 6:                         /* DEC */
        made = (uint8_t)(value - 1);
        break;
    default:                        /* INC */
        made = (uint8_t)(value + 1);
        break;
    }
    flags(nsf, made);
    return made;
}

/* The modes of the ALU's instructions ($x1, $x5, $x9, $xD and the rest),
 * by bits 2-4 of the opcode. */
static const uint8_t alu_modes[8] = {IZX, ZP, IMM, ABS, IZY, ZPX, ABY, ABX};
/* And of the shifts, INC and DEC, likewise; the accumulator's are apart. */
static const uint8_t modify_modes[8] = {0, ZP, 0, ABS, 0, ZPX, 0, ABX};

/* One instruction. False: one this 6502 does not run. */
static bool step(nesp_nsf_t *nsf)
{
    uint8_t op = fetch(nsf);
    if (cycles[op] == 0) {
        return false;
    }
    nsf->cycles += cycles[op];
    uint8_t value;
    uint16_t addr;

    if ((op & 3) == 1) {
        if (op == 0x89) {           /* "STA #": nothing, as a NOP of two bytes */
            nsf->pc++;
            return true;
        }
        uint8_t mode = alu_modes[(op >> 2) & 7];
        if ((op >> 5) == 4) {       /* STA */
            poke(nsf, address(nsf, mode, true), nsf->a);
            return true;
        }
        value = peek(nsf, address(nsf, mode, false));
        switch (op >> 5) {
        case 0: nsf->a |= value; flags(nsf, nsf->a); break;
        case 1: nsf->a &= value; flags(nsf, nsf->a); break;
        case 2: nsf->a ^= value; flags(nsf, nsf->a); break;
        case 3: add(nsf, value); break;
        case 5: nsf->a = value; flags(nsf, nsf->a); break;
        case 6: compare(nsf, nsf->a, value); break;
        default: add(nsf, (uint8_t)~value); break;     /* SBC */
        }
        return true;
    }

    switch (op) {
    /* The shifts, INC and DEC. */
    case 0x0A: case 0x2A: case 0x4A: case 0x6A:
        nsf->a = modify(nsf, op, nsf->a);
        return true;
    case 0x06: case 0x16: case 0x0E: case 0x1E: case 0x26: case 0x36: case 0x2E: case 0x3E:
    case 0x46: case 0x56: case 0x4E: case 0x5E: case 0x66: case 0x76: case 0x6E: case 0x7E:
    case 0xC6: case 0xD6: case 0xCE: case 0xDE: case 0xE6: case 0xF6: case 0xEE: case 0xFE:
        addr = address(nsf, modify_modes[(op >> 2) & 7], true);
        poke(nsf, addr, modify(nsf, op, peek(nsf, addr)));
        return true;

    /* X and Y. */
    case 0xA2: nsf->x = peek(nsf, address(nsf, IMM, false)); flags(nsf, nsf->x); return true;
    case 0xA6: nsf->x = peek(nsf, address(nsf, ZP, false)); flags(nsf, nsf->x); return true;
    case 0xB6: nsf->x = peek(nsf, address(nsf, ZPY, false)); flags(nsf, nsf->x); return true;
    case 0xAE: nsf->x = peek(nsf, address(nsf, ABS, false)); flags(nsf, nsf->x); return true;
    case 0xBE: nsf->x = peek(nsf, address(nsf, ABY, false)); flags(nsf, nsf->x); return true;
    case 0xA0: nsf->y = peek(nsf, address(nsf, IMM, false)); flags(nsf, nsf->y); return true;
    case 0xA4: nsf->y = peek(nsf, address(nsf, ZP, false)); flags(nsf, nsf->y); return true;
    case 0xB4: nsf->y = peek(nsf, address(nsf, ZPX, false)); flags(nsf, nsf->y); return true;
    case 0xAC: nsf->y = peek(nsf, address(nsf, ABS, false)); flags(nsf, nsf->y); return true;
    case 0xBC: nsf->y = peek(nsf, address(nsf, ABX, false)); flags(nsf, nsf->y); return true;
    case 0x86: poke(nsf, address(nsf, ZP, true), nsf->x); return true;
    case 0x96: poke(nsf, address(nsf, ZPY, true), nsf->x); return true;
    case 0x8E: poke(nsf, address(nsf, ABS, true), nsf->x); return true;
    case 0x84: poke(nsf, address(nsf, ZP, true), nsf->y); return true;
    case 0x94: poke(nsf, address(nsf, ZPX, true), nsf->y); return true;
    case 0x8C: poke(nsf, address(nsf, ABS, true), nsf->y); return true;
    case 0xE0: compare(nsf, nsf->x, peek(nsf, address(nsf, IMM, false))); return true;
    case 0xE4: compare(nsf, nsf->x, peek(nsf, address(nsf, ZP, false))); return true;
    case 0xEC: compare(nsf, nsf->x, peek(nsf, address(nsf, ABS, false))); return true;
    case 0xC0: compare(nsf, nsf->y, peek(nsf, address(nsf, IMM, false))); return true;
    case 0xC4: compare(nsf, nsf->y, peek(nsf, address(nsf, ZP, false))); return true;
    case 0xCC: compare(nsf, nsf->y, peek(nsf, address(nsf, ABS, false))); return true;
    case 0x24: case 0x2C:
        value = peek(nsf, address(nsf, op == 0x24 ? ZP : ABS, false));
        nsf->p = (uint8_t)((nsf->p & ~(N | V | Z)) | (value & (N | V))
                           | ((value & nsf->a) == 0 ? Z : 0));
        return true;

    /* Branches. */
    case 0x10: branch(nsf, !(nsf->p & N)); return true;
    case 0x30: branch(nsf, nsf->p & N); return true;
    case 0x50: branch(nsf, !(nsf->p & V)); return true;
    case 0x70: branch(nsf, nsf->p & V); return true;
    case 0x90: branch(nsf, !(nsf->p & C)); return true;
    case 0xB0: branch(nsf, nsf->p & C); return true;
    case 0xD0: branch(nsf, !(nsf->p & Z)); return true;
    case 0xF0: branch(nsf, nsf->p & Z); return true;

    /* Jumps, and the stack. */
    case 0x4C:
        nsf->pc = fetch_word(nsf);
        return true;
    case 0x6C:                      /* the pointer's high byte from the same page */
        addr = fetch_word(nsf);
        nsf->pc = (uint16_t)(peek(nsf, addr)
                             | peek(nsf, (uint16_t)((addr & 0xFF00) | ((addr + 1) & 0xFF))) << 8);
        return true;
    case 0x20:
        addr = fetch_word(nsf);
        nsf->pc--;
        push(nsf, (uint8_t)(nsf->pc >> 8));
        push(nsf, (uint8_t)nsf->pc);
        nsf->pc = addr;
        return true;
    case 0x60:
        nsf->pc = pull(nsf);
        nsf->pc = (uint16_t)(nsf->pc | pull(nsf) << 8);
        nsf->pc++;
        return true;
    case 0x40:
        nsf->p = pull(nsf) | U;
        nsf->pc = pull(nsf);
        nsf->pc = (uint16_t)(nsf->pc | pull(nsf) << 8);
        return true;
    case 0x00:
        nsf->pc++;
        push(nsf, (uint8_t)(nsf->pc >> 8));
        push(nsf, (uint8_t)nsf->pc);
        push(nsf, nsf->p | B | U);
        nsf->p |= I;
        nsf->pc = word(nsf, 0xFFFE);
        return true;
    case 0x48: push(nsf, nsf->a); return true;
    case 0x08: push(nsf, nsf->p | B | U); return true;
    case 0x68: nsf->a = pull(nsf); flags(nsf, nsf->a); return true;
    case 0x28: nsf->p = pull(nsf) | U; return true;

    /* The rest of one byte. */
    case 0x18: nsf->p &= (uint8_t)~C; return true;
    case 0x38: nsf->p |= C; return true;
    case 0x58: nsf->p &= (uint8_t)~I; return true;
    case 0x78: nsf->p |= I; return true;
    case 0xB8: nsf->p &= (uint8_t)~V; return true;
    case 0xD8: nsf->p &= (uint8_t)~D; return true;
    case 0xF8: nsf->p |= D; return true;
    case 0xAA: nsf->x = nsf->a; flags(nsf, nsf->x); return true;
    case 0x8A: nsf->a = nsf->x; flags(nsf, nsf->a); return true;
    case 0xA8: nsf->y = nsf->a; flags(nsf, nsf->y); return true;
    case 0x98: nsf->a = nsf->y; flags(nsf, nsf->a); return true;
    case 0xBA: nsf->x = nsf->s; flags(nsf, nsf->x); return true;
    case 0x9A: nsf->s = nsf->x; return true;
    case 0xE8: nsf->x++; flags(nsf, nsf->x); return true;
    case 0xCA: nsf->x--; flags(nsf, nsf->x); return true;
    case 0xC8: nsf->y++; flags(nsf, nsf->y); return true;
    case 0x88: nsf->y--; flags(nsf, nsf->y); return true;

    /* The NOPs, the documented one and those that are not: an operand's
     * bytes passed over, and read, as a 6502 reads them. */
    case 0xEA: case 0x1A: case 0x3A: case 0x5A: case 0x7A: case 0xDA: case 0xFA:
        return true;
    case 0x80: case 0x82: case 0xC2: case 0xE2:
        address(nsf, IMM, false);
        return true;
    case 0x04: case 0x44: case 0x64:
        address(nsf, ZP, false);
        return true;
    case 0x14: case 0x34: case 0x54: case 0x74: case 0xD4: case 0xF4:
        address(nsf, ZPX, false);
        return true;
    case 0x0C:
        address(nsf, ABS, false);
        return true;
    default:                        /* $1C, $3C, $5C, $7C, $DC and $FC */
        address(nsf, ABX, false);
        return true;
    }
}

/* A subroutine of the driver's, run until it returns. */
static bool call(nesp_nsf_t *nsf, uint16_t routine, uint32_t steps)
{
    nsf->count = 0;
    nsf->why = NESP_NSF_OK;
    nsf->s = 0xFF;
    push(nsf, (uint8_t)((RETURN - 1) >> 8));
    push(nsf, (uint8_t)(RETURN - 1));
    nsf->pc = routine;
    for (uint32_t step_count = 0; nsf->pc != RETURN; step_count++) {
        if (step_count == steps) {
            nsf->why = NESP_NSF_SLOW;
            return false;
        }
        if (!step(nsf)) {
            nsf->why = NESP_NSF_OPCODE;
            return false;
        }
        if (nsf->why != NESP_NSF_OK) {
            return false;
        }
    }
    return true;
}

/* --- the file ------------------------------------------------------------------ */

bool nesp_nsf_open(nesp_nsf_t *nsf, const uint8_t *file, size_t len)
{
    memset(nsf, 0, sizeof(*nsf));
    if (len <= HEADER || memcmp(file, "NESM\x1A", 5) != 0 || file[6] == 0) {
        nsf->why = NESP_NSF_NOT_NSF;
        return false;
    }
    nsf->data = file + HEADER;
    nsf->data_len = (uint32_t)(len - HEADER);
    /* An NSF2 may say how much of it is the program, and have more after. */
    uint32_t program = (uint32_t)file[0x7D] | (uint32_t)file[0x7E] << 8 | (uint32_t)file[0x7F] << 16;
    if (file[5] >= 2 && program != 0 && program < nsf->data_len) {
        nsf->data_len = program;
    }
    nsf->songs = file[6];
    nsf->first = file[7] >= 1 && file[7] <= file[6] ? (uint8_t)(file[7] - 1) : 0;
    nsf->load = (uint16_t)(file[8] | file[9] << 8);
    nsf->init = (uint16_t)(file[10] | file[11] << 8);
    nsf->play = (uint16_t)(file[12] | file[13] << 8);
    for (size_t at = 0; at < 32 && file[0x0E + at] != 0; at++) {
        nsf->name[at] = (char)file[0x0E + at];
    }
    nsf->speed = (uint32_t)(file[0x6E] | file[0x6F] << 8);
    memcpy(nsf->initial_banks, file + 0x70, 8);
    for (size_t at = 0; at < 8; at++) {
        nsf->banked |= nsf->initial_banks[at] != 0;
    }
    nsf->chips = file[0x7B];
    if (nsf->chips != 0) {
        nsf->why = NESP_NSF_CHIPS;
        return false;
    }
    if (nsf->load < 0x8000) {
        nsf->why = NESP_NSF_LOAD;
        return false;
    }
    return true;
}

bool nesp_nsf_start(nesp_nsf_t *nsf, uint8_t song)
{
    if (song >= nsf->songs) {
        nsf->why = NESP_NSF_SONG;
        return false;
    }
    memset(nsf->ram, 0, sizeof(nsf->ram));
    memset(nsf->wram, 0, sizeof(nsf->wram));
    memcpy(nsf->banks, nsf->initial_banks, 8);
    nsf->a = song;
    nsf->x = 0;                     /* an NTSC console */
    nsf->y = 0;
    nsf->p = I | U;
    return call(nsf, nsf->init, NESP_NSF_INIT_STEPS);
}

bool nesp_nsf_play(nesp_nsf_t *nsf)
{
    return call(nsf, nsf->play, NESP_NSF_PLAY_STEPS);
}

uint32_t nesp_nsf_frame_of_play(const nesp_nsf_t *nsf, uint32_t n)
{
    uint32_t speed = nsf->speed;
    uint32_t apart = speed > NESP_NSF_FRAME_US ? speed - NESP_NSF_FRAME_US
                                               : NESP_NSF_FRAME_US - speed;
    if (speed == 0 || apart <= SPEED_NEAR) {
        return n;
    }
    return (uint32_t)(((uint64_t)n * speed + NESP_NSF_FRAME_US / 2) / NESP_NSF_FRAME_US);
}

/* --- the track ----------------------------------------------------------------- */

/* A call's writes, onto the frame's. */
static bool gather(nesp_nsf_t *nsf)
{
    if (nsf->frame_count + nsf->count > NESP_VGM_FRAME_WRITES) {
        nsf->why = NESP_NSF_MANY;
        return false;
    }
    memcpy(nsf->frame[nsf->frame_count], nsf->writes, nsf->count * sizeof(nsf->writes[0]));
    nsf->frame_count = (uint16_t)(nsf->frame_count + nsf->count);
    return true;
}

bool nesp_nsf_begin(nesp_nsf_t *nsf, uint8_t song)
{
    nsf->frame_count = 0;
    if (!nesp_nsf_start(nsf, song) || !gather(nsf)) {
        return false;
    }
    nsf->plays = 1;
    nsf->next_play = nesp_nsf_frame_of_play(nsf, 1);
    nsf->frame_index = 0;
    return true;
}

bool nesp_nsf_frame(nesp_nsf_t *nsf)
{
    if (nsf->frame_index != 0) {
        nsf->frame_count = 0;       /* the first frame keeps INIT's */
    }
    while (nsf->next_play == nsf->frame_index) {
        if (!nesp_nsf_play(nsf) || !gather(nsf)) {
            return false;
        }
        nsf->plays++;
        nsf->next_play = nesp_nsf_frame_of_play(nsf, nsf->plays);
    }
    nsf->frame_index++;
    return true;
}

bool nesp_nsf_to_jbs(nesp_nsf_t *nsf, nesp_vgm_t *work, uint8_t song, uint32_t frames,
                     const char *title, uint8_t *out, size_t max, size_t *out_len)
{
    nesp_jbs_t jbs;
    if (!nesp_nsf_begin(nsf, song) || !nesp_jbs_begin(&jbs, work, title, out, max)) {
        return false;
    }
    for (uint32_t frame = 0; frame < frames; frame++) {
        if (!nesp_nsf_frame(nsf)
            || !nesp_jbs_frame(&jbs, (const uint8_t (*)[2])nsf->frame, nsf->frame_count)) {
            return false;
        }
    }
    return nesp_jbs_end(&jbs, out_len);
}
