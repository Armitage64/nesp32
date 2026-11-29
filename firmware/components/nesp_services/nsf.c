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
#include <stdint.h>
#include <stdio.h>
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

/* An NSFe is an NSF's header and program in chunks, with chunks of its
 * tracks' own: each a length of four bytes, a name of four, and its bytes,
 * up to one called NEND. A chunk whose name begins with a capital is one a
 * player must understand, and is refused if it does not. */
enum { INFO, DATA, BANK, RATE, TLBL, TIME, FADE, PLST, AUTH, CHUNKS };
static const char chunk_names[CHUNKS][4] = {
    {'I', 'N', 'F', 'O'}, {'D', 'A', 'T', 'A'}, {'B', 'A', 'N', 'K'}, {'R', 'A', 'T', 'E'},
    {'t', 'l', 'b', 'l'}, {'t', 'i', 'm', 'e'}, {'f', 'a', 'd', 'e'}, {'p', 'l', 's', 't'},
    {'a', 'u', 't', 'h'},
};
typedef struct {
    const uint8_t *data;
    uint32_t len;
    bool found;
} chunk_t;

static uint32_t le32(const uint8_t *at)
{
    return (uint32_t)at[0] | (uint32_t)at[1] << 8 | (uint32_t)at[2] << 16 | (uint32_t)at[3] << 24;
}

static void put_le32(uint8_t *at, uint32_t value)
{
    for (int index = 0; index < 4; index++) {
        at[index] = (uint8_t)(value >> (8 * index));
    }
}

/* The chunks of an NSFe, the first of each name. False: not one. */
static bool nsfe_chunks(const uint8_t *file, size_t len, chunk_t *chunks)
{
    memset(chunks, 0, CHUNKS * sizeof(*chunks));
    if (len < 4 || memcmp(file, "NSFE", 4) != 0) {
        return false;
    }
    size_t at = 4;
    for (;;) {
        if (at + 8 > len) {
            return false;
        }
        uint32_t length = le32(file + at);
        const uint8_t *name = file + at + 4;
        at += 8;
        if (memcmp(name, "NEND", 4) == 0) {
            return true;
        }
        if ((uint64_t)at + length > len) {
            return false;
        }
        size_t index = 0;
        while (index < CHUNKS && memcmp(name, chunk_names[index], 4) != 0) {
            index++;
        }
        if (index < CHUNKS) {
            if (!chunks[index].found) {
                chunks[index].data = file + at;
                chunks[index].len = length;
                chunks[index].found = true;
            }
        } else if (name[0] >= 'A' && name[0] <= 'Z') {
            return false;
        }
        at += length;
    }
}

/* What an NSF and an NSFe both must be. */
static bool check(nesp_nsf_t *nsf)
{
    for (size_t at = 0; at < 8; at++) {
        nsf->banked |= nsf->initial_banks[at] != 0;
    }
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

static bool open_nsfe(nesp_nsf_t *nsf, const uint8_t *file, size_t len)
{
    chunk_t chunks[CHUNKS];
    if (!nsfe_chunks(file, len, chunks) || chunks[INFO].len < 8 || chunks[DATA].len == 0) {
        nsf->why = NESP_NSF_NOT_NSF;
        return false;
    }
    const uint8_t *info = chunks[INFO].data;
    nsf->songs = chunks[INFO].len > 8 ? info[8] : 1;
    if (nsf->songs == 0) {
        nsf->why = NESP_NSF_NOT_NSF;
        return false;
    }
    nsf->first = chunks[INFO].len > 9 && info[9] < nsf->songs ? info[9] : 0;
    nsf->load = (uint16_t)(info[0] | info[1] << 8);
    nsf->init = (uint16_t)(info[2] | info[3] << 8);
    nsf->play = (uint16_t)(info[4] | info[5] << 8);
    nsf->chips = info[7];
    nsf->data = chunks[DATA].data;
    nsf->data_len = chunks[DATA].len;
    if (chunks[BANK].found) {
        memcpy(nsf->initial_banks, chunks[BANK].data,
               chunks[BANK].len < 8 ? chunks[BANK].len : 8);
    }
    if (chunks[RATE].len >= 2) {
        nsf->speed = (uint32_t)(chunks[RATE].data[0] | chunks[RATE].data[1] << 8);
    }
    for (size_t at = 0; at < 32 && at < chunks[AUTH].len && chunks[AUTH].data[at] != 0; at++) {
        nsf->name[at] = (char)chunks[AUTH].data[at];
    }
    return check(nsf);
}

bool nesp_nsf_open(nesp_nsf_t *nsf, const uint8_t *file, size_t len)
{
    memset(nsf, 0, sizeof(*nsf));
    if (len >= 4 && memcmp(file, "NSFE", 4) == 0) {
        return open_nsfe(nsf, file, len);
    }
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
    nsf->chips = file[0x7B];
    return check(nsf);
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
    if (nsf->stop != NULL && *nsf->stop) {
        nsf->why = NESP_NSF_STOPPED;
        return false;
    }
    if (nsf->pace != NULL && nsf->frame_index % NESP_NSF_PACE == 0) {
        nsf->pace(nsf->pace_ctx);
    }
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

/* --- how loud the channels are (apu_level.py) ---------------------------------- */

enum { PULSE1, PULSE2, TRIANGLE, NOISE };
#define PULSE_MUTE_BELOW 8
#define TRIANGLE_ENABLE 0x04

static const uint8_t lengths[32] = {
    10, 254, 20, 2, 40, 4, 80, 6, 160, 8, 60, 10, 14, 12, 26, 14,
    12, 16, 24, 18, 48, 20, 96, 22, 192, 24, 72, 26, 16, 28, 32, 30,
};

void nesp_apu_level_init(nesp_apu_level_t *level)
{
    memset(level, 0, sizeof(*level));
    level->enabled = 0x0F;          /* as a track of the jukebox's begins */
}

void nesp_apu_level_write(nesp_apu_level_t *level, uint8_t reg, uint8_t value)
{
    nesp_apu_channel_t *channels = level->channels;
    if (reg == 0x00 || reg == 0x04 || reg == 0x0C) {
        nesp_apu_channel_t *channel = &channels[reg == 0x0C ? NOISE : reg >> 2];
        channel->halt = (value & 0x20) != 0;
        channel->constant = (value & 0x10) != 0;
        channel->volume = value & 0x0F;
    } else if (reg == 0x02 || reg == 0x06) {
        nesp_apu_channel_t *channel = &channels[reg >> 2];
        channel->period = (uint16_t)((channel->period & 0x700) | value);
    } else if (reg == 0x08) {
        level->linear_control = (value & 0x80) != 0;
        channels[TRIANGLE].halt = level->linear_control;
        level->linear_reload = value & 0x7F;
    } else if (reg == 0x15) {
        level->enabled = value & 0x0F;
        for (size_t index = 0; index < 4; index++) {
            if (!(level->enabled & (1u << index))) {
                channels[index].length = 0;
            }
        }
    }
    if (reg == 0x03 || reg == 0x07 || reg == 0x0B || reg == 0x0F) {
        size_t index = reg >> 2;
        nesp_apu_channel_t *channel = &channels[index];
        if (level->enabled & (1u << index)) {
            channel->length = lengths[value >> 3];
        }
        if (index == TRIANGLE) {
            level->reload = true;
        } else {
            channel->start = true;
            if (index != NOISE) {
                channel->period = (uint16_t)((channel->period & 0xFF) | (value & 0x07) << 8);
            }
        }
    }
}

uint8_t nesp_apu_channel_level(const nesp_apu_channel_t *channel)
{
    if (channel->constant) {
        return channel->volume;
    }
    return channel->start ? 15 : channel->decay;
}

static void quarter(nesp_apu_channel_t *channel)
{
    if (channel->start) {
        channel->start = false;
        channel->decay = 15;
        channel->divider = channel->volume;
    } else if (channel->divider == 0) {
        channel->divider = channel->volume;
        if (channel->decay != 0) {
            channel->decay--;
        } else if (channel->halt) {     /* the envelope loops */
            channel->decay = 15;
        }
    } else {
        channel->divider--;
    }
}

void nesp_apu_level_frame(nesp_apu_level_t *level)
{
    static const uint8_t enveloped[3] = {PULSE1, PULSE2, NOISE};
    for (unsigned step = 0; step < 4; step++) {
        for (size_t index = 0; index < 3; index++) {
            quarter(&level->channels[enveloped[index]]);
        }
        if (level->reload) {
            level->linear = level->linear_reload;
        } else if (level->linear != 0) {
            level->linear--;
        }
        if (!level->linear_control) {
            level->reload = false;
        }
        if (step & 1) {
            for (size_t index = 0; index < 4; index++) {
                nesp_apu_channel_t *channel = &level->channels[index];
                if (channel->length != 0 && !channel->halt) {
                    channel->length--;
                }
            }
        }
    }
}

bool nesp_apu_level_audible(const nesp_apu_level_t *level)
{
    static const uint8_t enveloped[3] = {PULSE1, PULSE2, NOISE};
    for (size_t index = 0; index < 3; index++) {
        const nesp_apu_channel_t *channel = &level->channels[enveloped[index]];
        if (channel->length == 0 || nesp_apu_channel_level(channel) == 0) {
            continue;
        }
        if (enveloped[index] != NOISE && channel->period < PULSE_MUTE_BELOW) {
            continue;
        }
        return true;
    }
    return level->channels[TRIANGLE].length != 0 && level->linear != 0;
}

/* --- a track's playlist (m3u.py) ----------------------------------------------- */

#define M3U_FIELD 32                /* a number's or a time's bytes: more is neither */

static bool m3u_space(uint8_t byte)
{
    return byte == ' ' || byte == '\t';
}

/* A field of a line, its backslashes' escapes undone and the spaces and
 * tabs at its ends taken off, as much as fits in out. Returns where the
 * field after it begins (past its comma), or `end`; *made its length and
 * *over whether there was more than fitted. */
static const uint8_t *m3u_field(const uint8_t *at, const uint8_t *end, uint8_t *out, size_t max,
                                size_t *made, bool *over, bool *last)
{
    size_t len = 0;                 /* what is in out, spaces after the last other included */
    size_t kept = 0;                /* and up to the last other character */
    bool lost = false;              /* a space after it that did not fit */
    bool escaped = false;
    *over = false;
    *last = true;
    for (; at < end; at++) {
        uint8_t byte = *at;
        if (!escaped && byte == '\\') {
            escaped = true;
            continue;
        }
        if (!escaped && byte == ',') {
            at++;
            *last = false;
            break;
        }
        escaped = false;
        if (m3u_space(byte)) {
            /* Kept only if something other follows: the ends' are not. */
            if (len != 0) {
                if (len < max) {
                    out[len++] = byte;
                } else {
                    lost = true;
                }
            }
            continue;
        }
        if (len < max && !lost) {
            out[len++] = byte;
        } else {
            *over = true;
        }
        kept = len;
    }
    *made = kept;
    return at;
}

static bool m3u_digits(const uint8_t *text, size_t len, unsigned base)
{
    if (len == 0) {
        return false;
    }
    for (size_t at = 0; at < len; at++) {
        uint8_t byte = text[at];
        bool digit = byte >= '0' && byte <= '9';
        if (base == 16) {
            digit |= (byte >= 'a' && byte <= 'f') || (byte >= 'A' && byte <= 'F');
        }
        if (!digit) {
            return false;
        }
    }
    return true;
}

static uint64_t m3u_value(const uint8_t *text, size_t len, unsigned base)
{
    uint64_t value = 0;
    for (size_t at = 0; at < len; at++) {
        uint8_t byte = text[at];
        unsigned digit = byte <= '9' ? byte - '0' : (byte | 0x20) - 'a' + 10;
        value = value * base + digit;
    }
    return value;
}

/* A song's number, from 1, or 0 if it is not one. */
static uint64_t m3u_number(const uint8_t *text, size_t len, bool over)
{
    unsigned base = 10;
    if (!over && len > 0 && text[0] == '$') {
        base = 16;
        text++;
        len--;
    }
    if (over || len > 6 || !m3u_digits(text, len, base)) {
        return 0;
    }
    return m3u_value(text, len, base);
}

/* A time's milliseconds, or -1. */
static int64_t m3u_time(const uint8_t *text, size_t len, bool over)
{
    if (over || len == 0) {
        return -1;
    }
    size_t whole = 0;
    while (whole < len && text[whole] != '.') {
        whole++;
    }
    const uint8_t *fraction = text + whole + 1;
    size_t fraction_len = whole < len ? len - whole - 1 : 0;
    if (fraction_len > 3 || (fraction_len != 0 && !m3u_digits(fraction, fraction_len, 10))) {
        return -1;
    }
    int64_t seconds = 0;
    size_t parts = 0;
    size_t from = 0;
    for (size_t at = 0; at <= whole; at++) {
        if (at == whole || text[at] == ':') {
            size_t part = at - from;
            if (++parts > 3 || part > 6 || !m3u_digits(text + from, part, 10)) {
                return -1;
            }
            seconds = seconds * 60 + (int64_t)m3u_value(text + from, part, 10);
            from = at + 1;
        }
    }
    int64_t milliseconds = 0;
    for (size_t at = 0; at < 3; at++) {
        milliseconds = milliseconds * 10 + (at < fraction_len ? fraction[at] - '0' : 0);
    }
    return seconds * 1000 + milliseconds;
}

/* A line, its ends' spaces taken off, as a track: false if it is not one. */
static bool m3u_line(const uint8_t *at, const uint8_t *end, nesp_nsf_track_t *track)
{
    while (at < end && m3u_space(*at)) {
        at++;
    }
    while (end > at && m3u_space(end[-1])) {
        end--;
    }
    if (at == end || *at == '#') {
        return false;
    }
    const uint8_t *rest = at;
    while (rest + 1 < end && !(rest[0] == ':' && rest[1] == ':')) {
        rest++;
    }
    if (rest + 1 >= end) {
        return false;
    }
    rest += 2;
    if (end - rest < 4 || (rest[0] | 0x20) != 'n' || (rest[1] | 0x20) != 's'
        || (rest[2] | 0x20) != 'f' || rest[3] != ',') {
        return false;
    }
    rest += 4;
    uint8_t field[M3U_FIELD];
    size_t len;
    bool over;
    bool last;
    rest = m3u_field(rest, end, field, sizeof(field), &len, &over, &last);
    uint64_t number = m3u_number(field, len, over);
    if (number < 1 || number > 256) {
        return false;
    }
    memset(track, 0, sizeof(*track));
    track->song = (uint8_t)(number - 1);
    track->length_ms = -1;
    track->fade_ms = -1;
    for (unsigned index = 1; !last && index <= 4; index++) {
        if (index == 1) {
            rest = m3u_field(rest, end, (uint8_t *)track->title, NESP_NSF_TITLE - 1, &len,
                             &over, &last);
            track->title[len] = 0;
            continue;
        }
        rest = m3u_field(rest, end, field, sizeof(field), &len, &over, &last);
        if (index == 2) {
            track->length_ms = m3u_time(field, len, over);
        } else if (index == 4) {
            track->fade_ms = m3u_time(field, len, over);
        }
    }
    return true;
}

/* What every one of two or more titles begins with, to its last " - ",
 * where each has more after it, taken off them all: the game and who made
 * its music, which some playlists put ahead of every track's name ("Mega
 * Man II - Ogeretsu Kun, Manami Matsumae, Yoshihiro Sakaguchi -
 * Introduction"), as m3u.py does. */
static void drop_common_lead(nesp_nsf_track_t *tracks, size_t count)
{
    if (count < 2) {
        return;
    }
    size_t common = strlen(tracks[0].title);
    for (size_t index = 1; index < count; index++) {
        size_t same = 0;
        while (same < common && tracks[index].title[same] == tracks[0].title[same]) {
            same++;
        }
        common = same;
    }
    size_t lead = 0;
    for (size_t at = 0; at + 3 <= common; at++) {
        if (memcmp(tracks[0].title + at, " - ", 3) == 0) {
            lead = at + 3;
        }
    }
    if (lead == 0) {
        return;
    }
    for (size_t index = 0; index < count; index++) {
        if (strlen(tracks[index].title) <= lead) {
            return;
        }
    }
    for (size_t index = 0; index < count; index++) {
        char *title = tracks[index].title;
        memmove(title, title + lead, strlen(title) - lead + 1);
    }
}

size_t nesp_m3u_tracks(const uint8_t *text, size_t len, nesp_nsf_track_t *tracks, size_t max)
{
    size_t count = 0;
    const uint8_t *end = text + len;
    for (const uint8_t *at = text; at <= end;) {
        const uint8_t *line_end = at;
        while (line_end < end && *line_end != '\n' && *line_end != '\r') {
            line_end++;
        }
        nesp_nsf_track_t track;
        if (m3u_line(at, line_end, &track)) {
            if (count < max) {
                tracks[count] = track;
            }
            count++;
        }
        at = line_end + 1;
    }
    drop_common_lead(tracks, count < max ? count : max);
    return count;
}

size_t nesp_nsfe_tracks(const uint8_t *file, size_t len, nesp_nsf_track_t *tracks, size_t max)
{
    chunk_t chunks[CHUNKS];
    if (!nsfe_chunks(file, len, chunks) || chunks[INFO].len < 8 || chunks[DATA].len == 0) {
        return 0;
    }
    unsigned songs = chunks[INFO].len > 8 ? chunks[INFO].data[8] : 1;
    size_t order_len = chunks[PLST].found ? chunks[PLST].len : songs;
    size_t count = 0;
    for (size_t place = 0; place < order_len; place++) {
        unsigned song = chunks[PLST].found ? chunks[PLST].data[place] : (unsigned)place;
        if (song >= songs) {
            continue;
        }
        nesp_nsf_track_t track;
        memset(&track, 0, sizeof(track));
        track.song = (uint8_t)song;
        /* Its label: the song-th of the strings, each ended by a zero. */
        const uint8_t *label = chunks[TLBL].data;
        const uint8_t *labels_end = label + chunks[TLBL].len;
        for (unsigned skip = 0; label != NULL && skip < song; skip++) {
            while (label < labels_end && *label != 0) {
                label++;
            }
            label = label < labels_end ? label + 1 : NULL;
        }
        for (size_t at = 0; label != NULL && label + at < labels_end && label[at] != 0
                            && at < NESP_NSF_TITLE - 1; at++) {
            track.title[at] = (char)label[at];
        }
        track.length_ms = -1;
        track.fade_ms = -1;
        if (4u * song + 4 <= chunks[TIME].len) {
            uint32_t value = le32(chunks[TIME].data + 4 * song);
            track.length_ms = value & 0x80000000u ? -1 : (int64_t)value;
        }
        if (4u * song + 4 <= chunks[FADE].len) {
            uint32_t value = le32(chunks[FADE].data + 4 * song);
            track.fade_ms = value & 0x80000000u ? -1 : (int64_t)value;
        }
        if (count < max) {
            tracks[count] = track;
        }
        count++;
    }
    return count;
}

/* --- a track ------------------------------------------------------------------- */

#define DAY_MS 86400000

uint32_t nesp_nsf_frames_of(int64_t ms)
{
    if (ms < 0) {
        ms = 0;
    }
    if (ms > DAY_MS) {
        ms = DAY_MS;
    }
    return (uint32_t)(((uint64_t)ms * 600988u + 5000000u) / 10000000u);
}

bool nesp_nsf_track_end(nesp_nsf_t *nsf, uint8_t song, uint32_t length, uint32_t fade,
                        uint32_t *end)
{
    nesp_apu_level_t level;
    nesp_apu_level_init(&level);
    if (!nesp_nsf_begin(nsf, song)) {
        return false;
    }
    uint32_t silent = 0;
    for (uint32_t index = 0;; index++) {
        if (!nesp_nsf_frame(nsf)) {
            return false;
        }
        if (index == length + fade) {
            *end = index;
            return true;
        }
        for (size_t at = 0; at < nsf->frame_count; at++) {
            nesp_apu_level_write(&level, nsf->frame[at][0], nsf->frame[at][1]);
        }
        nesp_apu_level_frame(&level);
        silent = nesp_apu_level_audible(&level) ? 0 : silent + 1;
        if (silent == NESP_NSF_SILENCE_FRAMES) {
            *end = index + 1 - NESP_NSF_SILENCE_FRAMES + NESP_NSF_TAIL_FRAMES;
            return true;
        }
    }
}

static void put_shaped(nesp_nsf_t *nsf, uint8_t reg, uint8_t value)
{
    nsf->shaped[nsf->shaped_count][0] = reg;
    nsf->shaped[nsf->shaped_count][1] = value;
    nsf->shaped_count++;
}

/* A frame's writes with the fade written in (nsf2jbs.fade_frames): in it,
 * the pulse and noise at a constant volume, their own scaled down to
 * nothing, and the triangle switched off half way through. */
static void shape(nesp_nsf_t *nsf, nesp_apu_level_t *level, uint8_t *held, uint32_t index,
                  uint32_t length, uint32_t fade)
{
    static const uint8_t volumes[3] = {0x00, 0x04, 0x0C};
    static const uint8_t channels[3] = {PULSE1, PULSE2, NOISE};
    bool fading = fade > 0 && index >= length;
    uint32_t step = index - length;
    bool cut = fading && step >= fade / 2;
    nsf->shaped_count = 0;
    for (size_t at = 0; at < nsf->frame_count; at++) {
        uint8_t reg = nsf->frame[at][0];
        uint8_t value = nsf->frame[at][1];
        nesp_apu_level_write(level, reg, value);
        if (reg == 0x00 || reg == 0x04 || reg == 0x0C) {
            held[reg == 0x0C ? 2 : reg >> 2] = value;
            if (fading) {
                continue;
            }
        }
        if (cut && reg == 0x15) {
            value &= (uint8_t)~TRIANGLE_ENABLE;
        }
        put_shaped(nsf, reg, value);
    }
    if (fading) {
        for (size_t at = 0; at < 3; at++) {
            uint32_t volume = nesp_apu_channel_level(&level->channels[channels[at]])
                              * (fade - step) / fade;
            put_shaped(nsf, volumes[at], (uint8_t)((held[at] & 0xE0) | 0x10 | volume));
        }
        if (step == fade / 2) {
            put_shaped(nsf, 0x15, (uint8_t)(level->enabled & ~TRIANGLE_ENABLE));
        }
    }
    nesp_apu_level_frame(level);
}

bool nesp_nsf_to_jbs(nesp_nsf_t *nsf, nesp_vgm_t *work, uint8_t song, uint32_t length,
                     uint32_t fade, const char *title, uint8_t *out, size_t max,
                     size_t *out_len)
{
    uint32_t end;
    if (!nesp_nsf_track_end(nsf, song, length, fade, &end)) {
        return false;
    }
    if (end == 0) {
        end = 1;
    }
    nesp_jbs_t jbs;
    nesp_apu_level_t level;
    uint8_t held[3] = {0, 0, 0};
    nesp_apu_level_init(&level);
    if (!nesp_nsf_begin(nsf, song) || !nesp_jbs_begin(&jbs, work, title, out, max)) {
        return false;
    }
    for (uint32_t index = 0; index < end; index++) {
        if (!nesp_nsf_frame(nsf)) {
            return false;
        }
        shape(nsf, &level, held, index, length, fade);
        if (!nesp_jbs_frame(&jbs, (const uint8_t (*)[2])nsf->shaped, nsf->shaped_count)) {
            return false;
        }
    }
    return nesp_jbs_end(&jbs, out_len);
}

/* --- a track made as it plays -------------------------------------------------- */

/* The making begun from the track's start. */
static bool maker_start(nesp_nsf_maker_t *maker)
{
    nesp_apu_level_init(&maker->level);
    memset(maker->held, 0, sizeof(maker->held));
    maker->index = 0;
    maker->made = 0;
    maker->done = false;
    maker->failed = false;
    return nesp_nsf_begin(&maker->nsf, maker->song)
           && nesp_jbs_begin(&maker->jbs, &maker->work, maker->title, maker->out,
                             sizeof(maker->out));
}

/* Another frame of the track, into the encoder. */
static bool maker_frame(nesp_nsf_maker_t *maker)
{
    nesp_nsf_t *nsf = &maker->nsf;
    if (!nesp_nsf_frame(nsf)) {
        return false;
    }
    shape(nsf, &maker->level, maker->held, maker->index, maker->length, maker->fade);
    if (!nesp_jbs_frame(&maker->jbs, (const uint8_t (*)[2])nsf->shaped, nsf->shaped_count)) {
        return false;
    }
    maker->index++;
    if (maker->index == maker->end) {
        nesp_jbs_flush(&maker->jbs);    /* the waits at its end */
    }
    return true;
}

bool nesp_nsf_maker_begin(nesp_nsf_maker_t *maker, const uint8_t *file, size_t len,
                          uint8_t song, uint32_t length, uint32_t fade, const char *title)
{
    const volatile bool *stop = maker->stop;
    void (*pace)(void *) = maker->pace;
    void *pace_ctx = maker->pace_ctx;
    memset(maker, 0, sizeof(*maker));
    maker->stop = stop;
    maker->pace = pace;
    maker->pace_ctx = pace_ctx;
    maker->file = file;
    maker->file_len = len;
    maker->song = song;
    maker->length = length;
    maker->fade = fade;
    snprintf(maker->title, sizeof(maker->title), "%s", title != NULL ? title : "");
    bool opened = nesp_nsf_open(&maker->nsf, file, len);
    maker->nsf.stop = stop;
    maker->nsf.pace = pace;
    maker->nsf.pace_ctx = pace_ctx;
    if (!opened
        || !nesp_nsf_track_end(&maker->nsf, song, length, fade, &maker->end)) {
        return false;
    }
    if (maker->end == 0) {
        maker->end = 1;
    }
    /* The header: what nesp_jbs_end writes, with the stream's length not
     * yet known. The encoder has put the title after it, and holds what
     * follows (the track's first control) for the making. */
    if (!maker_start(maker)) {
        return false;
    }
    maker->head_len = (uint16_t)maker->jbs.stream_at;
    memcpy(maker->head, maker->out, maker->head_len);
    memcpy(maker->head, "JBS\x1a", 4);
    maker->head[4] = 1;
    put_le32(maker->head + 8, maker->end);
    put_le32(maker->head + 12, 0xFFFFFFFFu);     /* no loop */
    put_le32(maker->head + 16, 0);
    put_le32(maker->head + 20, NESP_NSF_STREAM_UNKNOWN);
    maker->stream_len = NESP_NSF_STREAM_UNKNOWN;
    return true;
}

bool nesp_nsf_maker_make(nesp_nsf_maker_t *maker)
{
    if (maker->done || maker->failed) {
        return false;
    }
    uint32_t held = maker->made > maker->wanted ? maker->made - maker->wanted : 0;
    if (held + NESP_NSF_FRAME_ROOM > NESP_NSF_RING) {
        return false;                   /* not read yet: no room */
    }
    if (!maker_frame(maker)) {
        maker->failed = true;
        maker->stream_len = maker->made;    /* what there is of it is all */
        return false;
    }
    for (;;) {
        size_t at = maker->made % NESP_NSF_RING;
        size_t got = nesp_jbs_take(&maker->jbs, maker->ring + at, NESP_NSF_RING - at);
        if (got == 0) {
            break;
        }
        maker->made += (uint32_t)got;
    }
    maker->done = maker->index == maker->end;
    if (maker->done) {
        maker->stream_len = maker->made;    /* now it is known */
    }
    return true;
}

/* As big as the header says, which is the length not known, also once it
 * is: JUKE reads the header again each time the track plays, and a file
 * smaller than its header says is one that cannot be read. Its end is a
 * read that brings nothing. */
uint32_t nesp_nsf_maker_size(const nesp_nsf_maker_t *maker)
{
    return maker->head_len + NESP_NSF_STREAM_UNKNOWN;
}

size_t nesp_nsf_maker_ready(nesp_nsf_maker_t *maker, uint32_t offset, size_t len)
{
    if (offset < maker->head_len) {
        size_t have = maker->head_len - offset;
        return len < have ? len : have;
    }
    uint32_t at = offset - maker->head_len;
    if (at >= maker->stream_len) {
        return len;                     /* past the end: there is nothing to wait for */
    }
    maker->wanted = at;
    uint32_t kept = maker->made < NESP_NSF_RING ? maker->made : NESP_NSF_RING;
    if (at < maker->made - kept) {
        /* Gone from the ring: from the start again, up to it. */
        if (!maker_start(maker)) {
            maker->failed = true;
        }
        return 0;
    }
    size_t have = at < maker->made ? maker->made - at : 0;
    return len < have ? len : have;
}

size_t nesp_nsf_maker_read(nesp_nsf_maker_t *maker, uint32_t offset, uint8_t *out, size_t len)
{
    size_t count = nesp_nsf_maker_ready(maker, offset, len);
    if (offset < maker->head_len) {
        memcpy(out, maker->head + offset, count);
        return count;
    }
    uint32_t at = offset - maker->head_len;
    if (at >= maker->stream_len) {
        return 0;
    }
    for (size_t index = 0; index < count; index++) {
        out[index] = maker->ring[(at + index) % NESP_NSF_RING];
    }
    return count;
}
