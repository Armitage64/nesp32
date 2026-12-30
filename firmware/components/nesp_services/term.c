/* TERM: NESterm's screen (apps/nesterm/PLAN.md, docs/PROTOCOL.md).
 *
 * The terminal is 40 by 25 characters of 6 by 8 pixels: 240 by 200, 30 by
 * 25 tiles; or, at ASCII/80 and ANSI/80, 80 by 25 of 3 by 8 (the wide font,
 * below). The console draws the characters, from its own font; this
 * says which, and where. It asks once a frame for a batch, draws it
 * before its split, makes its writes in the next vblank, and says in its
 * next request which batch it has taken. The nesp32 keeps a copy of what
 * the console's screen shows after every batch sent, and each batch is
 * what brings that copy nearer to the screen the terminal has.
 *
 * The screen on the console:
 *
 * - The console is an MMC5 with 32 KB of CHR RAM, in its extended
 *   attributes' mode: each place of the nametable has an ExRAM byte, its
 *   page of tiles (4 KB, 256 tiles; 8 of them) and its palette.
 * - Nametable 0 is a ring of 30 rows, scrolled by the hardware: 2 border
 *   rows, the 25 of text, 3 of border. Line n of the terminal (counted
 *   from its start) is always in ring row (n + 2) % 30, and a line
 *   scrolled is the scroll one row on. Border rows are blank in the
 *   nametable, always: a row's names are cleared as it leaves the text.
 * - Columns 1 to 30 are the text; 0 and 31 are blank.
 * - A ring row's page is fixed, its row over TERM_PAGE_ROWS: the console
 *   writes the pages into ExRAM as it starts, and only the palettes
 *   change after. A page has 255 tiles for its 120 places, so a place
 *   always has one; the sprites' tiles are TERM_SPRITE_PAGE's, with ring
 *   rows 28 and 29's.
 * - A line is 10 groups of 4 characters, and a group is 3 tiles: the
 *   console's unit of drawing. Given its 4 codes, and for each tile its
 *   number and its two characters' colours, it draws the tiles that are
 *   new and writes the 3 names, in one vblank.
 * - Each tile is a picture of its own in both planes, each pixel its
 *   character's colour as its place's palette has it (colour, below).
 *   The tiles are the nesp32's to hand out, each page's for its rows;
 *   places with the same picture share a tile (tiles, below).
 *
 * At 80 columns (TERM_FONT_WIDE) a group is 8 characters of 3 pixels in
 * its 3 tiles, monochrome: every place has palette 0, the text's white
 * alone, and there are no colour sprites. A cell of ANSI's is drawn so
 * that the brighter of its two colours is lit (wide_cell).
 *
 * So a line scrolled moves no row's names: a step clears the names of the
 * row leaving the top and moves the scroll, and the row coming in at the
 * bottom is drawn as any other.
 *
 * A batch is runs, each a byte saying what it is (TERM_RUN_*) and what it
 * takes: groups to draw, a copy to the PPU, a copy down a nametable
 * column, a fill, the scroll, the cursor sprite, ExRAM's palettes. The
 * console says how much of its vblank a batch may take (WORK, in groups)
 * as well as how many bytes it may be.
 */
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "nesp_services.h"
#include "term_font.h"

_Static_assert(NESP_TERM_RING <= NESP_TERM_PAGES * NESP_TERM_PAGE_ROWS, "every ring row has a page");
_Static_assert(NESP_TERM_SPRITE_PAGE == (NESP_TERM_RING - 1) / NESP_TERM_PAGE_ROWS,
               "the sprites' page is the last, which has the fewest rows");
_Static_assert(NESP_TERM_GROUPS * NESP_TERM_CODES == NESP_TERM_COLUMNS, "a line is its groups");
_Static_assert(NESP_TERM_CODES == 4, "4 characters of 6 are 3 tiles of 8");
_Static_assert(NESP_TERM_GROUPS * NESP_TERM_CODES_WIDE == NESP_TERM_COLUMNS_WIDE,
               "a wide line is its groups");
_Static_assert(NESP_TERM_GROUP_WIDE_BYTES == NESP_TERM_CODES_WIDE + 1 + 6,
               "a wide group: its codes, which are reversed, three names and hows");

#define TILES 30                    /* across the text: 240 pixels */
#define SPRITE_TABLE 0x1000         /* the sprites' tiles, TERM_SPRITE_PAGE */
#define NAMES 0x2000
#define PALETTE 0x3F00
#define HEAD 3                      /* a run's first byte, the address's low byte, the count */
#define GROUP_HEAD 4                /* a group run's: its kind, the row, the first group, the count */
#define EXRAM_HEAD 4                /* an ExRAM run's: its kind, the row, the first column, the count */
#define ROOM_LEAST (GROUP_HEAD + NESP_TERM_GROUP_BYTES + 2)
#define BLANK 0x20                  /* the code of a space, ASCII's and a C64's screen code alike */
#define NO_CURSOR 0xFF
#define BACKGROUND 0x0F             /* black; the text starts white, to be read on it */
#define TEXT 0x30
#define FIRST_COLOUR 1              /* a C64's white: TEXT */
#define WATCH_MS 2000
/* The parts of TERM's work timed for the watch, on a board with a clock:
 * the slowest of each since its last line. A tick, and in it the keys and
 * buttons, the connection, the settings screen, and the batch made ahead:
 * its copy of the console's state, and its making. A reply to WRITES, and
 * in it the copies of the console's state, and a batch made then. */
enum {
    TIME_TICK, TIME_KEYS, TIME_CONNECTION, TIME_MENU, TIME_TICK_COPY, TIME_TICK_MAKE,
    TIME_REPLY, TIME_REPLY_COPY, TIME_REPLY_MAKE,
    /* A batch's making, wherever it is made, in its parts: the text put on
     * the terminal (pump), the setup, clears, font and colours, the
     * sprites planned, each row's sprites and line, the steps on, and the
     * cursor; each the most a batch spent on it. And the most steps on in
     * one batch. */
    TIME_PUMP, TIME_HEAD, TIME_PLAN, TIME_SPRITES, TIME_LINES, TIME_STEP, TIME_CURSOR,
    TIME_STEPS,
    /* The head's parts: the setup, the clears, the font; and the colours'
     * look-ahead made, pixels counted, tallied by place, the palettes
     * searched for, and each place's palette picked. */
    TIME_SETUP, TIME_CLEAR, TIME_FONT, TIME_AHEAD, TIME_COUNT, TIME_TALLY, TIME_SEARCH,
    TIME_PICK, TIME_PARTS
};
_Static_assert(TIME_PARTS <= NESP_TERM_TIMES, "term->slowest has a place for each");
/* The parts of a batch's making, timed while it is made. */
enum { MADE_HEAD, MADE_PLAN, MADE_SPRITES, MADE_LINES, MADE_STEP, MADE_CURSOR, MADE_STEPS,
       MADE_SETUP, MADE_CLEAR, MADE_FONT, MADE_AHEAD, MADE_COUNT, MADE_TALLY, MADE_SEARCH,
       MADE_PICK, MADE_PARTS };
static uint32_t (*part_clock)(void *ctx);   /* NULL: not timed */
static void *part_ctx;
static uint32_t part_spent[MADE_PARTS];

static uint32_t part_now(void)
{
    return part_clock != NULL ? part_clock(part_ctx) : 0;
}

static void part_done(unsigned part, uint32_t from)
{
    part_spent[part] += part_now() - from;
}
#define TERM_TICK_LONG_US 2000
/* A page after a clear is held until its text has stopped coming for so
 * many frames (RapidFire's came in two pieces 137 ms apart), or at most
 * so many. */
#define HOLD_QUIET 15
#define HOLD_MOST 90
/* Only on a line faster than the console draws (some 6 characters a frame,
 * a PETSCII screen's colour codes besides): slower, the page would be held
 * to its end for nothing, as at 2400 baud (4 bytes a frame). */
#define HOLD_FAST (8 * NESP_TERM_RATE_FRAMES)
/* The line the cursor is on is drawn at most every so many frames: text
 * coming a few characters a frame (a speed set, a slow line) would have
 * its groups drawn again with each, half again as many bytes at 9600
 * baud. A key typed after a pause still shows at once. */
#define TYPING_EVERY 6

/* The demo's text, typed again and again. */
static const char demo_text[] =
    "NESterm on a nesp32: 40 columns of 6 by 8, drawn by the console into "
    "CHR RAM from its own font, four characters at a time. This text types "
    "itself, to try the screen with nothing behind it.\r\n"
    "\r\n"
    "Escape stops it and starts it again. F1 to F4 type it at 120, 240, "
    "480 and 960 characters a second. What is typed on the keyboard comes "
    "to the screen too.\r\n"
    "\r\n"
    /* In colours, in PETSCII ($99 light green, $9F cyan, $9E yellow, $9A light
     * blue again): codes past $7F go as they are. */
    "\x99" "The quick brown fox jumps over the lazy dog. 0123456789\r\n"
    "\x9F" "THE QUICK BROWN FOX JUMPS OVER THE LAZY DOG! @#$%&*()[]<>\r\n"
    "\x9A" "\r\n"
    "\x9E"
    /* Some of PETSCII's graphics, in a box (bytes past $7F go as they are;
     * the ASCII terminal has none of them). */
    "\xB0" "\xC0" "\xC0" "\xC0" "\xC0" "\xC0" "\xC0" "\xC0" "\xC0" "\xC0" "\xC0" "\xC0" "\xC0" "\xAE\r\n"
    "\xDD" "\xA1" "\xA2" "\xAC" "\xBB" "\xBC" "\xBE" "\xBF" "\xA6" "\xA3" "\xA4" "\xA5" "\xA7" "\xDD\r\n"
    "\xAD" "\xC0" "\xC0" "\xC0" "\xC0" "\xC0" "\xC0" "\xC0" "\xC0" "\xC0" "\xC0" "\xC0" "\xC0" "\xBD\r\n"
    "\x9A" "\r\n";

#define DEMO_RATE 240               /* 2400 baud */
#define DEMO_AHEAD 256              /* the most it keeps waiting for the terminal */

/* --- the batch being made ------------------------------------------------------ */

typedef struct {
    uint8_t *out;
    size_t len;
    size_t room;
    size_t work;                    /* what is left of the console's vblank, in tiles */
} batch_t;

static bool fits(const batch_t *batch, size_t bytes, size_t work)
{
    return batch->len + bytes <= batch->room && work <= batch->work;
}

static size_t copy_work(size_t count)
{
    return (count + NESP_TERM_WORK_COPY - 1) / NESP_TERM_WORK_COPY;
}

static size_t fill_work(size_t count)
{
    return (count + NESP_TERM_WORK_FILL - 1) / NESP_TERM_WORK_FILL;
}

static void head(batch_t *batch, uint8_t kind, uint16_t address, uint8_t count)
{
    batch->out[batch->len++] = (uint8_t)(kind | (address >> 8));
    batch->out[batch->len++] = (uint8_t)address;
    batch->out[batch->len++] = count;
}

/* As many of the bytes as fit, from address on: how many went. */
static size_t copy(batch_t *batch, uint8_t kind, uint16_t address, const uint8_t *data,
                   size_t count)
{
    if (!fits(batch, HEAD + 1, 1)) {
        return 0;
    }
    size_t room = batch->room - batch->len - HEAD;
    if (count > room) {
        count = room;
    }
    if (count > batch->work * NESP_TERM_WORK_COPY) {
        count = batch->work * NESP_TERM_WORK_COPY;
    }
    if (count > 255) {
        count = 255;
    }
    head(batch, kind, address, (uint8_t)count);
    memcpy(batch->out + batch->len, data, count);
    batch->len += count;
    batch->work -= copy_work(count);
    return count;
}

static bool fill(batch_t *batch, uint16_t address, uint8_t count, uint8_t value)
{
    if (!fits(batch, HEAD + 1, fill_work(count))) {
        return false;
    }
    head(batch, NESP_TERM_RUN_FILL, address, count);
    batch->out[batch->len++] = value;
    batch->work -= fill_work(count);
    return true;
}

static bool scroll(nesp_term_console_t *console, batch_t *batch)
{
    if (!fits(batch, 2, 0)) {
        return false;
    }
    console->at.scroll = (uint8_t)(console->at.shown % NESP_TERM_RING);
    batch->out[batch->len++] = NESP_TERM_RUN_SCROLL;
    batch->out[batch->len++] = console->at.scroll;
    return true;
}

/* --- the screen's layout ------------------------------------------------------- */

static unsigned ring_row(uint32_t line)
{
    return (unsigned)((line + NESP_TERM_TOP) % NESP_TERM_RING);
}

/* A ring row's page of tiles. */
static unsigned page_of_row(unsigned row)
{
    return row / NESP_TERM_PAGE_ROWS;
}

/* --- the fixed part, sent first ------------------------------------------------ */

static const uint8_t palette[32] = {
    BACKGROUND, TEXT, BACKGROUND, BACKGROUND,   /* palette 0: white, the text's first colour */
    BACKGROUND, BACKGROUND, BACKGROUND, BACKGROUND,
    BACKGROUND, BACKGROUND, BACKGROUND, BACKGROUND,
    BACKGROUND, BACKGROUND, BACKGROUND, BACKGROUND,
    BACKGROUND, BACKGROUND, BACKGROUND, TEXT,   /* the sprites': the cursor (colour 3) */
    BACKGROUND, BACKGROUND, BACKGROUND, BACKGROUND, /* and the rest the colour sprites' */
    BACKGROUND, BACKGROUND, BACKGROUND, BACKGROUND,
    BACKGROUND, BACKGROUND, BACKGROUND, BACKGROUND,
};

/* Tile $FF of the sprites' page: the cursor, a block as wide as a
 * character, in colour 3 (the first sprite palette's white; its other two
 * are colour sprites'). */
static const uint8_t cursor_tile[16] = {
    0xFC, 0xFC, 0xFC, 0xFC, 0xFC, 0xFC, 0xFC, 0xFC, 0xFC, 0xFC, 0xFC, 0xFC, 0xFC, 0xFC, 0xFC, 0xFC,
};

typedef struct {
    uint8_t kind;
    uint16_t address;
    uint8_t count;
    const uint8_t *data;            /* NULL: a fill of value */
    uint8_t value;
} part_t;

enum { PART_PALETTE, PART_CURSOR, PART_SCROLL, PARTS };

/* Send what is left of the fixed part. True once all of it has gone. */
static bool send_setup(nesp_term_console_t *console, batch_t *batch)
{
    const part_t parts[PARTS] = {
        {NESP_TERM_RUN_COPY, PALETTE, 32, palette, 0},
        {NESP_TERM_RUN_COPY, SPRITE_TABLE + 16 * NESP_TERM_CURSOR_TILE, 16, cursor_tile, 0},
        {NESP_TERM_RUN_SCROLL, 0, 1, NULL, 0},
    };
    uint16_t at = 0;
    for (unsigned index = 0; index < PARTS; index++) {
        const part_t *part = &parts[index];
        if (console->at.setup >= at + part->count) {
            at = (uint16_t)(at + part->count);
            continue;
        }
        size_t done = console->at.setup - at;
        if (index == PART_SCROLL) {
            if (!scroll(console, batch)) {
                return false;
            }
        } else if (part->data == NULL) {
            if (!fill(batch, part->address, part->count, part->value)) {
                return false;
            }
        } else {
            size_t sent = copy(batch, part->kind, (uint16_t)(part->address + done),
                               part->data + done, part->count - done);
            if (sent < part->count - done) {
                console->at.setup = (uint16_t)(console->at.setup + sent);
                return false;
            }
        }
        at = (uint16_t)(at + part->count);
        console->at.setup = at;
    }
    return true;
}

/* --- what the text is ------------------------------------------------------------ */

/* A key of some bytes, to know when they change (FNV-1a); never 0. */
static uint32_t key_of(uint32_t key, const void *data, size_t len)
{
    const uint8_t *bytes = data;
    for (size_t at = 0; at < len; at++) {
        key = (key ^ bytes[at]) * 16777619u;
    }
    return key ? key : 1;
}

#define KEY_START 2166136261u

/* A group's codes: 4, or at the wide font 8 and a byte with bit n set if
 * code n is reversed (WIDE_REVERSED). */
typedef uint8_t group_t[NESP_TERM_CODES_WIDE + 1];
#define WIDE_REVERSED NESP_TERM_CODES_WIDE

/* The terminal's columns: 80 at ASCII/80 and ANSI/80. */
static bool wide_emulation(uint8_t emulation)
{
    return emulation == NESP_TERM_ASCII80 || emulation == NESP_TERM_ANSI80;
}

static unsigned columns_of(uint8_t emulation)
{
    return wide_emulation(emulation) ? NESP_TERM_COLUMNS_WIDE : NESP_TERM_COLUMNS;
}

static unsigned width(const nesp_term_screen_t *screen)
{
    return columns_of(screen->emulation);
}

/* The font the screen is drawn from: the settings screen's ASCII, or the
 * emulation's; PETSCII's set is the whole screen's, as on a C64. */
static uint8_t screen_font(const nesp_term_screen_t *screen)
{
    if (screen->menu_on) {
        return NESP_TERM_FONT_ASCII;
    }
    if (wide_emulation(screen->emulation)) {
        return NESP_TERM_FONT_WIDE;
    }
    if (screen->emulation != NESP_TERM_PETSCII) {
        return NESP_TERM_FONT_ASCII;
    }
    return screen->lower ? NESP_TERM_FONT_LOWER : NESP_TERM_FONT_UPPER;
}

/* The screen is drawn at 80 columns, in one colour. */
static bool wide(const nesp_term_screen_t *screen)
{
    return screen_font(screen) == NESP_TERM_FONT_WIDE;
}

/* ANSI's colours, in a cell's colour byte: the foreground (0 to 7, + 8
 * bright, as SGR 30 to 37 and bold have them) and the background << 4. */
#define ANSI_FG(attr) ((attr) & 15u)
#define ANSI_BG(attr) (((attr) >> 4) & 7u)
#define ANSI_DEFAULT 0x07           /* light grey on black */
#define ANSI_BOLD 0x08
#define ANSI_REVERSE 0x80           /* the attribute's alone: a cell has its colours swapped */

/* Each of ANSI's 16 colours' brightness, as a PC's CGA shows them (0.30 R
 * + 0.59 G + 0.11 B, to 255): black, red, green, brown, blue, magenta,
 * cyan, light grey, then the bright eight. */
static const uint8_t ansi_brightness[16] = {
    0, 51, 100, 101, 19, 70, 119, 170, 85, 136, 185, 236, 104, 155, 204, 255,
};
#define ANSI_BRIGHT_LEAST 64        /* a cell of one colour this bright or more is lit all over */

/* A wide cell as it is drawn, in one colour: its code, and whether it is
 * reversed. ANSI's is lit in the brighter of its two colours: reversed if
 * its background is the brighter; a cell whose two are one colour is lit
 * all over if that is bright, else blank. */
static uint8_t wide_cell(const nesp_term_screen_t *screen, uint8_t code, uint8_t attr,
                         bool *reversed)
{
    *reversed = false;
    if (screen->emulation != NESP_TERM_ANSI80) {
        return code;
    }
    unsigned fg = ansi_brightness[ANSI_FG(attr)], bg = ansi_brightness[ANSI_BG(attr)];
    if (fg == bg) {
        *reversed = bg >= ANSI_BRIGHT_LEAST;
        return BLANK;
    }
    *reversed = bg > fg;
    return code;
}

/* A line's cells as groups of 4. */
static void narrow_groups(const uint8_t *cells, group_t want[NESP_TERM_GROUPS])
{
    for (unsigned group = 0; group < NESP_TERM_GROUPS; group++) {
        memcpy(want[group], cells + NESP_TERM_CODES * group, NESP_TERM_CODES);
    }
}

static void line_groups(const nesp_term_screen_t *screen, uint32_t line,
                        group_t want[NESP_TERM_GROUPS])
{
    if (screen->menu_on) {
        /* The settings screen's row there: its codes are the font's. */
        narrow_groups(screen->menu_cells[(line - screen->console.at.shown) % NESP_TERM_ROWS], want);
        return;
    }
    const uint8_t *cells = screen->cells[line % NESP_TERM_LINES];
    if (!wide(screen)) {
        /* A cell is the font's code: a screen code in PETSCII's, ASCII in ASCII's. */
        narrow_groups(cells, want);
        return;
    }
    const uint8_t *colours = screen->colours[line % NESP_TERM_LINES];
    for (unsigned group = 0; group < NESP_TERM_GROUPS; group++) {
        want[group][WIDE_REVERSED] = 0;
        for (unsigned at = 0; at < NESP_TERM_CODES_WIDE; at++) {
            unsigned column = NESP_TERM_CODES_WIDE * group + at;
            bool reversed;
            want[group][at] = wide_cell(screen, cells[column], colours[column], &reversed);
            want[group][WIDE_REVERSED] |= (uint8_t)(reversed << at);
        }
    }
}

/* Each cell's colour, a C64's: the settings screen's are all white. */
static void line_colours(const nesp_term_screen_t *screen, uint32_t line,
                         uint8_t colours[NESP_TERM_COLUMNS])
{
    for (unsigned column = 0; column < NESP_TERM_COLUMNS; column++) {
        colours[column] = screen->menu_on ? FIRST_COLOUR
                                          : screen->colours[line % NESP_TERM_LINES][column] & 15;
    }
}

/* The columns of a character a tile's half takes: term_font_counts' by
 * apps/nesterm/tools/font.py's COUNT_RANGES. */
enum { TERM_COUNT_ALL, TERM_COUNT_FIRST2, TERM_COUNT_LAST4, TERM_COUNT_FIRST4, TERM_COUNT_LAST2 };
static const uint8_t count_width[5] = {6, 2, 4, 4, 2};

/* A character's lit pixels in a range of its columns, turned over or not. */
static unsigned glyph_count(uint8_t font, uint8_t code, unsigned range)
{
    unsigned lit = term_font_counts[font][code & 0x7F][range];
    return (code & NESP_TERM_REVERSED) ? 8u * count_width[range] - lit : lit;
}

static uint8_t glyph_row(uint8_t font, uint8_t code, unsigned y)
{
    uint8_t row = term_font[font][code & 0x7F][y];
    return (code & NESP_TERM_REVERSED) ? (uint8_t)(row ^ 0xFC) : row;
}

/* Tile `part` (0 to 2) of a group: its two characters' pixels where the
 * tile has them, the left one's and the right one's, as the console joins
 * them (tile 0 is a | b >> 6, tile 1 b << 2 | c >> 4, tile 2 c << 4 | d >> 2). */
static void halves(uint8_t font, const uint8_t codes[NESP_TERM_CODES], unsigned part,
                   uint8_t left[8], uint8_t right[8])
{
    for (unsigned y = 0; y < 8; y++) {
        left[y] = (uint8_t)(glyph_row(font, codes[part], y) << (2 * part));
        right[y] = (uint8_t)(glyph_row(font, codes[part + 1], y) >> (6 - 2 * part));
    }
}

/* A line's pixels counted, by tile: each tile's left and right
 * character's colour (a C64's, 0 to 15) and lit pixels. */
static void count_line(uint8_t font, const group_t codes[NESP_TERM_GROUPS],
                       const uint8_t colours[NESP_TERM_COLUMNS],
                       uint8_t colour[NESP_TERM_TILE_COLUMNS][2],
                       uint8_t count[NESP_TERM_TILE_COLUMNS][2])
{
    for (unsigned column = 0; column < TILES; column++) {
        unsigned group = column / 3, part = column % 3;
        /* A tile's halves: of the group's character at its part, and of the
         * next (halves'), each a range of its columns. */
        static const uint8_t left_of[3] = {TERM_COUNT_ALL, TERM_COUNT_LAST4, TERM_COUNT_LAST2};
        static const uint8_t right_of_part[3] = {TERM_COUNT_FIRST2, TERM_COUNT_FIRST4,
                                                 TERM_COUNT_ALL};
        unsigned counts[2] = {
            glyph_count(font, codes[group][part], left_of[part]),
            glyph_count(font, codes[group][part + 1], right_of_part[part]),
        };
        for (unsigned side = 0; side < 2; side++) {
            colour[column][side] = colours[4 * group + part + side];
            count[column][side] = (uint8_t)counts[side];
        }
    }
}

/* A shown line's pixels counted, by tile: counted again only if its text,
 * colours or font have changed since (the console's frames would
 * otherwise count every line's every pixel a batch, too slow on a board:
 * replies late). */
static const nesp_term_counted_t *counted(nesp_term_screen_t *screen, uint32_t line)
{
    nesp_term_counted_t *kept = &screen->counted[ring_row(line)];
    uint8_t font = screen_font(screen);
    /* As they are, first: the menu's rows and the terminal's. */
    const uint8_t *now_codes =
        screen->menu_on ? screen->menu_cells[(line - screen->console.at.shown) % NESP_TERM_ROWS]
                        : screen->cells[line % NESP_TERM_LINES];
    size_t across = screen->menu_on ? NESP_TERM_COLUMNS : width(screen);
    if (kept->valid && kept->line == line && kept->font == font && kept->menu == screen->menu_on
        && memcmp(kept->codes, now_codes, across) == 0
        && (screen->menu_on || memcmp(kept->raw, screen->colours[line % NESP_TERM_LINES],
                                      across) == 0)) {
        return kept;
    }
    if (!screen->menu_on) {
        memcpy(kept->raw, screen->colours[line % NESP_TERM_LINES], across);
    }
    kept->valid = true;
    kept->line = line;
    kept->font = font;
    kept->menu = screen->menu_on;
    kept->stamp = ++screen->stamps;
    memcpy(kept->codes, now_codes, across);
    if (font == NESP_TERM_FONT_WIDE) {
        /* One colour: nothing to count. */
        memset(kept->colour, 0, sizeof(kept->colour));
        memset(kept->count, 0, sizeof(kept->count));
        return kept;
    }
    group_t codes[NESP_TERM_GROUPS];
    uint8_t colours[NESP_TERM_COLUMNS];
    line_groups(screen, line, codes);
    line_colours(screen, line, colours);
    memcpy(kept->colours, colours, NESP_TERM_COLUMNS);
    count_line(font, codes, colours, kept->colour, kept->count);
    return kept;
}

/* A key of the shown lines' counts: their stamps, and where they are. */
static uint32_t counts_key(nesp_term_screen_t *screen)
{
    uint32_t stamps[NESP_TERM_ROWS + 1];
    for (unsigned shown = 0; shown < NESP_TERM_ROWS; shown++) {
        stamps[shown] = counted(screen, screen->console.at.shown + shown)->stamp;
    }
    stamps[NESP_TERM_ROWS] = screen->console.at.shown;
    return key_of(KEY_START, stamps, sizeof(stamps));
}

/* --- colour ------------------------------------------------------------------------ */

/* Each tile of the text is a picture of its own in both planes, each
 * pixel its character's colour as its place's palette has it: a place of
 * 8 by 8 shows up to three colours, and the screen up to twelve.
 *
 * The four palettes are the screen's, chosen greedily (each the three
 * colours that show the most pixels in their own colour) and held: a
 * palette goes only when no place needs it, or another set of three would
 * show more than twice the pixels it does, so that what is shown does not
 * change colour line by line as the text comes. A place takes the palette
 * that shows the most of its pixels right; a colour its palette lacks is
 * shown as the nearest it has. */
#define CHALLENGE_LEAST 32          /* pixels a set needs, besides twice, to take a palette */
#define CANDIDATE_COLOURS 16        /* the most-used colours palettes are made of: all */

/* A C64's 16 colours, as the NES's nearest: black, white, red, cyan,
 * purple, green, blue, yellow, orange, brown, light red, dark grey, grey,
 * light green, light blue, light grey. Nearest as the eye sees them
 * (CIEDE2000), a C64's colours as colodore has them against the mean of
 * three NES palettes (Mesen's, and the MiSTer's Kitrinx and FirebrandX
 * Smooth), each pair of colours kept at least half as far apart as on a
 * C64 (apps/nesterm/PLAN.md, "Colour reproduction"). */
static const uint8_t nes_colours[16] = {
    0x0F, 0x30, 0x16, 0x2C, 0x14, 0x2A, 0x02, 0x38,
    0x17, 0x07, 0x26, 0x2D, 0x00, 0x3A, 0x11, 0x10,
};

/* How far each C64 colour (the row) is from what the NES shows for each
 * (the column: its nes_colours'), as the eye sees them: CIEDE2000, as
 * nes_colours is chosen. Made by apps/nesterm/tools/colour_check.py
 * --apart, again whenever nes_colours changes. */
static const uint8_t colour_apart[16][16] = {
    {  0, 100,  37,  66,  40,  72,  31,  88,  37,  22,  60,  23,  31,  91,  39,  61},
    {100,   0,  54,  28,  55,  32,  78,  21,  53,  77,  32,  53,  42,  23,  53,  18},
    { 34,  58,  13,  67,  30,  78,  38,  63,  24,  20,  35,  26,  27,  71,  40,  45},
    { 73,  28,  63,  12,  56,  27,  71,  28,  55,  73,  50,  48,  38,  21,  49,  23},
    { 40,  53,  40,  51,   4,  94,  22,  74,  51,  43,  44,  29,  29,  80,  24,  40},
    { 61,  37,  65,  39,  93,   8,  73,  25,  50,  62,  57,  43,  35,  21,  64,  29},
    { 36,  67,  47,  55,  17,  77,   8,  85,  55,  44,  58,  31,  34,  75,  15,  53},
    { 94,  29,  61,  46,  90,  22, 104,  12,  51,  78,  45,  57,  48,  20,  83,  32},
    { 38,  52,   6,  55,  44,  62,  50,  50,  10,  20,  27,  26,  26,  59,  47,  38},
    { 27,  65,  18,  62,  49,  63,  49,  61,  12,  10,  43,  22,  26,  66,  49,  51},
    { 49,  40,  22,  59,  32,  72,  47,  50,  31,  37,  16,  34,  29,  60,  41,  29},
    { 20,  57,  27,  48,  30,  53,  30,  57,  26,  22,  45,   3,  12,  58,  29,  42},
    { 37,  36,  28,  30,  31,  36,  39,  37,  26,  33,  29,  15,   7,  39,  29,  19},
    { 92,  29,  73,  39,  98,  10,  90,  18,  60,  83,  59,  56,  47,  11,  71,  30},
    { 48,  46,  47,  35,  20,  64,  27,  70,  55,  51,  45,  34,  31,  59,  12,  35},
    { 59,  19,  40,  22,  41,  29,  57,  24,  38,  54,  24,  37,  25,  26,  40,   2},
};

#define NO_COLOUR 16

/* A tile of the text's place: by ring row, and its column (0 to 29, the
 * nametable's 1 to 30). */
static unsigned place_of(unsigned row, unsigned column)
{
    return row * TILES + column;
}

/* A colour's index in a palette (1 to 3): its own, or that of the colour
 * whose NES colour looks nearest to it. */
static unsigned index_in(const uint8_t colours[3], unsigned colour)
{
    unsigned best = 0, far = ~0u;
    for (unsigned at = 0; at < 3; at++) {
        if (colours[at] == colour) {
            return at + 1;
        }
    }
    for (unsigned at = 0; at < 3; at++) {
        if (colours[at] != NO_COLOUR && colour_apart[colour][colours[at]] < far) {
            best = at;
            far = colour_apart[colour][colours[at]];
        }
    }
    return best + 1;
}

/* A shown row's pixels counted, by tile, as the colours are chosen by:
 * the page the text waiting will leave, when there is a look-ahead
 * (counted into *counts), or what is on the terminal now. */
typedef struct {
    uint8_t colour[NESP_TERM_TILE_COLUMNS][2];
    uint8_t count[NESP_TERM_TILE_COLUMNS][2];
} line_count_t;

static const line_count_t *to_choose_by(nesp_term_screen_t *screen, unsigned shown,
                                        line_count_t *counts)
{
    if (!screen->ahead_on) {
        const nesp_term_counted_t *kept = counted(screen, screen->console.at.shown + shown);
        memcpy(counts->colour, kept->colour, sizeof(counts->colour));
        memcpy(counts->count, kept->count, sizeof(counts->count));
        return counts;
    }
    group_t codes[NESP_TERM_GROUPS];
    uint8_t colours[NESP_TERM_COLUMNS];
    narrow_groups(screen->ahead_cells[shown], codes);
    for (unsigned column = 0; column < NESP_TERM_COLUMNS; column++) {
        colours[column] = screen->ahead_colours[shown][column] & 15;
    }
    count_line(screen_font(screen), codes, colours, counts->colour, counts->count);
    return counts;
}

/* Each place's lit pixels by colour, on the screen the console is to show. */
static void tally_places(nesp_term_screen_t *screen)
{
    const nesp_term_console_t *console = &screen->console;
    memset(screen->tally, 0, sizeof(screen->tally));
    memset(screen->present, 0, sizeof(screen->present));
    for (unsigned shown = 0; shown < NESP_TERM_ROWS; shown++) {
        uint32_t line = console->at.shown + shown;
        unsigned row = ring_row(line);
        line_count_t counts;
        const line_count_t *kept = to_choose_by(screen, shown, &counts);
        for (unsigned column = 0; column < TILES; column++) {
            unsigned place = place_of(row, column);
            for (unsigned side = 0; side < 2; side++) {
                unsigned count = kept->count[column][side];
                if (count == 0) {
                    continue;
                }
                unsigned colour = kept->colour[column][side];
                screen->tally[place][colour] = (uint8_t)(screen->tally[place][colour] + count);
                screen->present[place] |= (uint16_t)(1u << colour);
            }
        }
    }
}

/* A place's pixels a set of colours shows in their own colour. */
static unsigned right_of(const nesp_term_screen_t *screen, unsigned place, uint16_t set)
{
    unsigned sum = 0;
    for (unsigned bits = set & screen->present[place]; bits; bits &= bits - 1) {
        sum += screen->tally[place][__builtin_ctz(bits)];
    }
    return sum;
}

/* A palette's colours to be a set: those it keeps where they are, so that
 * places with them need not be drawn again, and the new in the room
 * left. */
static void place_colours(uint8_t colours[3], uint16_t set)
{
    for (unsigned at = 0; at < 3; at++) {
        if (colours[at] != NO_COLOUR && !(set & (1u << colours[at]))) {
            colours[at] = NO_COLOUR;
        }
    }
    for (unsigned colour = 0; colour < 16; colour++) {
        if (!(set & (1u << colour)) || colours[0] == colour || colours[1] == colour
            || colours[2] == colour) {
            continue;
        }
        for (unsigned at = 0; at < 3; at++) {
            if (colours[at] == NO_COLOUR) {
                colours[at] = (uint8_t)colour;
                break;
            }
        }
    }
}

#define NO_CANDIDATE 0xFF           /* a colour that is not a candidate */

/* The four palettes' sets of colours to be, from those they are: the
 * palette that gives least (none, if no place needs it) to the set that
 * would add the most, if that is more than twice what it gives, in up to
 * four rounds; a palette no place needs is kept until another set takes
 * it. The sets tried are every three of the colours on the screen, most
 * used first (the first of sets alike in what they show wins). */
static void choose_palettes(nesp_term_screen_t *screen, uint16_t sets[4])
{
    uint16_t *lit = screen->search_lit;
    unsigned places = 0;
    uint32_t used[16] = {0};
    for (unsigned place = 0; place < NESP_TERM_PLACES; place++) {
        if (screen->present[place] == 0) {
            continue;
        }
        lit[places++] = (uint16_t)place;
        for (unsigned bits = screen->present[place]; bits; bits &= bits - 1) {
            unsigned colour = (unsigned)__builtin_ctz(bits);
            used[colour] += screen->tally[place][colour];
        }
    }
    uint8_t top[CANDIDATE_COLOURS];
    unsigned count = 0;
    while (count < CANDIDATE_COLOURS) {
        unsigned most = NO_COLOUR;
        for (unsigned colour = 0; colour < 16; colour++) {
            if (used[colour] > 0 && (most == NO_COLOUR || used[colour] > used[most])) {
                most = colour;
            }
        }
        if (most == NO_COLOUR) {
            break;
        }
        top[count++] = (uint8_t)most;
        used[most] = 0;
    }
    uint8_t column_of[16];          /* each colour's candidate, NO_CANDIDATE if none */
    memset(column_of, NO_CANDIDATE, sizeof(column_of));
    for (unsigned at = 0; at < count; at++) {
        column_of[top[at]] = (uint8_t)at;
    }
    if (count == 0) {
        return;
    }
    /* Each place's pixels each palette shows right, kept as the rounds
     * change one palette at a time. */
    uint8_t (*shows)[4] = screen->search_shows;
    for (unsigned index = 0; index < places; index++) {
        for (unsigned at = 0; at < 4; at++) {
            shows[index][at] = (uint8_t)(sets[at] ? right_of(screen, lit[index], sets[at]) : 0);
        }
    }
    for (unsigned round = 0; round < 4; round++) {
        /* Over the screen, the pixels shown right with each place taking
         * its best of the four, and of all but each. */
        uint32_t all = 0;
        uint32_t but[4] = {0};
        for (unsigned index = 0; index < places; index++) {
            const uint8_t *right = shows[index];
            unsigned best = 0;
            for (unsigned at = 0; at < 4; at++) {
                best = right[at] > best ? right[at] : best;
            }
            all += best;
            for (unsigned skip = 0; skip < 4; skip++) {
                unsigned most = 0;
                for (unsigned at = 0; at < 4; at++) {
                    if (at != skip && right[at] > most) {
                        most = right[at];
                    }
                }
                but[skip] += most;
            }
        }
        unsigned weakest = 0;
        uint32_t weakest_gives = ~0u;
        for (unsigned at = 0; at < 4; at++) {
            uint32_t gives = sets[at] ? all - but[at] : 0;
            if (gives < weakest_gives) {
                weakest = at;
                weakest_gives = gives;
            }
        }
        uint32_t without = all - weakest_gives;
        /* The set that adds most to each place's best of the others. What a
         * set adds to a place depends only on which of the place's colours
         * it has, and a place has at most two (a tile's two sides): summed
         * over the places by candidate, and by pair of candidates, a set is
         * scored from those sums, not place by place. only[x]: what x adds
         * to places whose one candidate it is; alone[x][y]: x without y, to
         * places of both; both[x][y] (x < y): the two together. Each is
         * at most the screen's lit pixels, which 16 bits hold. */
        uint32_t only[CANDIDATE_COLOURS] = {0};
        uint16_t alone[CANDIDATE_COLOURS][CANDIDATE_COLOURS] = {{0}};
        uint16_t both[CANDIDATE_COLOURS][CANDIDATE_COLOURS] = {{0}};
        for (unsigned index = 0; index < places; index++) {
            unsigned place = lit[index];
            unsigned floor = 0;
            for (unsigned at = 0; at < 4; at++) {
                if (at != weakest && shows[index][at] > floor) {
                    floor = shows[index][at];
                }
            }
            unsigned have = 0, column[2], pixels[2];
            for (unsigned bits = screen->present[place]; bits; bits &= bits - 1) {
                unsigned colour = (unsigned)__builtin_ctz(bits);
                if (column_of[colour] != NO_CANDIDATE) {
                    column[have] = column_of[colour];
                    pixels[have] = screen->tally[place][colour];
                    have++;
                }
            }
            if (have == 1) {
                only[column[0]] += pixels[0] > floor ? pixels[0] - floor : 0;
            } else if (have == 2) {
                unsigned x = column[0], y = column[1], sum = pixels[0] + pixels[1];
                alone[x][y] = (uint16_t)(alone[x][y] + (pixels[0] > floor ? pixels[0] - floor : 0));
                alone[y][x] = (uint16_t)(alone[y][x] + (pixels[1] > floor ? pixels[1] - floor : 0));
                uint16_t *pair = &both[x < y ? x : y][x < y ? y : x];
                *pair = (uint16_t)(*pair + (sum > floor ? sum - floor : 0));
            }
        }
        uint32_t row[CANDIDATE_COLOURS];
        for (unsigned x = 0; x < count; x++) {
            row[x] = only[x];
            for (unsigned y = 0; y < count; y++) {
                row[x] += alone[x][y];
            }
        }
        /* The sets tried: every three of the candidates, in order (a, b,
         * c by column), or all of them if there are fewer. */
        uint32_t best = but[weakest];
        uint16_t set = 0;
        unsigned size = count < 3 ? count : 3;
        unsigned in[3] = {0, 1, 2};
        for (;;) {
            uint32_t right = but[weakest];
            for (unsigned i = 0; i < size; i++) {
                right += row[in[i]];
                for (unsigned j = 0; j < size; j++) {
                    if (j != i) {
                        right -= alone[in[i]][in[j]];
                    }
                }
                for (unsigned j = i + 1; j < size; j++) {
                    right += both[in[i]][in[j]];
                }
            }
            if (right > best) {
                best = right;
                set = 0;
                for (unsigned i = 0; i < size; i++) {
                    set |= (uint16_t)(1u << top[in[i]]);
                }
            }
            /* The next set: the last column that can move on, and those
             * after it just past it. */
            unsigned move = size;
            while (move > 0 && in[move - 1] == count - size + move - 1) {
                move--;
            }
            if (move == 0) {
                break;
            }
            in[move - 1]++;
            for (unsigned after = move; after < size; after++) {
                in[after] = in[after - 1] + 1;
            }
        }
        if (!set || set == sets[weakest] || best <= without
            || (weakest_gives > 0 && best - without <= 2 * weakest_gives + CHALLENGE_LEAST)) {
            break;
        }
        sets[weakest] = set;
        for (unsigned index = 0; index < places; index++) {
            shows[index][weakest] = (uint8_t)right_of(screen, lit[index], set);
        }
    }
}

static void put(nesp_term_screen_t *screen, uint8_t code);

/* The terminal's cursor and what is put with the text: what put changes
 * besides the cells and their colours. */
typedef struct {
    uint32_t top, clears, clear_top;
    uint8_t row, column, colour;
    bool lower, locked, reversed;
} text_state_t;

/* The terminal's text and state kept, or put back as kept. */
static void text_keep(nesp_term_screen_t *screen, text_state_t *state)
{
    *state = (text_state_t){screen->top,   screen->clears, screen->clear_top,
                            screen->row,   screen->column, screen->colour,
                            screen->lower, screen->locked, screen->reversed};
    memcpy(screen->ahead_keep_cells, screen->cells, sizeof(screen->cells));
    memcpy(screen->ahead_keep_colours, screen->colours, sizeof(screen->colours));
}

static void text_back(nesp_term_screen_t *screen, const text_state_t *state)
{
    screen->top = state->top;
    screen->clears = state->clears;
    screen->clear_top = state->clear_top;
    screen->row = state->row;
    screen->column = state->column;
    screen->colour = state->colour;
    screen->lower = state->lower;
    screen->locked = state->locked;
    screen->reversed = state->reversed;
    memcpy(screen->cells, screen->ahead_keep_cells, sizeof(screen->cells));
    memcpy(screen->colours, screen->ahead_keep_colours, sizeof(screen->colours));
}

/* The text waiting put on the terminal, up to `most` bytes or the first
 * that clears it, scrolls it or changes its character set: how many were
 * put before that one (*stopped), which has been put too. */
static size_t put_ahead(nesp_term_screen_t *screen, size_t most, bool *stopped)
{
    uint32_t top = screen->top, clears = screen->clears;
    bool lower = screen->lower;
    *stopped = false;
    for (size_t at = 0; at < most; at++) {
        put(screen, screen->waiting[(screen->waiting_from + at) % NESP_TERM_WAITING]);
        if (screen->top != top || screen->clears != clears || screen->lower != lower) {
            *stopped = true;
            return at;
        }
    }
    return most;
}

/* The look-ahead (nesp_term_screen_t's ahead_*), made again if what it
 * was made from has changed: the text waiting played over the
 * terminal's, which is then put back as it was. */
static void look_ahead(nesp_term_screen_t *screen)
{
    nesp_term_console_t *console = &screen->console;
    if (screen->menu_on || wide(screen) || screen->waiting_count == 0
        || console->at.shown != screen->top) {
        screen->ahead_on = false;
        screen->ahead_made = false;
        return;
    }
    /* The text waiting is put only by pump, so the page it leaves is the
     * same until one of these changes, or more comes after a look-ahead
     * that took it all. */
    uint32_t from[6] = {screen->top, console->at.shown, screen->clears, screen->wipes,
                        screen->lower, screen->emulation};
    uint32_t key = key_of(KEY_START, from, sizeof(from));
    if (screen->ahead_made && key == screen->ahead_key
        && (!screen->ahead_to_end || screen->ahead_fed == screen->fed)) {
        return;
    }
    text_state_t kept;
    text_keep(screen, &kept);
    bool stopped;
    size_t before_stop = put_ahead(screen, screen->waiting_count, &stopped);
    if (stopped) {
        /* Played again, to the byte before the one that went too far. */
        text_back(screen, &kept);
        bool again;
        put_ahead(screen, before_stop, &again);
    }
    for (unsigned shown = 0; shown < NESP_TERM_ROWS; shown++) {
        unsigned at = (screen->top + shown) % NESP_TERM_LINES;
        memcpy(screen->ahead_cells[shown], screen->cells[at], NESP_TERM_COLUMNS);
        memcpy(screen->ahead_colours[shown], screen->colours[at], NESP_TERM_COLUMNS);
    }
    text_back(screen, &kept);
    screen->ahead_on = true;
    screen->ahead_made = true;
    screen->ahead_key = key;
    screen->ahead_to_end = !stopped;
    screen->ahead_fed = screen->fed;
    uint8_t font = screen_font(screen);
    uint32_t view = key_of(KEY_START, screen->ahead_cells, sizeof(screen->ahead_cells));
    view = key_of(view, screen->ahead_colours, sizeof(screen->ahead_colours));
    view = key_of(view, &font, sizeof(font));
    screen->ahead_view_key = key_of(view, &console->at.shown, sizeof(console->at.shown));
}

/* The colours the console's screen is to have: the four palettes, each
 * three C64 colours (NO_COLOUR: none), and each place's palette. */
static void colours_wanted(nesp_term_screen_t *screen, uint8_t palettes[4][3],
                           uint8_t place_palettes[NESP_TERM_RING][TILES])
{
    const nesp_term_console_t *console = &screen->console;
    if (wide(screen)) {
        /* One colour: palette 0 the text's white alone, every place's. */
        memset(palettes, NO_COLOUR, 4 * 3);
        palettes[0][0] = FIRST_COLOUR;
        memset(place_palettes, 0, NESP_TERM_RING * TILES);
        screen->ahead_on = false;
        screen->ahead_made = false;
        screen->colour_key = 0;
        return;
    }
    uint32_t from = part_now();
    look_ahead(screen);
    part_done(MADE_AHEAD, from);
    from = part_now();
    uint32_t key = screen->ahead_on ? screen->ahead_view_key : counts_key(screen);
    part_done(MADE_COUNT, from);
    key = key_of(key, console->at.palettes, sizeof(console->at.palettes));
    key = key_of(key, console->at.place_palettes, sizeof(console->at.place_palettes));
    if (key == screen->colour_key) {
        memcpy(palettes, screen->colour_palettes, sizeof(screen->colour_palettes));
        memcpy(place_palettes, screen->colour_place_palettes,
               sizeof(screen->colour_place_palettes));
        return;
    }
    from = part_now();
    tally_places(screen);
    part_done(MADE_TALLY, from);
    memcpy(palettes, console->at.palettes, sizeof(console->at.palettes));
    uint16_t sets[4] = {0};
    for (unsigned at = 0; at < 4; at++) {
        for (unsigned place = 0; place < 3; place++) {
            if (palettes[at][place] != NO_COLOUR) {
                sets[at] |= (uint16_t)(1u << palettes[at][place]);
            }
        }
    }
    from = part_now();
    choose_palettes(screen, sets);
    part_done(MADE_SEARCH, from);
    for (unsigned index = 0; index < 4; index++) {
        place_colours(palettes[index], sets[index]);
    }
    from = part_now();
    /* Each place's palette: the one that shows most of its pixels right,
     * the one it has if none shows more; a place with nothing lit keeps
     * what it has. */
    memcpy(place_palettes, console->at.place_palettes, sizeof(console->at.place_palettes));
    for (unsigned place = 0; place < NESP_TERM_PLACES; place++) {
        if (screen->present[place] == 0) {
            continue;
        }
        uint8_t *own = &place_palettes[place / TILES][place % TILES];
        unsigned pick = *own;
        unsigned most = right_of(screen, place, sets[pick]);
        for (unsigned at = 0; at < 4; at++) {
            unsigned right = right_of(screen, place, sets[at]);
            if (right > most) {
                pick = at;
                most = right;
            }
        }
        *own = (uint8_t)pick;
    }
    part_done(MADE_PICK, from);
    screen->colour_key = key;
    memcpy(screen->colour_palettes, palettes, sizeof(screen->colour_palettes));
    memcpy(screen->colour_place_palettes, place_palettes, sizeof(screen->colour_place_palettes));
}

/* The console's colours brought to the screen's: palettes, then the
 * places' palettes that differ, by ExRAM runs. True once they are. */
static bool send_colours(nesp_term_screen_t *screen, batch_t *batch)
{
    nesp_term_console_t *console = &screen->console;
    uint8_t palettes[4][3];
    uint8_t place_palettes[NESP_TERM_RING][TILES];
    colours_wanted(screen, palettes, place_palettes);
    if (memcmp(palettes, console->at.palettes, sizeof(palettes)) != 0) {
        uint8_t entries[15];
        for (unsigned at = 0; at < 4; at++) {
            for (unsigned place = 0; place < 3; place++) {
                uint8_t colour = palettes[at][place];
                entries[4 * at + place] = colour == NO_COLOUR ? BACKGROUND : nes_colours[colour];
            }
            if (at < 3) {
                entries[4 * at + 3] = BACKGROUND;
            }
        }
        if (copy(batch, NESP_TERM_RUN_COPY, PALETTE + 1, entries, sizeof(entries))
            < sizeof(entries)) {
            return false;
        }
        memcpy(console->at.palettes, palettes, sizeof(palettes));
    }
    for (unsigned row = 0; row < NESP_TERM_RING; row++) {
        const uint8_t *want = place_palettes[row];
        uint8_t *has = console->at.place_palettes[row];
        unsigned at = 0;
        while (at < TILES) {
            if (want[at] == has[at]) {
                at++;
                continue;
            }
            unsigned end = at + 1;
            while (end < TILES && want[end] != has[end]) {
                end++;
            }
            if (!fits(batch, EXRAM_HEAD + 1, 0)) {
                return false;
            }
            size_t count = end - at;
            if (count > batch->room - batch->len - EXRAM_HEAD) {
                count = batch->room - batch->len - EXRAM_HEAD;
            }
            batch->out[batch->len++] = NESP_TERM_RUN_EXRAM;
            batch->out[batch->len++] = (uint8_t)row;
            batch->out[batch->len++] = (uint8_t)at;
            batch->out[batch->len++] = (uint8_t)count;
            for (unsigned column = at; column < at + count; column++) {
                batch->out[batch->len++] = (uint8_t)(page_of_row(row) | (unsigned)want[column] << 6);
                has[column] = want[column];
            }
            if (at + count < end) {
                return false;
            }
            at = end;
        }
    }
    return true;
}

/* --- tiles ------------------------------------------------------------------------ */

/* The text's tiles are the nesp32's to hand out, in each page: a place on
 * the screen names the tile with its picture, and places alike share one.
 * Tile 0 is the blank, and $FF the cursor's (of the sprites' page). */
#define FIRST_TILE 1
#define LAST_TILE 0xFE
#define TILE_BYTES 16

typedef struct {
    uint8_t picture[TILE_BYTES];    /* plane 0's 8 rows, then plane 1's */
    uint8_t how;                    /* TERM_HOW_*: how the console draws it */
} want_t;

static bool blank_picture(const uint8_t picture[TILE_BYTES])
{
    for (unsigned at = 0; at < TILE_BYTES; at++) {
        if (picture[at]) {
            return false;
        }
    }
    return true;
}

static bool shows(const nesp_term_console_t *console, unsigned page, uint8_t name,
                  const uint8_t picture[TILE_BYTES])
{
    if (name < FIRST_TILE) {
        return blank_picture(picture);
    }
    return memcmp(console->tiles[page][name].picture, picture, TILE_BYTES) == 0;
}

/* The tile with a picture in a page, whether any place names it or not
 * (one none names still has its picture): 0 for the blank, -1 for none. */
static int find_tile(const nesp_term_console_t *console, unsigned page,
                     const uint8_t picture[TILE_BYTES])
{
    if (blank_picture(picture)) {
        return 0;
    }
    for (unsigned name = FIRST_TILE; name <= LAST_TILE; name++) {
        if (memcmp(console->tiles[page][name].picture, picture, TILE_BYTES) == 0) {
            return (int)name;
        }
    }
    return -1;
}

static int free_tile(const nesp_term_console_t *console, unsigned page)
{
    for (unsigned name = FIRST_TILE; name <= LAST_TILE; name++) {
        if (console->tiles[page][name].uses == 0) {
            return (int)name;
        }
    }
    return -1;
}

/* Whether a place naming `name` can be brought to a picture: the page has
 * it, or has a tile free, or the place's own is its alone to draw again. */
static bool can_show(const nesp_term_console_t *console, unsigned page, uint8_t name,
                     const uint8_t picture[TILE_BYTES])
{
    return find_tile(console, page, picture) >= 0 || free_tile(console, page) >= 0
           || (name >= FIRST_TILE && console->tiles[page][name].uses == 1);
}

/* The source of the pages' stamps: each new one a number no page of any
 * console has had. */
static uint32_t page_stamps_made;

/* A page about to change: a stamp of its own. Every change to a tile goes
 * through use or unuse, or is made with one of them in its page. */
static void page_changes(nesp_term_console_t *console, unsigned page)
{
    console->page_stamps[page] = ++page_stamps_made;
}

static void use(nesp_term_console_t *console, unsigned page, uint8_t name)
{
    if (name >= FIRST_TILE) {
        page_changes(console, page);
        console->tiles[page][name].uses++;
    }
}

static void unuse(nesp_term_console_t *console, unsigned page, uint8_t name)
{
    if (name >= FIRST_TILE && console->tiles[page][name].uses > 0) {
        page_changes(console, page);
        console->tiles[page][name].uses--;
    }
}

/* A wide font's character's row, 3 pixels in bits 7 to 5, turned over or not. */
static uint8_t wide_row(uint8_t code, bool reversed, unsigned y)
{
    uint8_t bits = term_font_wide[code][y];
    return reversed ? (uint8_t)(bits ^ 0xE0) : bits;
}

/* Tile `part` (0 to 2) of a wide group: its characters joined as the
 * console joins them (tile 0 a | b >> 3 | c >> 6, tile 1 c << 2 | d >> 1 |
 * e >> 4 | f >> 7, tile 2 f << 1 | g >> 2 | h >> 5). */
static void wide_tile(const group_t codes, unsigned part, uint8_t rows[8])
{
    for (unsigned y = 0; y < 8; y++) {
        unsigned bits = 0;
        for (unsigned at = 0; at < NESP_TERM_CODES_WIDE; at++) {
            int first = 3 * (int)at - 8 * (int)part;    /* its first pixel in the tile */
            if (first <= -3 || first >= 8) {
                continue;
            }
            unsigned row = wide_row(codes[at], (codes[WIDE_REVERSED] >> at) & 1, y);
            bits |= first >= 0 ? row >> first : row << -first;
        }
        rows[y] = (uint8_t)bits;
    }
}

/* A wide line's tiles: each in one colour, palette 0's white (its plane
 * as the palette has it). */
static void wide_wants(const nesp_term_screen_t *screen, unsigned row,
                       group_t codes[NESP_TERM_GROUPS], want_t want[TILES])
{
    const nesp_term_console_t *console = &screen->console;
    const uint8_t *palette_colours = console->at.palettes[console->at.place_palettes[row][0]];
    unsigned on = index_in(palette_colours, FIRST_COLOUR);
    for (unsigned column = 0; column < TILES; column++) {
        uint8_t rows[8];
        wide_tile(codes[column / 3], column % 3, rows);
        want_t *tile = &want[column];
        for (unsigned y = 0; y < 8; y++) {
            tile->picture[y] = (on & 1) ? rows[y] : 0;
            tile->picture[8 + y] = (on & 2) ? rows[y] : 0;
        }
        tile->how = (uint8_t)(((on & 1) ? NESP_TERM_HOW_LEFT_0 : 0)
                              | ((on & 2) ? NESP_TERM_HOW_LEFT_1 : 0));
    }
}

/* Each tile of a line, as the console's palettes would have it in its
 * ring row. */
static void line_wants(const nesp_term_screen_t *screen, uint32_t line,
                       group_t codes[NESP_TERM_GROUPS], want_t want[TILES])
{
    const nesp_term_console_t *console = &screen->console;
    unsigned row = ring_row(line);
    uint8_t colours[NESP_TERM_COLUMNS];
    line_groups(screen, line, codes);
    if (console->at.font == NESP_TERM_FONT_WIDE) {
        wide_wants(screen, row, codes, want);
        return;
    }
    line_colours(screen, line, colours);
    for (unsigned column = 0; column < TILES; column++) {
        unsigned group = column / 3, part = column % 3;
        unsigned character = 4 * group + part;
        uint8_t left[8], right[8];
        halves(console->at.font, codes[group], part, left, right);
        const uint8_t *palette_colours = console->at.palettes[console->at.place_palettes[row][column]];
        unsigned on_left = index_in(palette_colours, colours[character]);
        unsigned on_right = index_in(palette_colours, colours[character + 1]);
        want_t *tile = &want[column];
        for (unsigned y = 0; y < 8; y++) {
            tile->picture[y] = (uint8_t)(((on_left & 1) ? left[y] : 0)
                                         | ((on_right & 1) ? right[y] : 0));
            tile->picture[8 + y] = (uint8_t)(((on_left & 2) ? left[y] : 0)
                                             | ((on_right & 2) ? right[y] : 0));
        }
        tile->how = (uint8_t)(((on_left & 1) ? NESP_TERM_HOW_LEFT_0 : 0)
                              | ((on_left & 2) ? NESP_TERM_HOW_LEFT_1 : 0)
                              | ((on_right & 1) ? NESP_TERM_HOW_RIGHT_0 : 0)
                              | ((on_right & 2) ? NESP_TERM_HOW_RIGHT_1 : 0));
    }
}

/* A group's places to show their pictures: the tiles the page has with
 * them are held (used) at once, so that none is drawn over for another of
 * its places; into found[] (-1: none, it is drawn, or -2: it shows its
 * picture already). The work it takes: 1 for its names and 1 for each tile
 * it may draw. */
static unsigned hold_group(nesp_term_console_t *console, unsigned page, const uint8_t names[TILES],
                           const want_t want[TILES], unsigned group, int found[3])
{
    unsigned work = 1;
    for (unsigned part = 0; part < 3; part++) {
        unsigned column = 3 * group + part;
        if (shows(console, page, names[column], want[column].picture)) {
            found[part] = -2;
            continue;
        }
        found[part] = find_tile(console, page, want[column].picture);
        if (found[part] < 0) {
            work++;
        } else {
            use(console, page, (uint8_t)found[part]);
        }
    }
    return work;
}

static void let_go(nesp_term_console_t *console, unsigned page, const int found[3])
{
    for (unsigned part = 0; part < 3; part++) {
        if (found[part] >= 0) {
            unuse(console, page, (uint8_t)found[part]);
        }
    }
}

/* A place to show its picture, as hold_group found: its name, and how the
 * console draws it (0: not at all). */
static void name_place(nesp_term_screen_t *screen, unsigned page, uint8_t *name,
                       const want_t *want, int found, uint8_t *how)
{
    nesp_term_console_t *console = &screen->console;
    *how = 0;
    if (found == -2) {
        return;
    }
    if (found < 0) {
        /* Another place of the group may have drawn it just now. */
        found = find_tile(console, page, want->picture);
        if (found >= 0) {
            use(console, page, (uint8_t)found);
        }
    }
    unuse(console, page, *name);
    if (found < 0) {
        found = free_tile(console, page);
        if (found < 0) {
            /* No tile left: it shows what it did. A page has more tiles
             * than its places and the most sprites, so this is a fault. */
            use(console, page, *name);
            screen->tiles_short++;
            return;
        }
        use(console, page, (uint8_t)found);
        memcpy(console->tiles[page][found].picture, want->picture, TILE_BYTES);
        *how = (uint8_t)(want->how | NESP_TERM_HOW_DRAW);
    }
    *name = (uint8_t)found;
}

/* A key of what a line's tiles are drawn from, in its ring row. */
static uint32_t line_key(nesp_term_screen_t *screen, uint32_t line)
{
    const nesp_term_console_t *console = &screen->console;
    unsigned row = ring_row(line);
    uint32_t stamp = counted(screen, line)->stamp;
    uint8_t more[4] = {console->at.font, (uint8_t)row, 0, 0};
    uint32_t key = key_of(KEY_START, &stamp, sizeof(stamp));
    key = key_of(key, more, sizeof(more));
    key = key_of(key, console->at.palettes, sizeof(console->at.palettes));
    return key_of(key, console->at.place_palettes[row], TILES);
}

/* Bring a line's tiles to what it wants, in its ring row's page. Groups
 * left to right, as far as the batch goes. True if all of them are
 * done. */
static bool send_tiles(nesp_term_screen_t *screen, batch_t *batch, uint32_t line, uint32_t *done)
{
    nesp_term_console_t *console = &screen->console;
    unsigned row = ring_row(line);
    unsigned page = page_of_row(row);
    uint8_t *names = console->names[row];
    uint32_t key = line_key(screen, line);
    if (*done == key) {
        return true;
    }
    uint32_t short_before = screen->tiles_short;
    group_t codes[NESP_TERM_GROUPS];
    want_t want[TILES];
    line_wants(screen, line, codes, want);
    bool wide_font = console->at.font == NESP_TERM_FONT_WIDE;
    size_t group_bytes = wide_font ? NESP_TERM_GROUP_WIDE_BYTES : NESP_TERM_GROUP_BYTES;
    size_t codes_bytes = wide_font ? NESP_TERM_CODES_WIDE + 1 : NESP_TERM_CODES;
    bool need[NESP_TERM_GROUPS];
    for (unsigned group = 0; group < NESP_TERM_GROUPS; group++) {
        need[group] = false;
        for (unsigned column = 3 * group; column < 3 * group + 3; column++) {
            need[group] |= !shows(console, page, names[column], want[column].picture)
                           && can_show(console, page, names[column], want[column].picture);
        }
    }
    bool clear[NESP_TERM_GROUPS];   /* all its places want the blank */
    for (unsigned group = 0; group < NESP_TERM_GROUPS; group++) {
        clear[group] = true;
        for (unsigned column = 3 * group; column < 3 * group + 3; column++) {
            clear[group] &= blank_picture(want[column].picture);
        }
    }
    unsigned group = 0;
    while (group < NESP_TERM_GROUPS) {
        if (!need[group]) {
            group++;
            continue;
        }
        if (clear[group]) {
            unsigned end = group + 1;
            while (end < NESP_TERM_GROUPS && clear[end]) {
                end++;
            }
            while (end > group + 1 && !need[end - 1]) {
                end--;
            }
            unsigned count = 3 * (end - group);
            if (!fill(batch, (uint16_t)(NAMES + 32 * row + 1 + 3 * group), (uint8_t)count, 0)) {
                return false;
            }
            for (unsigned column = 3 * group; column < 3 * end; column++) {
                unuse(console, page, names[column]);
                names[column] = 0;
            }
            group = end;
            continue;
        }
        if (!fits(batch, GROUP_HEAD + group_bytes, 1)) {
            return false;
        }
        uint8_t *count = batch->out + batch->len + 3;
        batch->out[batch->len++] = NESP_TERM_RUN_GROUP;
        batch->out[batch->len++] = (uint8_t)row;
        batch->out[batch->len++] = (uint8_t)group;
        batch->out[batch->len++] = 0;
        while (group < NESP_TERM_GROUPS && need[group] && !clear[group]) {
            int found[3];
            unsigned work = hold_group(console, page, names, want, group, found);
            if (!fits(batch, group_bytes, work)) {
                let_go(console, page, found);
                if (*count == 0) {
                    batch->len -= GROUP_HEAD;   /* not even one: no run */
                }
                return false;
            }
            memcpy(batch->out + batch->len, codes[group], codes_bytes);
            batch->len += codes_bytes;
            for (unsigned part = 0; part < 3; part++) {
                unsigned column = 3 * group + part;
                uint8_t how;
                name_place(screen, page, &names[column], &want[column], found[part], &how);
                batch->out[batch->len++] = names[column];
                batch->out[batch->len++] = how;
            }
            batch->work -= work;
            (*count)++;
            group++;
        }
    }
    /* Whole, unless some place found no tile: then it is looked at again. */
    *done = screen->tiles_short == short_before ? key : 0;
    return true;
}

/* Bring a line of the text on the console's screen, at row `shown` of the
 * text, to the terminal's. True if it is there. */
static bool send_line(nesp_term_screen_t *screen, batch_t *batch, unsigned shown)
{
    nesp_term_console_t *console = &screen->console;
    uint32_t line = console->at.shown + shown;
    unsigned row = ring_row(line);
    if (line == screen->top + screen->row && !screen->menu_on) {
        if (console->done[row] == line_key(screen, line)) {
            return true;
        }
        if (screen->frame - console->at.typing_drawn < TYPING_EVERY) {
            screen->typing_waits = true;    /* not now: the batch is not the last */
            return true;
        }
        console->at.typing_drawn = screen->frame;
    }
    return send_tiles(screen, batch, line, &console->done[row]);
}

static void step_sprites(nesp_term_console_t *console);

/* The console's screen one line on: the row leaving the top has its names
 * cleared, and the scroll moves. True if it moved. */
static bool send_step(nesp_term_screen_t *screen, batch_t *batch)
{
    nesp_term_console_t *console = &screen->console;
    if (!fits(batch, 2, NESP_TERM_WORK_STEP)) {
        return false;
    }
    unsigned leaving = ring_row(console->at.shown);
    for (unsigned column = 0; column < TILES; column++) {
        unuse(console, page_of_row(leaving), console->names[leaving][column]);
    }
    memset(console->names[leaving], 0, TILES);
    console->done[leaving] = 0;
    console->at.shown++;
    console->at.scroll = (uint8_t)(console->at.shown % NESP_TERM_RING);
    step_sprites(console);
    batch->out[batch->len++] = NESP_TERM_RUN_STEP;
    batch->out[batch->len++] = console->at.scroll;
    batch->work -= NESP_TERM_WORK_STEP;
    return true;
}

/* --- colour sprites -------------------------------------------------------------- */

/* A tile of the text in colours its place's palette lacks gets a sprite
 * over it, in a sprite palette that has them: its pixels of those colours,
 * in front. The four sprite palettes are chosen as the background's are,
 * from the pixels the background's palettes leave wrong, and held the same
 * way; then the tiles that gain most have one, the ones that have one
 * already first, up to TERM_SPRITES_A_ROW a row of text and TERM_SPRITES in
 * all. A sprite's tile is the sprites' page's, drawn by a group run of only
 * that tile, and is had only while the page keeps SPRITE_RESERVE free for
 * its rows' text. The console moves the sprites up with each step, as this
 * does. */
#define SPRITE_RESERVE 64           /* the sprites' page's tiles left for its rows' text */
#define SPRITE_LEAST 4              /* pixels a sprite must show right */
#define SPRITE_COLOURS 8            /* the most-wrong colours sprite palettes are made of */
#define SPRITE_COLUMNS (SPRITE_COLOURS + 1)     /* and the cursor's white, fixed */
#define HIDDEN 0xFF
#define SPRITE_TOP (8 * NESP_TERM_TOP - 1)  /* the first row of text's sprites' Y */
#define SPRITE_BYTES 6              /* a sprite run */

static uint8_t sprite_y(unsigned shown)
{
    return (uint8_t)(8 * (NESP_TERM_TOP + shown) - 1);
}

/* Whether a sprite palette's place is fixed: the first's third is the
 * cursor's white. */
static bool sprite_place_fixed(unsigned at, unsigned place)
{
    return at == 0 && place == 2;
}

static uint16_t sprite_fixed_set(unsigned at)
{
    return at == 0 ? (uint16_t)(1u << FIRST_COLOUR) : 0;
}

static unsigned sprite_room(unsigned at)
{
    return at == 0 ? 2 : 3;
}

static uint16_t set_of(const uint8_t colours[3])
{
    uint16_t set = 0;
    for (unsigned place = 0; place < 3; place++) {
        if (colours[place] != NO_COLOUR) {
            set |= (uint16_t)(1u << colours[place]);
        }
    }
    return set;
}

/* Each shown tile's pixels its place's palette (the console's) lacks. */
static void tally_residues(nesp_term_screen_t *screen)
{
    const nesp_term_console_t *console = &screen->console;
    memset(screen->residue_count, 0, sizeof(screen->residue_count));
    for (unsigned shown = 0; shown < NESP_TERM_ROWS; shown++) {
        uint32_t line = console->at.shown + shown;
        unsigned row = ring_row(line);
        line_count_t counts;
        const line_count_t *kept = to_choose_by(screen, shown, &counts);
        for (unsigned column = 0; column < TILES; column++) {
            uint16_t has = set_of(console->at.palettes[console->at.place_palettes[row][column]]);
            for (unsigned side = 0; side < 2; side++) {
                unsigned colour = kept->colour[column][side];
                if (kept->count[column][side] && !(has & (1u << colour))) {
                    screen->residue_colour[shown][column][side] = (uint8_t)colour;
                    screen->residue_count[shown][column][side] = kept->count[column][side];
                }
            }
        }
    }
}

/* A tile's wrong pixels a set of colours shows right. */
static unsigned residue_in(const nesp_term_screen_t *screen, unsigned shown, unsigned column,
                           uint16_t set)
{
    unsigned sum = 0;
    for (unsigned side = 0; side < 2; side++) {
        if (screen->residue_count[shown][column][side]
            && (set & (1u << screen->residue_colour[shown][column][side]))) {
            sum += screen->residue_count[shown][column][side];
        }
    }
    return sum;
}

/* Whether a sprite shows in a sprite palette: one that does is not
 * changed, which would change the colour of what it shows. */
static bool sprite_palette_used(const nesp_term_console_t *console, unsigned at)
{
    for (unsigned slot = 0; slot < NESP_TERM_SPRITES; slot++) {
        if (console->sprites[slot][0] != HIDDEN && (console->sprites[slot][2] & 3) == at) {
            return true;
        }
    }
    return false;
}

/* The sprite palettes: term.c's rule for the background's, on the wrong
 * pixels, each tile its best (no limit to a row here). */
static void choose_sprite_palettes(nesp_term_screen_t *screen, uint16_t sets[4])
{
    uint16_t *lit = screen->sprite_lit;
    uint16_t (*side_set)[2] = screen->sprite_side_set;
    uint8_t (*side_count)[2] = screen->sprite_side_count;
    unsigned count = 0;
    uint32_t used[16] = {0};
    for (unsigned shown = 0; shown < NESP_TERM_ROWS; shown++) {
        for (unsigned column = 0; column < TILES; column++) {
            bool any = false;
            for (unsigned side = 0; side < 2; side++) {
                unsigned many = screen->residue_count[shown][column][side];
                unsigned colour = screen->residue_colour[shown][column][side];
                side_set[count][side] = many ? (uint16_t)(1u << colour) : 0;
                side_count[count][side] = (uint8_t)many;
                if (many) {
                    used[colour] += many;
                    any = true;
                }
            }
            if (any) {
                lit[count++] = (uint16_t)(shown * TILES + column);
            }
        }
    }
    if (count == 0) {
        return;
    }
    uint8_t top[SPRITE_COLOURS];
    unsigned colours = 0;
    while (colours < SPRITE_COLOURS) {
        unsigned most = NO_COLOUR;
        for (unsigned colour = 0; colour < 16; colour++) {
            if (used[colour] > 0 && (most == NO_COLOUR || used[colour] > used[most])) {
                most = colour;
            }
        }
        if (most == NO_COLOUR) {
            break;
        }
        top[colours++] = (uint8_t)most;
        used[most] = 0;
    }
    /* Each colour a set may have by column: the candidates, then the
     * fixed colours that are not. */
    uint8_t column_of[16], colour_at[SPRITE_COLUMNS];
    memset(column_of, NO_CANDIDATE, sizeof(column_of));
    unsigned columns = 0;
    for (unsigned at = 0; at < colours; at++) {
        column_of[top[at]] = (uint8_t)columns;
        colour_at[columns++] = top[at];
    }
    for (unsigned at = 0; at < 4; at++) {
        for (unsigned bits = sprite_fixed_set(at); bits; bits &= bits - 1) {
            unsigned colour = (unsigned)__builtin_ctz(bits);
            if (column_of[colour] == NO_CANDIDATE) {
                column_of[colour] = (uint8_t)columns;
                colour_at[columns++] = (uint8_t)colour;
            }
        }
    }
/* A listed tile's wrong pixels a set of colours shows right. */
#define SIDES_IN(index, set)                                                        \
    ((((set) & side_set[index][0]) ? side_count[index][0] : 0u)                     \
     + (((set) & side_set[index][1]) ? side_count[index][1] : 0u))
    uint16_t *base = screen->sprite_base;
    for (unsigned round = 0; round < 4; round++) {
        /* Each tile's best of all four, and what each set gives; and each
         * tile's best of all but the weakest. */
        uint32_t gives[4] = {0};
        for (unsigned index = 0; index < count; index++) {
            unsigned best = 0, second = 0, who = 4;
            for (unsigned at = 0; at < 4; at++) {
                unsigned right = sets[at] ? SIDES_IN(index, sets[at]) : 0;
                if (right > best) {
                    second = best;
                    best = right;
                    who = at;
                } else if (right > second) {
                    second = right;
                }
            }
            if (who < 4) {
                gives[who] += best - second;
            }
        }
        unsigned weakest = 0;
        for (unsigned at = 1; at < 4; at++) {
            if (gives[at] < gives[weakest]) {
                weakest = at;
            }
        }
        uint32_t without = 0;
        for (unsigned index = 0; index < count; index++) {
            unsigned most = 0;
            for (unsigned at = 0; at < 4; at++) {
                if (at != weakest && sets[at]) {
                    unsigned right = SIDES_IN(index, sets[at]);
                    most = right > most ? right : most;
                }
            }
            base[index] = (uint16_t)most;
            without += most;
        }
        /* What a set adds to each tile's best of the others, summed by
         * colour and pair of colours as the background's search does (a
         * tile's two sides, at most two colours): only[x] what x adds to
         * tiles of x alone, alone[x][y] x without y to tiles of both,
         * both[x][y] (x < y) the two together; by column. */
        uint32_t only[SPRITE_COLUMNS] = {0};
        uint32_t alone[SPRITE_COLUMNS][SPRITE_COLUMNS] = {{0}};
        uint32_t both[SPRITE_COLUMNS][SPRITE_COLUMNS] = {{0}};
        for (unsigned index = 0; index < count; index++) {
            unsigned floor = base[index], have = 0, column[2], pixels[2];
            for (unsigned side = 0; side < 2; side++) {
                if (!side_count[index][side]) {
                    continue;
                }
                unsigned at = column_of[__builtin_ctz(side_set[index][side])];
                if (at == NO_CANDIDATE) {
                    continue;
                }
                if (have == 1 && column[0] == at) {
                    pixels[0] += side_count[index][side];
                    continue;
                }
                column[have] = at;
                pixels[have] = side_count[index][side];
                have++;
            }
            if (have == 1) {
                only[column[0]] += pixels[0] > floor ? pixels[0] - floor : 0;
            } else if (have == 2) {
                unsigned x = column[0], y = column[1], sum = pixels[0] + pixels[1];
                alone[x][y] += pixels[0] > floor ? pixels[0] - floor : 0;
                alone[y][x] += pixels[1] > floor ? pixels[1] - floor : 0;
                both[x < y ? x : y][x < y ? y : x] += sum > floor ? sum - floor : 0;
            }
        }
        uint32_t row[SPRITE_COLUMNS];
        for (unsigned x = 0; x < columns; x++) {
            row[x] = only[x];
            for (unsigned y = 0; y < columns; y++) {
                row[x] += alone[x][y];
            }
        }
        /* The candidates for the weakest: its fixed colours and up to its
         * room of the most-wrong. */
        uint16_t fixed = sprite_fixed_set(weakest);
        unsigned room = sprite_room(weakest);
        uint16_t best_set = 0;
        uint32_t best = without;
        unsigned size = colours < room ? colours : room;
        for (unsigned bits = 1; bits < (1u << colours); bits++) {
            if ((unsigned)__builtin_popcount(bits) != size) {
                continue;
            }
            uint16_t set = fixed;
            for (unsigned at = 0; at < colours; at++) {
                if (bits & (1u << at)) {
                    set |= (uint16_t)(1u << top[at]);
                }
            }
            unsigned in[4], members = 0;      /* the set's columns, in order */
            for (unsigned at = 0; at < columns; at++) {
                if (set & (1u << colour_at[at])) {
                    in[members++] = at;
                }
            }
            uint32_t right = without;
            for (unsigned i = 0; i < members; i++) {
                right += row[in[i]];
                for (unsigned j = 0; j < members; j++) {
                    if (j != i) {
                        right -= alone[in[i]][in[j]];
                    }
                }
                for (unsigned j = i + 1; j < members; j++) {
                    right += both[in[i]][in[j]];
                }
            }
#ifdef TERM_SEARCH_CHECK
            uint32_t old = 0;
            for (unsigned index = 0; index < count; index++) {
                unsigned own = SIDES_IN(index, set);
                old += own > base[index] ? own : base[index];
            }
            if (old != right) {
                fprintf(stderr, "sprite search: set %04X scored %u, was %u\n", set,
                        (unsigned)right, (unsigned)old);
                abort();
            }
#endif
            if (right > best) {
                best = right;
                best_set = set;
            }
        }
        if (!best_set || best_set == sets[weakest] || best <= without
            || (gives[weakest] > 0 && best - without <= 2 * gives[weakest] + CHALLENGE_LEAST)
            || sprite_palette_used(&screen->console, weakest)) {
            break;
        }
        sets[weakest] = best_set;
    }
#undef SIDES_IN
}

/* A sprite palette's places to be a set, those it keeps where they are,
 * its fixed places as they are. */
static void place_sprite_colours(uint8_t colours[3], unsigned at, uint16_t set)
{
    for (unsigned place = 0; place < 3; place++) {
        if (!sprite_place_fixed(at, place) && colours[place] != NO_COLOUR
            && !(set & (1u << colours[place]))) {
            colours[place] = NO_COLOUR;
        }
    }
    for (unsigned colour = 0; colour < 16; colour++) {
        if (!(set & (1u << colour)) || colours[0] == colour || colours[1] == colour
            || colours[2] == colour) {
            continue;
        }
        for (unsigned place = 0; place < 3; place++) {
            if (!sprite_place_fixed(at, place) && colours[place] == NO_COLOUR) {
                colours[place] = (uint8_t)colour;
                break;
            }
        }
    }
}

typedef struct {
    uint16_t score;
    uint8_t shown;
    uint8_t column;
    uint8_t palette;
} sprite_pick_t;

static int by_score(const void *a, const void *b)
{
    const sprite_pick_t *x = a, *y = b;
    return (int)y->score - (int)x->score;
}

/* The sprite palettes the console is to have, and the sprite each shown
 * tile is to have (screen->sprite_want). */
static void plan_sprites(nesp_term_screen_t *screen)
{
    nesp_term_console_t *console = &screen->console;
    if (wide(screen)) {
        memset(screen->sprite_want, 0, sizeof(screen->sprite_want));
        screen->sprite_key = 0;
        return;
    }
    /* Planned from the look-ahead as the background's colours are (made
     * by send_colours, before), so that a tile that will want a sprite has
     * it before it is drawn. */
    uint32_t key = screen->ahead_on ? screen->ahead_view_key : counts_key(screen);
    key = key_of(key, console->at.palettes, sizeof(console->at.palettes));
    key = key_of(key, console->at.place_palettes, sizeof(console->at.place_palettes));
    key = key_of(key, console->at.sprite_palettes, sizeof(console->at.sprite_palettes));
    if (key != screen->sprite_key) {
        tally_residues(screen);
        uint16_t sets[4];
        for (unsigned at = 0; at < 4; at++) {
            sets[at] = (uint16_t)(set_of(console->at.sprite_palettes[at]) | sprite_fixed_set(at));
        }
        choose_sprite_palettes(screen, sets);
        memcpy(screen->sprite_palettes, console->at.sprite_palettes,
               sizeof(screen->sprite_palettes));
        for (unsigned at = 0; at < 4; at++) {
            place_sprite_colours(screen->sprite_palettes[at], at, sets[at]);
        }
        screen->sprite_key = key;
    }
    /* The tiles that have a sprite now, by place. */
    uint8_t now[NESP_TERM_ROWS][TILES];
    memset(now, 0, sizeof(now));
    for (unsigned slot = 0; slot < NESP_TERM_SPRITES; slot++) {
        const uint8_t *sprite = console->sprites[slot];
        if (sprite[0] == HIDDEN) {
            continue;
        }
        unsigned shown = (unsigned)(sprite[0] + 1) / 8 - NESP_TERM_TOP;
        unsigned column = (unsigned)(sprite[3] - 8) / 8;
        if (shown < NESP_TERM_ROWS && column < TILES) {
            now[shown][column] = (uint8_t)((sprite[2] & 3) + 1);
        }
    }
    _Static_assert(sizeof(sprite_pick_t) == sizeof(screen->sprite_picks[0]), "a pick's room");
    sprite_pick_t *picks = (sprite_pick_t *)(void *)screen->sprite_picks;
    unsigned count = 0;
    for (unsigned shown = 0; shown < NESP_TERM_ROWS; shown++) {
        for (unsigned column = 0; column < TILES; column++) {
            if (!screen->residue_count[shown][column][0] && !screen->residue_count[shown][column][1]) {
                continue;
            }
            unsigned best = 0, pick = 0;
            for (unsigned at = 0; at < 4; at++) {
                unsigned right = residue_in(screen, shown, column, set_of(screen->sprite_palettes[at]));
                if (right > best || (right == best && right && now[shown][column] == at + 1)) {
                    best = right;
                    pick = at;
                }
            }
            if (best < SPRITE_LEAST) {
                continue;
            }
            unsigned score = best * (now[shown][column] == pick + 1 ? 2 : 1);
            picks[count++] = (sprite_pick_t){(uint16_t)score, (uint8_t)shown, (uint8_t)column,
                                             (uint8_t)pick};
        }
    }
    qsort(picks, count, sizeof(picks[0]), by_score);
    memset(screen->sprite_want, 0, sizeof(screen->sprite_want));
    uint8_t in_row[NESP_TERM_ROWS] = {0};
    unsigned taken = 0;
    for (unsigned index = 0; index < count && taken < NESP_TERM_SPRITES; index++) {
        const sprite_pick_t *pick = &picks[index];
        if (in_row[pick->shown] >= NESP_TERM_SPRITES_A_ROW) {
            continue;
        }
        in_row[pick->shown]++;
        taken++;
        screen->sprite_want[pick->shown][pick->column] = (uint8_t)(pick->palette + 1);
    }
}

static bool send_sprite_palettes(nesp_term_screen_t *screen, batch_t *batch)
{
    nesp_term_console_t *console = &screen->console;
    if (memcmp(screen->sprite_palettes, console->at.sprite_palettes,
               sizeof(screen->sprite_palettes)) == 0) {
        return true;
    }
    uint8_t entries[15];
    for (unsigned at = 0; at < 4; at++) {
        for (unsigned place = 0; place < 3; place++) {
            uint8_t colour = screen->sprite_palettes[at][place];
            entries[4 * at + place] = colour == NO_COLOUR ? BACKGROUND : nes_colours[colour];
        }
        if (at < 3) {
            entries[4 * at + 3] = BACKGROUND;   /* $3F14 and on: the background's 0s, unused */
        }
    }
    if (copy(batch, NESP_TERM_RUN_COPY, PALETTE + 0x11, entries, sizeof(entries))
        < sizeof(entries)) {
        return false;
    }
    memcpy(console->at.sprite_palettes, screen->sprite_palettes, sizeof(screen->sprite_palettes));
    return true;
}

/* A sprite's picture over a shown tile, in a sprite palette: the tile's
 * characters' pixels in its colours, at their places; and how a group
 * draws it. */
static void sprite_picture(const nesp_term_screen_t *screen, unsigned shown, unsigned column,
                           unsigned which, uint8_t picture[TILE_BYTES], uint8_t *how)
{
    const nesp_term_console_t *console = &screen->console;
    uint32_t line = console->at.shown + shown;
    group_t codes[NESP_TERM_GROUPS];
    uint8_t colours[NESP_TERM_COLUMNS];
    line_groups(screen, line, codes);
    line_colours(screen, line, colours);
    unsigned group = column / 3, part = column % 3;
    uint8_t left[8], right[8];
    halves(console->at.font, codes[group], part, left, right);
    unsigned places[2] = {0, 0};
    for (unsigned side = 0; side < 2; side++) {
        if (!screen->residue_count[shown][column][side]) {
            continue;
        }
        unsigned colour = colours[4 * group + part + side];
        for (unsigned place = 0; place < 3; place++) {
            if (console->at.sprite_palettes[which][place] == colour) {
                places[side] = place + 1;
            }
        }
    }
    for (unsigned y = 0; y < 8; y++) {
        picture[y] = (uint8_t)(((places[0] & 1) ? left[y] : 0) | ((places[1] & 1) ? right[y] : 0));
        picture[8 + y] = (uint8_t)(((places[0] & 2) ? left[y] : 0)
                                   | ((places[1] & 2) ? right[y] : 0));
    }
    *how = (uint8_t)(((places[0] & 1) ? NESP_TERM_HOW_LEFT_0 : 0)
                     | ((places[0] & 2) ? NESP_TERM_HOW_LEFT_1 : 0)
                     | ((places[1] & 1) ? NESP_TERM_HOW_RIGHT_0 : 0)
                     | ((places[1] & 2) ? NESP_TERM_HOW_RIGHT_1 : 0));
}

static unsigned free_tiles(const nesp_term_console_t *console, unsigned page)
{
    unsigned count = 0;
    for (unsigned name = FIRST_TILE; name <= LAST_TILE; name++) {
        count += console->tiles[page][name].uses == 0;
    }
    return count;
}

static void sprite_run(batch_t *batch, unsigned slot, const uint8_t oam[4])
{
    batch->out[batch->len++] = NESP_TERM_RUN_SPRITE;
    batch->out[batch->len++] = (uint8_t)(NESP_TERM_SPRITE_FIRST + slot);
    memcpy(batch->out + batch->len, oam, 4);
    batch->len += 4;
}

/* Bring a shown row's sprites to what plan_sprites wants. True if they
 * are, or as near as the sprites' page's tiles let them be. A tile already
 * drawn gains no sprite but in place of one it had: one put over its
 * pixels would change their colour (the nearest, then their own). */
static bool send_sprite_row(nesp_term_screen_t *screen, batch_t *batch, unsigned shown)
{
    nesp_term_console_t *console = &screen->console;
    uint8_t y = sprite_y(shown);
    uint32_t line = console->at.shown + shown;
    unsigned row = ring_row(line);
    unsigned page = page_of_row(row);
    uint32_t stamp = counted(screen, line)->stamp;
    uint32_t row_key = key_of(KEY_START, &stamp, sizeof(stamp));
    row_key = key_of(row_key, &y, sizeof(y));
    row_key = key_of(row_key, &console->at.font, sizeof(console->at.font));
    row_key = key_of(row_key, screen->sprite_want[shown], TILES);
    row_key = key_of(row_key, console->at.sprite_palettes, sizeof(console->at.sprite_palettes));
    bool same = console->sprites_done[row] == row_key;
    bool whole = console->done[row] == line_key(screen, line);
    bool kept[TILES] = {false};
    bool had[TILES] = {false};
    for (unsigned slot = 0; slot < NESP_TERM_SPRITES; slot++) {
        uint8_t *sprite = console->sprites[slot];
        if (sprite[0] != y) {
            continue;
        }
        unsigned column = (unsigned)(sprite[3] - 8) / 8;
        unsigned which = sprite[2] & 3;
        if (column < TILES) {
            had[column] = true;
        }
        if (column < TILES && screen->sprite_want[shown][column] == which + 1 && !kept[column]) {
            if (same) {
                kept[column] = true;    /* nothing of it has changed since it was looked at */
                continue;
            }
            uint8_t picture[TILE_BYTES], how;
            sprite_picture(screen, shown, column, which, picture, &how);
            if (shows(console, NESP_TERM_SPRITE_PAGE, sprite[1], picture)) {
                kept[column] = true;
                continue;
            }
        }
        if (!fits(batch, SPRITE_BYTES, 0)) {
            return false;
        }
        static const uint8_t hidden[4] = {HIDDEN, 0, 0, 0};
        sprite_run(batch, slot, hidden);
        unuse(console, NESP_TERM_SPRITE_PAGE, sprite[1]);
        memcpy(sprite, hidden, 4);
    }
    bool drawn_known = false;
    bool drawn[TILES];
    for (unsigned column = 0; column < TILES; column++) {
        unsigned want = screen->sprite_want[shown][column];
        if (!want || kept[column] || (whole && !had[column])) {
            continue;
        }
        if (!had[column]) {
            if (!drawn_known) {
                group_t codes[NESP_TERM_GROUPS];
                want_t places[TILES];
                line_wants(screen, line, codes, places);
                const uint8_t *names = console->names[ring_row(line)];
                for (unsigned at = 0; at < TILES; at++) {
                    drawn[at] = shows(console, page, names[at], places[at].picture)
                                && !blank_picture(places[at].picture);
                }
                drawn_known = true;
            }
            if (drawn[column]) {
                continue;
            }
        }
        unsigned slot = 0;
        while (slot < NESP_TERM_SPRITES && console->sprites[slot][0] != HIDDEN) {
            slot++;
        }
        if (slot == NESP_TERM_SPRITES) {
            return true;
        }
        uint8_t picture[TILE_BYTES], how;
        sprite_picture(screen, shown, column, want - 1, picture, &how);
        int tile = find_tile(console, NESP_TERM_SPRITE_PAGE, picture);
        bool draw = tile < 0;
        if (draw) {
            if (free_tiles(console, NESP_TERM_SPRITE_PAGE) <= SPRITE_RESERVE) {
                continue;
            }
            tile = free_tile(console, NESP_TERM_SPRITE_PAGE);
        }
        if (tile < FIRST_TILE) {
            continue;
        }
        size_t bytes = SPRITE_BYTES + (draw ? GROUP_HEAD + NESP_TERM_GROUP_BYTES : 0);
        if (!fits(batch, bytes, draw ? 2 : 0)) {
            return false;
        }
        if (draw) {
            group_t codes[NESP_TERM_GROUPS];
            line_groups(screen, line, codes);
            unsigned group = column / 3, part = column % 3;
            batch->out[batch->len++] = NESP_TERM_RUN_GROUP;
            batch->out[batch->len++] = (uint8_t)(ring_row(line) | NESP_TERM_SECOND
                                                 | NESP_TERM_TILES_ONLY);
            batch->out[batch->len++] = (uint8_t)group;
            batch->out[batch->len++] = 1;
            memcpy(batch->out + batch->len, codes[group], NESP_TERM_CODES);
            batch->len += NESP_TERM_CODES;
            for (unsigned at = 0; at < 3; at++) {
                batch->out[batch->len++] = at == part ? (uint8_t)tile : 0;
                batch->out[batch->len++] = at == part ? (uint8_t)(how | NESP_TERM_HOW_DRAW) : 0;
            }
            memcpy(console->tiles[NESP_TERM_SPRITE_PAGE][tile].picture, picture, TILE_BYTES);
            batch->work -= 2;
        }
        use(console, NESP_TERM_SPRITE_PAGE, (uint8_t)tile);
        uint8_t oam[4] = {y, (uint8_t)tile, (uint8_t)(want - 1), (uint8_t)(8 + 8 * column)};
        sprite_run(batch, slot, oam);
        memcpy(console->sprites[slot], oam, 4);
    }
    console->sprites_done[row] = row_key;
    return true;
}

/* The console's sprites up a row, as a step moves them: those it takes
 * above the text hidden. */
static void step_sprites(nesp_term_console_t *console)
{
    for (unsigned slot = 0; slot < NESP_TERM_SPRITES; slot++) {
        uint8_t *sprite = console->sprites[slot];
        if (sprite[0] == HIDDEN) {
            continue;
        }
        if (sprite[0] < SPRITE_TOP + 8) {
            unuse(console, NESP_TERM_SPRITE_PAGE, sprite[1]);
            sprite[0] = HIDDEN;
            sprite[1] = sprite[2] = sprite[3] = 0;
        } else {
            sprite[0] = (uint8_t)(sprite[0] - 8);
        }
    }
}

static void hide_sprites(nesp_term_console_t *console)
{
    for (unsigned slot = 0; slot < NESP_TERM_SPRITES; slot++) {
        uint8_t *sprite = console->sprites[slot];
        if (sprite[0] != HIDDEN) {
            unuse(console, NESP_TERM_SPRITE_PAGE, sprite[1]);
        }
        sprite[0] = HIDDEN;
        sprite[1] = sprite[2] = sprite[3] = 0;
    }
}

static bool any_sprite(const nesp_term_console_t *console)
{
    for (unsigned slot = 0; slot < NESP_TERM_SPRITES; slot++) {
        if (console->sprites[slot][0] != HIDDEN) {
            return true;
        }
    }
    return false;
}

/* A clear of the terminal's screen, on the console's: once it shows the
 * line that was at the top then, every row's names cleared, before any of
 * what came after is drawn (which would otherwise come a line at a time
 * over what was there); and a wipe, the same at once. The screen goes
 * blank in one vblank: its palettes all the background's colour and its
 * sprites hidden (the names take some frames, 4 rows a batch); the
 * palettes come back, chosen afresh, with what is drawn after. True once
 * it has had it, or need not yet. */
static bool send_clear(nesp_term_screen_t *screen, batch_t *batch)
{
    nesp_term_console_t *console = &screen->console;
    bool clear = console->at.cleared != screen->clears && console->at.shown >= screen->clear_top
                 && !screen->menu_on;
    bool wipe = console->at.wiped != screen->wipes;
    if (!clear && !wipe) {
        return true;
    }
    if (wipe || console->at.shown == screen->clear_top) {
        bool coloured = false;
        for (unsigned at = 0; at < 4; at++) {
            for (unsigned place = 0; place < 3; place++) {
                coloured |= console->at.palettes[at][place] != NO_COLOUR;
            }
        }
        if (coloured) {
            uint8_t blank[15];
            memset(blank, BACKGROUND, sizeof(blank));
            if (copy(batch, NESP_TERM_RUN_COPY, PALETTE + 1, blank, sizeof(blank))
                < sizeof(blank)) {
                return false;
            }
            memset(console->at.palettes, NO_COLOUR, sizeof(console->at.palettes));
        }
        if (any_sprite(console)) {
            if (!fits(batch, 1, 0)) {
                return false;
            }
            batch->out[batch->len++] = NESP_TERM_RUN_SPRITES_OFF;
            hide_sprites(console);
        }
        for (unsigned shown = 0; shown < NESP_TERM_ROWS; shown++) {
            unsigned row = ring_row(console->at.shown + shown);
            bool named = false;
            for (unsigned column = 0; column < TILES; column++) {
                named |= console->names[row][column] != 0;
            }
            if (!named) {
                continue;
            }
            if (!fill(batch, (uint16_t)(NAMES + 32 * row + 1), TILES, 0)) {
                return false;
            }
            for (unsigned column = 0; column < TILES; column++) {
                unuse(console, page_of_row(row), console->names[row][column]);
            }
            memset(console->names[row], 0, TILES);
            console->done[row] = 0;
        }
    }
    if (clear) {
        console->at.cleared = screen->clears;
    }
    console->at.wiped = screen->wipes;
    return true;
}

/* The console's font, if the screen wants another: tiles drawn from the
 * one before no longer show what their places want, and are drawn again
 * as their lines come. True if it has the font. */
static bool send_font(nesp_term_screen_t *screen, batch_t *batch)
{
    nesp_term_console_t *console = &screen->console;
    uint8_t font = screen_font(screen);
    if (font == console->at.font) {
        return true;
    }
    if (!fits(batch, 2, 0)) {
        return false;
    }
    batch->out[batch->len++] = NESP_TERM_RUN_FONT;
    batch->out[batch->len++] = font;
    console->at.font = font;
    return true;
}

/* The cursor's tile at 80 columns: 3 pixels wide, in colour 3. */
static const uint8_t cursor_tile_wide[16] = {
    0xE0, 0xE0, 0xE0, 0xE0, 0xE0, 0xE0, 0xE0, 0xE0, 0xE0, 0xE0, 0xE0, 0xE0, 0xE0, 0xE0, 0xE0, 0xE0,
};

static bool send_cursor(nesp_term_screen_t *screen, batch_t *batch)
{
    nesp_term_console_t *console = &screen->console;
    bool wide_font = console->at.font == NESP_TERM_FONT_WIDE;
    if (wide_font != console->at.cursor_wide) {
        const uint8_t *tile = wide_font ? cursor_tile_wide : cursor_tile;
        if (copy(batch, NESP_TERM_RUN_COPY, SPRITE_TABLE + 16 * NESP_TERM_CURSOR_TILE, tile, 16)
            < 16) {
            return false;
        }
        console->at.cursor_wide = wide_font;
    }
    uint8_t x = 0;
    uint8_t y = NO_CURSOR;
    uint32_t line = screen->top + screen->row;
    if (screen->menu_on) {
        if (screen->menu_cursor) {
            x = (uint8_t)(8 + 6 * screen->menu_column);
            y = (uint8_t)(8 * (NESP_TERM_TOP + screen->menu_row) - 1);
        }
    } else if (line >= console->at.shown && line < console->at.shown + NESP_TERM_ROWS) {
        unsigned column = screen->column < width(screen) ? screen->column : width(screen) - 1;
        x = (uint8_t)(8 + (wide_font ? 3 : 6) * column);
        y = (uint8_t)(8 * (NESP_TERM_TOP + line - console->at.shown) - 1);
    }
    if (x == console->at.cursor_x && y == console->at.cursor_y) {
        return true;
    }
    if (!fits(batch, 3, 0)) {
        return false;
    }
    batch->out[batch->len++] = NESP_TERM_RUN_CURSOR;
    batch->out[batch->len++] = x;
    batch->out[batch->len++] = y;
    console->at.cursor_x = x;
    console->at.cursor_y = y;
    return true;
}

/* The next batch's runs, into the batch. False if there is more to send.
 *
 * The console shows the text in its order, as a slow terminal would: its
 * screen's lines top to bottom, and one line on only once they are all
 * drawn. So behind the text, it shows lines that have left the
 * terminal's screen, kept for it; the text goes no further ahead of it
 * than those (pump). */
static bool make_runs(nesp_term_screen_t *screen, batch_t *batch)
{
    nesp_term_console_t *console = &screen->console;
    screen->typing_waits = false;
    uint32_t at = part_now();
    /* A clear before the colours: the old text would change colour first. */
    bool sent = send_setup(console, batch);
    uint32_t mid = part_now();
    part_spent[MADE_SETUP] += mid - at;
    sent = sent && send_clear(screen, batch);
    part_done(MADE_CLEAR, mid);
    part_done(MADE_HEAD, at);
    if (!sent) {
        return false;
    }
    if (screen->holding && console->at.cleared == screen->clears && !screen->menu_on) {
        return false;               /* the page's text still coming: nothing of it yet */
    }
    at = part_now();
    sent = send_font(screen, batch);
    part_done(MADE_FONT, at);
    sent = sent && send_colours(screen, batch);
    part_done(MADE_HEAD, at);
    if (!sent) {
        return false;
    }
    for (;;) {
        at = part_now();
        sent = send_clear(screen, batch);
        part_done(MADE_CLEAR, at);
        part_done(MADE_HEAD, at);
        if (!sent) {
            return false;
        }
        at = part_now();
        plan_sprites(screen);
        sent = send_sprite_palettes(screen, batch);
        part_done(MADE_PLAN, at);
        if (!sent) {
            return false;
        }
        for (unsigned shown = 0; shown < NESP_TERM_ROWS; shown++) {
            /* Its sprites first: its pixels come in their own colour, not the
             * nearest and then their own. */
            at = part_now();
            sent = send_sprite_row(screen, batch, shown);
            part_done(MADE_SPRITES, at);
            if (!sent) {
                return false;
            }
            at = part_now();
            sent = send_line(screen, batch, shown);
            part_done(MADE_LINES, at);
            if (!sent) {
                return false;
            }
        }
        if (console->at.shown == screen->top || screen->menu_on) {
            break;                  /* the settings screen stays where it is */
        }
        at = part_now();
        sent = send_step(screen, batch);
        part_done(MADE_STEP, at);
        part_spent[MADE_STEPS]++;
        if (!sent) {
            return false;
        }
    }
    at = part_now();
    sent = send_cursor(screen, batch);
    part_done(MADE_CURSOR, at);
    return sent && !screen->typing_waits;
}

/* The next batch, into out, of up to room bytes and *work groups of the
 * console's vblank: how many bytes, 0 for nothing to do, and *work less
 * what it takes. */
static size_t make_batch(nesp_term_screen_t *screen, uint8_t *out, size_t room, size_t *work)
{
    if (screen->console.at.settled) {
        return 0;
    }
    batch_t batch = {out, 0, room, *work};
    if (make_runs(screen, &batch)) {
        screen->console.at.settled = true;
    }
    *work = batch.work;
    return batch.len;
}

/* --- the terminal -------------------------------------------------------------- */

/* What ANSI's erasing leaves: blanks in the background drawn in now. */
static uint8_t erase_attr(const nesp_term_screen_t *screen)
{
    uint8_t attr = screen->ansi_attr;
    unsigned bg = (attr & ANSI_REVERSE) ? ANSI_FG(attr) & 7u : ANSI_BG(attr);
    return (uint8_t)(ANSI_DEFAULT | bg << 4);
}

/* Cells of a line blanked, from `from` to before `to`; ANSI's in the
 * background drawn in. */
static void blank_cells(nesp_term_screen_t *screen, uint32_t line, unsigned from, unsigned to)
{
    if (to > from) {
        memset(screen->cells[line % NESP_TERM_LINES] + from, BLANK, to - from);
        if (screen->emulation == NESP_TERM_ANSI80) {
            memset(screen->colours[line % NESP_TERM_LINES] + from, erase_attr(screen), to - from);
        }
    }
}

static void clear_line(nesp_term_screen_t *screen, uint32_t line)
{
    blank_cells(screen, line, 0, NESP_TERM_WIDTH_MAX);
}

static uint8_t *cursor_line(nesp_term_screen_t *screen)
{
    return screen->cells[(screen->top + screen->row) % NESP_TERM_LINES];
}

static void new_line(nesp_term_screen_t *screen)
{
    if (screen->row + 1 < NESP_TERM_ROWS) {
        screen->row++;
        return;
    }
    screen->top++;
    clear_line(screen, screen->top + NESP_TERM_ROWS - 1);
}

static void clear_screen(nesp_term_screen_t *screen)
{
    for (unsigned row = 0; row < NESP_TERM_ROWS; row++) {
        clear_line(screen, screen->top + row);
    }
    screen->clears++;
    screen->clear_top = screen->top;
    screen->row = 0;
    screen->column = 0;
}

/* A character at the cursor, and the cursor on, to the next line after the
 * last column. */
static uint8_t *cursor_colours(nesp_term_screen_t *screen)
{
    return screen->colours[(screen->top + screen->row) % NESP_TERM_LINES];
}

static void print(nesp_term_screen_t *screen, uint8_t cell)
{
    cursor_line(screen)[screen->column] = cell;
    cursor_colours(screen)[screen->column] = screen->colour;
    if (++screen->column == width(screen)) {
        screen->column = 0;
        new_line(screen);
    }
}

/* PETSCII's colours: the code that sets each of a C64's 16, in its order. */
static const uint8_t colour_codes[16] = {
    0x90, 0x05, 0x1C, 0x9F, 0x9C, 0x1E, 0x1F, 0x9E,
    0x81, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9A, 0x9B,
};

/* A byte of PETSCII, as a C64's screen editor prints it (CHROUT), but for
 * its quote mode, which is for what is typed at it. */
static void put_petscii(nesp_term_screen_t *screen, uint8_t code)
{
    for (uint8_t colour = 0; colour < 16; colour++) {
        if (colour_codes[colour] == code) {
            screen->colour = colour;
            return;
        }
    }
    uint8_t *line = cursor_line(screen);
    switch (code) {
    case 0x0D:                                  /* RETURN, and Shift and RETURN */
    case 0x8D:
        screen->column = 0;
        screen->reversed = false;
        new_line(screen);
        return;
    case 0x11:                                  /* cursor down */
        new_line(screen);
        return;
    case 0x91:                                  /* up */
        if (screen->row > 0) {
            screen->row--;
        }
        return;
    case 0x1D:                                  /* right */
        if (++screen->column == NESP_TERM_COLUMNS) {
            screen->column = 0;
            new_line(screen);
        }
        return;
    case 0x9D:                                  /* left */
        if (screen->column > 0) {
            screen->column--;
        } else if (screen->row > 0) {
            screen->row--;
            screen->column = NESP_TERM_COLUMNS - 1;
        }
        return;
    case 0x13:                                  /* HOME */
        screen->row = 0;
        screen->column = 0;
        return;
    case 0x93:                                  /* CLR */
        clear_screen(screen);
        return;
    case 0x14:                                  /* DEL: the rest of the line closes up */
        if (screen->column > 0) {
            screen->column--;
            memmove(line + screen->column, line + screen->column + 1,
                    NESP_TERM_COLUMNS - 1u - screen->column);
            memmove(cursor_colours(screen) + screen->column,
                    cursor_colours(screen) + screen->column + 1,
                    NESP_TERM_COLUMNS - 1u - screen->column);
            line[NESP_TERM_COLUMNS - 1] = BLANK;
        } else if (screen->row > 0) {
            screen->row--;
            screen->column = NESP_TERM_COLUMNS - 1;
            cursor_line(screen)[screen->column] = BLANK;
        }
        return;
    case 0x94:                                  /* INST: a space opened at the cursor */
        memmove(line + screen->column + 1, line + screen->column,
                NESP_TERM_COLUMNS - 1u - screen->column);
        memmove(cursor_colours(screen) + screen->column + 1, cursor_colours(screen) + screen->column,
                NESP_TERM_COLUMNS - 1u - screen->column);
        line[screen->column] = BLANK;
        return;
    case 0x12:                                  /* RVS ON, RVS OFF */
        screen->reversed = true;
        return;
    case 0x92:
        screen->reversed = false;
        return;
    case 0x0E:                                  /* lower and upper case */
        screen->lower = true;
        return;
    case 0x8E:                                  /* upper case and graphics */
        screen->lower = false;
        return;
    case 0x08:                                  /* Shift and Commodore's change of set locked,
                                                 * unlocked: the keyboard's alone, on a C64;
                                                 * $0E and $8E still change it */
        screen->locked = true;
        return;
    case 0x09:
        screen->locked = false;
        return;
    default:
        break;
    }
    uint8_t cell;
    if (code >= 0x20 && code < 0x40) {
        cell = code;
    } else if (code >= 0x40 && code < 0x60) {
        cell = code - 0x40;
    } else if (code >= 0x60 && code < 0x80) {
        cell = code - 0x20;
    } else if (code >= 0xA0 && code < 0xC0) {
        cell = code - 0x40;
    } else if (code >= 0xC0 && code < 0xE0) {
        cell = code - 0x80;
    } else if (code >= 0xE0 && code < 0xFF) {
        cell = code - 0x80;
    } else if (code == 0xFF) {
        cell = 0x5E;                            /* pi */
    } else {
        return;                                 /* a control code a C64 does nothing with */
    }
    print(screen, (uint8_t)(cell | (screen->reversed ? NESP_TERM_REVERSED : 0)));
}

/* --- ANSI, as BBSes use it ------------------------------------------------------- */

/* ANSI's sequences, part way (nesp_term_screen_t's ansi_state). A string
 * (ESC ] for a window's title, ESC P, ESC X, ESC ^, ESC _) runs to BEL or
 * ESC \, and an escape with intermediates (ESC ( B, ESC # 8) to its final
 * byte: neither draws anything, and none of their bytes is drawn as text. */
enum { ANSI_TEXT, ANSI_ESCAPE, ANSI_CSI, ANSI_STRING, ANSI_STRING_ESCAPE, ANSI_INTERMEDIATE };
#define ANSI_PARAM_MAX 999

static void ansi_answer(nesp_term_screen_t *screen, const char *text)
{
    size_t len = strlen(text);
    if (screen->answer_len + len <= NESP_TERM_ANSWER_MAX) {
        memcpy(screen->answer + screen->answer_len, text, len);
        screen->answer_len = (uint8_t)(screen->answer_len + len);
    }
}

/* A sequence's number `index`, or `otherwise` if it has none (or 0, which
 * for ANSI's movements is 1). */
static unsigned ansi_param(const nesp_term_screen_t *screen, unsigned index, unsigned otherwise)
{
    if (index >= screen->ansi_count || screen->ansi_params[index] == 0) {
        return otherwise;
    }
    return screen->ansi_params[index];
}

/* A cell's colour byte from the attribute: reversed, its colours swapped. */
static uint8_t ansi_cell_attr(uint8_t attr)
{
    if (!(attr & ANSI_REVERSE)) {
        return (uint8_t)(attr & 0x7F);
    }
    return (uint8_t)(ANSI_BG(attr) | (ANSI_FG(attr) & 7u) << 4);
}

static void ansi_print(nesp_term_screen_t *screen, uint8_t code)
{
    if (screen->wrap_waits) {
        screen->wrap_waits = false;
        screen->column = 0;
        new_line(screen);
    }
    cursor_line(screen)[screen->column] = code;
    cursor_colours(screen)[screen->column] = ansi_cell_attr(screen->ansi_attr);
    screen->ansi_last = code;
    if (screen->column + 1u < width(screen)) {
        screen->column++;
    } else {
        screen->wrap_waits = true;  /* as VT100's: the next character wraps */
    }
}

static void ansi_move(nesp_term_screen_t *screen, int row, int column)
{
    int last_column = (int)width(screen) - 1;
    screen->row = (uint8_t)(row < 0 ? 0 : row >= NESP_TERM_ROWS ? NESP_TERM_ROWS - 1 : row);
    screen->column = (uint8_t)(column < 0 ? 0 : column > last_column ? last_column : column);
    screen->wrap_waits = false;
}

/* Lines from the cursor's on moved down (count > 0, blank lines in at the
 * cursor's) or up (count < 0, blank lines in at the bottom). */
static void ansi_shift_lines(nesp_term_screen_t *screen, int count)
{
    unsigned from = screen->row, rows = NESP_TERM_ROWS - from;
    unsigned by = (unsigned)(count < 0 ? -count : count);
    if (by > rows) {
        by = rows;
    }
    for (unsigned step = 0; step < rows; step++) {
        /* Down: from the bottom up; up: from the top down. */
        unsigned to = count > 0 ? NESP_TERM_ROWS - 1 - step : from + step;
        int source = count > 0 ? (int)to - (int)by : (int)(to + by);
        uint32_t to_line = screen->top + to;
        if (source < (int)from || source >= NESP_TERM_ROWS) {
            clear_line(screen, to_line);
            continue;
        }
        uint32_t from_line = screen->top + (unsigned)source;
        memcpy(screen->cells[to_line % NESP_TERM_LINES], screen->cells[from_line % NESP_TERM_LINES],
               NESP_TERM_WIDTH_MAX);
        memcpy(screen->colours[to_line % NESP_TERM_LINES],
               screen->colours[from_line % NESP_TERM_LINES], NESP_TERM_WIDTH_MAX);
    }
}

/* Characters from the cursor's on moved right (count > 0, blanks in at the
 * cursor) or left (count < 0, blanks in at the end). */
static void ansi_shift_cells(nesp_term_screen_t *screen, int count)
{
    uint32_t line = screen->top + screen->row;
    uint8_t *cells = screen->cells[line % NESP_TERM_LINES];
    uint8_t *colours = screen->colours[line % NESP_TERM_LINES];
    unsigned at = screen->column, end = width(screen);
    unsigned by = (unsigned)(count < 0 ? -count : count);
    if (by > end - at) {
        by = end - at;
    }
    if (count > 0) {
        memmove(cells + at + by, cells + at, end - at - by);
        memmove(colours + at + by, colours + at, end - at - by);
        blank_cells(screen, line, at, at + by);
    } else {
        memmove(cells + at, cells + at + by, end - at - by);
        memmove(colours + at, colours + at + by, end - at - by);
        blank_cells(screen, line, end - by, end);
    }
}

static void ansi_sgr(nesp_term_screen_t *screen)
{
    unsigned count = screen->ansi_count ? screen->ansi_count : 1;
    uint8_t attr = screen->ansi_attr;
    for (unsigned index = 0; index < count; index++) {
        unsigned code = index < screen->ansi_count ? screen->ansi_params[index] : 0;
        if (code == 0) {
            attr = ANSI_DEFAULT;
        } else if (code == 1) {
            attr |= ANSI_BOLD;
        } else if (code == 2 || code == 22) {
            attr &= (uint8_t)~ANSI_BOLD;
        } else if (code == 7) {
            attr |= ANSI_REVERSE;
        } else if (code == 27) {
            attr &= (uint8_t)~ANSI_REVERSE;
        } else if (code >= 30 && code <= 37) {
            attr = (uint8_t)((attr & ~7u) | (code - 30));
        } else if (code == 39) {
            attr = (uint8_t)((attr & ~7u) | 7u);
        } else if (code >= 40 && code <= 47) {
            attr = (uint8_t)((attr & ~0x70u) | (code - 40) << 4);
        } else if (code == 49) {
            attr &= (uint8_t)~0x70u;
        } else if (code >= 90 && code <= 97) {
            attr = (uint8_t)((attr & ~7u) | (code - 90) | ANSI_BOLD);
        } else if (code >= 100 && code <= 107) {
            attr = (uint8_t)((attr & ~0x70u) | (code - 100) << 4);
        }
        /* Blink (5), and the rest: nothing at one colour. */
    }
    screen->ansi_attr = attr;
}

static void ansi_save(nesp_term_screen_t *screen)
{
    screen->saved_row = screen->row;
    screen->saved_column = screen->column;
    screen->saved_attr = screen->ansi_attr;
}

static void ansi_restore(nesp_term_screen_t *screen)
{
    ansi_move(screen, screen->saved_row, screen->saved_column);
    screen->ansi_attr = screen->saved_attr;
}

/* A control sequence's end: what it does. */
static void ansi_csi(nesp_term_screen_t *screen, uint8_t final)
{
    int row = screen->row, column = screen->column;
    uint32_t line = screen->top + screen->row;
    unsigned n = ansi_param(screen, 0, 1);
    char text[24];
    if (screen->ansi_private && final != 'c') {
        return;                     /* ?25l and the like: nothing of them is drawn */
    }
    switch (final) {
    case 'A':
        ansi_move(screen, row - (int)n, column);
        break;
    case 'B':
        ansi_move(screen, row + (int)n, column);
        break;
    case 'C':
        ansi_move(screen, row, column + (int)n);
        break;
    case 'D':
        ansi_move(screen, row, column - (int)n);
        break;
    case 'H':
    case 'f':
        ansi_move(screen, (int)ansi_param(screen, 0, 1) - 1, (int)ansi_param(screen, 1, 1) - 1);
        break;
    /* The rest of what terminfo's "ansi" says the terminal does, which
     * ncurses uses: a column (hpa), a row (vpa), the last character again
     * (rep: a line of a box drawn as one and a count), back a tab (cbt),
     * and the screen scrolled up or down (indn, rin). */
    case 'G':
    case '`':
        ansi_move(screen, row, (int)n - 1);
        break;
    case 'd':
        ansi_move(screen, (int)n - 1, column);
        break;
    case 'b':
        for (unsigned again = n < width(screen) * NESP_TERM_ROWS ? n
                              : width(screen) * NESP_TERM_ROWS; again > 0; again--) {
            ansi_print(screen, screen->ansi_last);
        }
        break;
    case 'Z':
        while (n-- > 0 && column > 0) {
            column = (column - 1) / 8 * 8;
        }
        ansi_move(screen, row, column);
        break;
    case 'S':
    case 'T':
        screen->row = 0;
        ansi_shift_lines(screen, final == 'S' ? -(int)n : (int)n);
        screen->row = (uint8_t)row;
        break;
    case 'J':
        switch (screen->ansi_count ? screen->ansi_params[0] : 0) {
        case 0:
            blank_cells(screen, line, screen->column, NESP_TERM_WIDTH_MAX);
            for (unsigned below = screen->row + 1u; below < NESP_TERM_ROWS; below++) {
                clear_line(screen, screen->top + below);
            }
            break;
        case 1:
            for (unsigned above = 0; above < screen->row; above++) {
                clear_line(screen, screen->top + above);
            }
            blank_cells(screen, line, 0, screen->column + 1u);
            break;
        default:
            /* ANSI.SYS's: the screen cleared and the cursor home. */
            clear_screen(screen);
            screen->wrap_waits = false;
            break;
        }
        break;
    case 'K':
        switch (screen->ansi_count ? screen->ansi_params[0] : 0) {
        case 0:
            blank_cells(screen, line, screen->column, NESP_TERM_WIDTH_MAX);
            break;
        case 1:
            blank_cells(screen, line, 0, screen->column + 1u);
            break;
        default:
            clear_line(screen, line);
            break;
        }
        break;
    case 'L':
        ansi_shift_lines(screen, (int)n);
        break;
    case 'M':
        ansi_shift_lines(screen, -(int)n);
        break;
    case '@':
        ansi_shift_cells(screen, (int)n);
        break;
    case 'P':
        ansi_shift_cells(screen, -(int)n);
        break;
    case 'X': {
        unsigned end = screen->column + n;
        blank_cells(screen, line, screen->column, end < width(screen) ? end : width(screen));
        break;
    }
    case 'm':
        ansi_sgr(screen);
        break;
    case 's':
        ansi_save(screen);
        break;
    case 'u':
        ansi_restore(screen);
        break;
    case 'n':
        if (ansi_param(screen, 0, 0) == 6) {
            snprintf(text, sizeof(text), "\x1b[%u;%uR", screen->row + 1u,
                     (screen->column < width(screen) ? screen->column : width(screen) - 1u) + 1u);
            ansi_answer(screen, text);
        } else if (ansi_param(screen, 0, 0) == 5) {
            ansi_answer(screen, "\x1b[0n");
        }
        break;
    case 'c':
        if (!screen->ansi_private || screen->ansi_private == '?') {
            ansi_answer(screen, "\x1b[?1;0c");     /* a VT100 with nothing more */
        }
        break;
    default:
        break;                      /* the rest: not drawn at one colour, or not BBSes' */
    }
}

/* Back to how a connection starts. */
static void ansi_reset(nesp_term_screen_t *screen)
{
    screen->ansi_state = ANSI_TEXT;
    screen->ansi_attr = ANSI_DEFAULT;
    screen->wrap_waits = false;
    screen->saved_row = screen->saved_column = 0;
    screen->saved_attr = ANSI_DEFAULT;
}

/* A byte of ANSI's: CP437 to draw, controls, or part of a sequence. */
static void put_ansi(nesp_term_screen_t *screen, uint8_t code)
{
    switch (screen->ansi_state) {
    case ANSI_ESCAPE:
        screen->ansi_state = ANSI_TEXT;
        switch (code) {
        case '[':
            screen->ansi_state = ANSI_CSI;
            screen->ansi_count = 0;
            screen->ansi_private = 0;
            memset(screen->ansi_params, 0, sizeof(screen->ansi_params));
            return;
        case '7':
            ansi_save(screen);
            return;
        case '8':
            ansi_restore(screen);
            return;
        case 'c':
            ansi_reset(screen);
            clear_screen(screen);
            return;
        case 'D':
            new_line(screen);
            screen->wrap_waits = false;
            return;
        case 'E':
            screen->column = 0;
            new_line(screen);
            screen->wrap_waits = false;
            return;
        case 'M':
            if (screen->row > 0) {
                screen->row--;
            } else {
                ansi_shift_lines(screen, 1);
            }
            screen->wrap_waits = false;
            return;
        case ']':                   /* OSC: a window's title, as shells set it */
        case 'P':                   /* DCS */
        case 'X':                   /* SOS */
        case '^':                   /* PM */
        case '_':                   /* APC */
            screen->ansi_state = ANSI_STRING;
            return;
        default:
            if (code >= 0x20 && code <= 0x2F) {
                screen->ansi_state = ANSI_INTERMEDIATE;     /* ESC ( B and the like */
            }
            return;                 /* the rest: none a BBS needs */
        }
    case ANSI_STRING:
        if (code == 0x07 || code == 0x18 || code == 0x1A) {
            screen->ansi_state = ANSI_TEXT;     /* BEL ends it; CAN, SUB give it up */
        } else if (code == 0x1B) {
            screen->ansi_state = ANSI_STRING_ESCAPE;
        }
        return;
    case ANSI_STRING_ESCAPE:
        if (code == '\\') {
            screen->ansi_state = ANSI_TEXT;     /* ST */
            return;
        }
        screen->ansi_state = ANSI_ESCAPE;       /* another sequence begun: the string ends */
        put_ansi(screen, code);
        return;
    case ANSI_INTERMEDIATE:
        if (code >= 0x30 && code <= 0x7E) {
            screen->ansi_state = ANSI_TEXT;     /* its final byte */
        } else if (code == 0x1B) {
            screen->ansi_state = ANSI_ESCAPE;
        } else if (code == 0x18 || code == 0x1A) {
            screen->ansi_state = ANSI_TEXT;
        }
        return;
    case ANSI_CSI:
        if (code >= '0' && code <= '9') {
            if (screen->ansi_count == 0) {
                screen->ansi_count = 1;
            }
            uint16_t *param = &screen->ansi_params[screen->ansi_count - 1];
            unsigned value = *param * 10u + (code - '0');
            *param = (uint16_t)(value > ANSI_PARAM_MAX ? ANSI_PARAM_MAX : value);
            return;
        }
        if (code == ';') {
            if (screen->ansi_count == 0) {
                screen->ansi_count = 1;
            }
            if (screen->ansi_count < NESP_TERM_ANSI_PARAMS) {
                screen->ansi_count++;
            }
            return;
        }
        if (code >= 0x3C && code <= 0x3F) {     /* < = > ?: a private sequence's */
            screen->ansi_private = code;
            return;
        }
        if (code >= 0x20 && code <= 0x2F) {
            return;                 /* intermediates: none a BBS's sequence needs */
        }
        if (code >= 0x40 && code <= 0x7E) {
            screen->ansi_state = ANSI_TEXT;
            ansi_csi(screen, code);
            return;
        }
        if (code == 0x1B) {
            screen->ansi_state = ANSI_ESCAPE;
            return;
        }
        if (code == 0x18 || code == 0x1A) {
            screen->ansi_state = ANSI_TEXT;     /* CAN, SUB: the sequence given up */
        }
        return;
    default:
        break;
    }
    switch (code) {
    case 0x1B:
        screen->ansi_state = ANSI_ESCAPE;
        return;
    case '\r':
        screen->column = 0;
        screen->wrap_waits = false;
        return;
    case '\n':
        new_line(screen);
        screen->wrap_waits = false;
        return;
    case '\b':
        if (screen->column > 0 && !screen->wrap_waits) {
            screen->column--;
        }
        screen->wrap_waits = false;
        return;
    case '\t': {
        unsigned next = (screen->column / 8u + 1u) * 8u;
        screen->column = (uint8_t)(next < width(screen) ? next : width(screen) - 1u);
        screen->wrap_waits = false;
        return;
    }
    case '\f':
        clear_screen(screen);
        screen->wrap_waits = false;
        return;
    case 0x00:
    case 0x07:                      /* the bell */
    case 0x0E:
    case 0x0F:
        return;
    default:
        ansi_print(screen, code);   /* CP437: the PC's graphics below $20 too */
        return;
    }
}

static void put(nesp_term_screen_t *screen, uint8_t code)
{
    if (screen->emulation == NESP_TERM_PETSCII) {
        put_petscii(screen, code);
        return;
    }
    if (screen->emulation == NESP_TERM_ANSI80) {
        put_ansi(screen, code);
        return;
    }
    switch (code) {
    case '\r':
        screen->column = 0;
        return;
    case '\n':
        new_line(screen);
        return;
    case '\b':
        if (screen->column > 0) {
            screen->column--;
            cursor_line(screen)[screen->column] = BLANK;
        }
        return;
    case '\f':
        clear_screen(screen);
        return;
    default:
        break;
    }
    if (code < 0x20 || code > 0x7E) {
        return;
    }
    print(screen, code);
}

/* --- the keyboard -------------------------------------------------------------- */

/* The graphics on the front left of a C64's letter keys, A to Z, which the
 * Commodore key (Alt) gives. */
static const uint8_t commodore_letters[26] = {
    0xB0, 0xBF, 0xBC, 0xAC, 0xB1, 0xBB, 0xA5, 0xB4, 0xA2, 0xB5, 0xA1, 0xB6, 0xA7,
    0xAA, 0xB9, 0xAF, 0xAB, 0xB2, 0xAE, 0xA3, 0xB8, 0xBE, 0xB3, 0xBD, 0xB7, 0xAD,
};

uint8_t nesp_term_petscii_key(uint8_t key, bool ctrl, bool alt)
{
    bool letter = (key >= 'a' && key <= 'z') || (key >= 'A' && key <= 'Z');
    if (alt) {
        if (letter) {
            return commodore_letters[(key | 0x20) - 'a'];
        }
        if (key >= '1' && key <= '8') {
            return colour_codes[8 + key - '1'];
        }
        return 0;
    }
    if (ctrl) {
        if (letter) {
            return (uint8_t)((key | 0x20) - 'a' + 1);      /* $01 to $1A */
        }
        if (key >= '1' && key <= '8') {
            return colour_codes[key - '1'];
        }
        return key == '9' ? 0x12 : key == '0' ? 0x92 : 0;   /* RVS ON, RVS OFF */
    }
    if (key >= 'a' && key <= 'z') {
        return (uint8_t)(key - 0x20);                      /* $41 to $5A */
    }
    if (key >= 'A' && key <= 'Z') {
        return (uint8_t)(key + 0x80);                      /* $C1 to $DA */
    }
    if ((key >= 0x20 && key <= 0x40) || key == '[' || key == ']') {
        return key;
    }
    switch (key) {
    case '\\': return 0x5C;              /* the pound sign's place */
    case '^': return 0x5E;               /* up arrow */
    case '_': return 0xA4;               /* the low line among the graphics */
    case NESP_KEY_ENTER: return 0x0D;
    case NESP_KEY_BACKSPACE:
    case NESP_KEY_DELETE: return 0x14;
    case NESP_KEY_INSERT: return 0x94;
    case NESP_KEY_UP: return 0x91;
    case NESP_KEY_DOWN: return 0x11;
    case NESP_KEY_LEFT: return 0x9D;
    case NESP_KEY_RIGHT: return 0x1D;
    case NESP_KEY_HOME: return 0x13;
    case NESP_KEY_SHIFT_HOME: return 0x93;
    case NESP_KEY_ESCAPE: return 0x03;   /* RUN/STOP */
    case NESP_KEY_F1: return 0x85;
    case NESP_KEY_F3: return 0x86;
    case NESP_KEY_F5: return 0x87;
    case NESP_KEY_F7: return 0x88;
    case NESP_KEY_F2: return 0x89;
    case NESP_KEY_F4: return 0x8A;
    case NESP_KEY_F6: return 0x8B;
    case NESP_KEY_F8: return 0x8C;
    default: return 0;                   /* ` { | } ~ and the rest: not on a C64 */
    }
}

/* The text waiting to the terminal, as far as the lines kept for the
 * console reach: a line more on its screen only while the console has
 * them all from where it stands. Where it stands is before the last
 * batch, which may yet be made again from there. */
static void pump(nesp_term_t *term)
{
    nesp_term_screen_t *screen = term->screen;
    uint32_t shown = screen->before.at.shown;
    bool put_any = false;
    bool limited = term->settings.speed != 0;
    while (screen->waiting_count > 0 && !screen->menu_on
           && screen->top < shown + (NESP_TERM_LINES - NESP_TERM_ROWS)
           && (!limited || term->allowance > 0)) {
        if (limited) {
            term->allowance--;
        }
        put(screen, screen->waiting[screen->waiting_from]);
        screen->waiting_from = (uint16_t)((screen->waiting_from + 1) % NESP_TERM_WAITING);
        screen->waiting_count--;
        put_any = true;
    }
    if (put_any) {
        screen->console.at.settled = false;
    }
    if (screen->clears != term->clears_seen) {
        term->clears_seen = screen->clears;
        term->held_from = term->frames;
        unsigned came = 0;
        for (unsigned at = 0; at < NESP_TERM_RATE_FRAMES; at++) {
            came += term->came[at];
        }
        term->hold_on = came >= HOLD_FAST;
    }
    if (term->hold_on && (term->frames - term->held_from >= HOLD_MOST
                          || term->frames - term->heard_frame >= HOLD_QUIET)) {
        term->hold_on = false;
    }
    screen->holding = term->hold_on;
}

size_t nesp_term_room(const nesp_term_t *term)
{
    const nesp_term_screen_t *screen = term->screen;
    return screen == NULL ? 0 : NESP_TERM_WAITING - screen->waiting_count;
}

size_t nesp_term_feed(nesp_term_t *term, const uint8_t *data, size_t len)
{
    nesp_term_screen_t *screen = term->screen;
    size_t room = nesp_term_room(term);
    if (len > room) {
        len = room;
    }
    for (size_t at = 0; at < len; at++) {
        size_t to = (screen->waiting_from + screen->waiting_count) % NESP_TERM_WAITING;
        screen->waiting[to] = data[at];
        screen->waiting_count++;
    }
    screen->fed += (uint32_t)len;
    if (len > 0) {
        term->heard_frame = term->frames;
        uint16_t *came = &term->came[term->frames % NESP_TERM_RATE_FRAMES];
        *came = (uint16_t)(*came + len > 0xFFFF ? 0xFFFF : *came + len);
        pump(term);
    }
    return len;
}

/* --- the service --------------------------------------------------------------- */

/* The console has just been cleared: its tiles and names are blank, and
 * it has nothing of the screen. The terminal keeps what it has. */
static void forget_console(nesp_term_screen_t *screen)
{
    nesp_term_console_t *console = &screen->console;
    /* Blank: its tiles' pictures are, its names 0, every place palette 0,
     * which is white (the setup's). */
    memset(console, 0, sizeof(*console));
    for (unsigned page = 0; page < NESP_TERM_PAGES; page++) {
        page_changes(console, page);
    }
    console->at.cursor_y = NO_CURSOR;
    console->at.shown = screen->top;
    memset(console->at.palettes, NO_COLOUR, sizeof(console->at.palettes));
    console->at.palettes[0][0] = FIRST_COLOUR;
    console->at.wiped = screen->wipes;  /* blank already */
    memset(console->at.sprite_palettes, NO_COLOUR, sizeof(console->at.sprite_palettes));
    console->at.sprite_palettes[0][2] = FIRST_COLOUR;  /* the cursor's */
    memset(console->sprites, 0, sizeof(console->sprites));
    for (unsigned slot = 0; slot < NESP_TERM_SPRITES; slot++) {
        console->sprites[slot][0] = HIDDEN;
    }
    screen->sprite_key = 0;
    screen->before = *console;
    screen->unprepared = *console;  /* whole: a page's stamp is the same only if it is */
}

/* The board's clock in microseconds, 0 on one with none. */
static uint32_t clock_us(const nesp_term_t *term)
{
    return term->hal->now_us != NULL ? term->hal->now_us(term->hal->ctx) : 0;
}

/* A part of the work, begun at from, done: the slowest so far kept. */
static uint32_t timed(nesp_term_t *term, unsigned part, uint32_t from)
{
    uint32_t took = clock_us(term) - from;
    if (took > term->slowest[part]) {
        term->slowest[part] = took;
    }
    return took;
}

/* The console's state copied, with the time it took added to *spent: the
 * pages of tiles whose stamps differ (a batch changes one or two of the
 * 8, 4.6 KB each), and the rest whole. */
static void copy_console(const nesp_term_t *term, nesp_term_console_t *to,
                         const nesp_term_console_t *from, uint32_t *spent)
{
    uint32_t at = clock_us(term);
    for (unsigned page = 0; page < NESP_TERM_PAGES; page++) {
        if (to->page_stamps[page] != from->page_stamps[page]) {
            memcpy(to->tiles[page], from->tiles[page], sizeof(from->tiles[page]));
        }
    }
    size_t rest = offsetof(nesp_term_console_t, page_stamps);
    memcpy((uint8_t *)to + rest, (const uint8_t *)from + rest, sizeof(*to) - rest);
    *spent += clock_us(term) - at;
}

/* The text waiting put on the terminal, and the next batch made from it
 * (make_batch's), timed: the whole as part, and its parts. */
static size_t pump_and_make(nesp_term_t *term, unsigned part, uint8_t *out, size_t room,
                            size_t *work)
{
    uint32_t from = clock_us(term);
    pump(term);
    timed(term, TIME_PUMP, from);
    part_clock = term->hal->now_us;
    part_ctx = term->hal->ctx;
    memset(part_spent, 0, sizeof(part_spent));
    size_t len = make_batch(term->screen, out, room, work);
    part_clock = NULL;
    static const uint8_t slots[MADE_PARTS] = {
        [MADE_HEAD] = TIME_HEAD, [MADE_PLAN] = TIME_PLAN, [MADE_SPRITES] = TIME_SPRITES,
        [MADE_LINES] = TIME_LINES, [MADE_STEP] = TIME_STEP, [MADE_CURSOR] = TIME_CURSOR,
        [MADE_STEPS] = TIME_STEPS, [MADE_SETUP] = TIME_SETUP, [MADE_CLEAR] = TIME_CLEAR,
        [MADE_FONT] = TIME_FONT, [MADE_AHEAD] = TIME_AHEAD, [MADE_COUNT] = TIME_COUNT,
        [MADE_TALLY] = TIME_TALLY,
        [MADE_SEARCH] = TIME_SEARCH, [MADE_PICK] = TIME_PICK,
    };
    for (unsigned index = 0; index < MADE_PARTS; index++) {
        if (part_spent[index] > term->slowest[slots[index]]) {
            term->slowest[slots[index]] = part_spent[index];
        }
    }
    timed(term, part, from);
    return len;
}

/* A batch made, in term->batch after its number, as the next sent. */
static void send_made(nesp_term_t *term, size_t len, size_t work)
{
    term->sent++;
    term->batch[0] = term->sent;
    term->batch_len = (uint8_t)(1 + len);
    term->batch_work = (uint8_t)work;
    term->batches++;
    term->bytes += (uint32_t)len;
}

/* The next batch made ahead, for what the last WRITES asked for, while the
 * console is between its exchanges: the screen as it will be when it has
 * taken the last one sent. */
static void prepare(nesp_term_t *term)
{
    nesp_term_screen_t *screen = term->screen;
    if (term->prepared || term->asked_work == 0 || term->asked_room < ROOM_LEAST
        || screen->console.at.settled) {
        return;
    }
    size_t room = term->asked_room;
    if (room > NESP_TERM_ROOM_MAX) {
        room = NESP_TERM_ROOM_MAX;
    }
    uint32_t copying = 0;
    copy_console(term, &screen->unprepared, &screen->console, &copying);
    if (copying > term->slowest[TIME_TICK_COPY]) {
        term->slowest[TIME_TICK_COPY] = copying;
    }
    size_t left = term->asked_work;
    size_t len = pump_and_make(term, TIME_TICK_MAKE, term->prepared_batch, room, &left);
    if (len == 0) {
        return;
    }
    term->prepared = true;
    term->prepared_len = (uint8_t)len;
    term->prepared_room = (uint8_t)room;
    term->prepared_work = (uint8_t)(term->asked_work - left);
}

/* WRITES answered: the time its copies of the console's state took
 * added to *copying. */
static void answer(nesp_term_t *term, const nesp_request_t *request, nesp_reply_t *reply,
                   uint32_t *copying)
{
    if (request->len != 3 && request->len != 4) {
        reply->status = NESP_ST_BAD_ARG;
        return;
    }
    if (request->len == 4) {
        term->pad = request->data[3];
    }
    nesp_term_screen_t *screen = term->screen;
    if (screen == NULL) {
        reply->status = NESP_ST_FAILED;
        return;
    }
    uint8_t applied = request->data[0];
    size_t room = request->data[1];
    size_t work = request->data[2];
    /* A board ticks between requests, and makes batches in its ticks: none
     * is made while the console waits, which on a StickS3 kept it up to
     * 24 ms, past its frame (and a line being typed, made so again and
     * again, never reached it). Not the first, which no tick has had what
     * it asks to make for. */
    bool board = term->ticked && term->asked_work != 0;
    term->ticked = false;
    term->asked_room = request->data[1];
    term->asked_work = request->data[2];
    if (room > NESP_TERM_ROOM_MAX) {
        room = NESP_TERM_ROOM_MAX;
    }
    if (room > (size_t)reply->max - 1) {
        room = (size_t)reply->max - 1;
    }
    if (room < ROOM_LEAST || work == 0) {
        reply->status = NESP_ST_BAD_ARG;
        return;
    }
    term->frames++;
    term->asks++;
    screen->frame = term->frames;
    term->came[term->frames % NESP_TERM_RATE_FRAMES] = 0;
    bool again = applied == (uint8_t)(term->sent - 1) && term->batch_len > 0;
    if (again && ((size_t)term->batch_len - 1 > room || term->batch_work > work)) {
        /* The last batch did not reach the console, and it asks for less:
         * the console as it was before it, and a smaller one in its place.
         * Its reply was too long for the frame, or so the console guesses. */
        copy_console(term, &screen->console, &screen->before, copying);
        term->prepared = false;     /* it was made after the batch taken back */
        term->sent--;
        again = false;
        term->smallers++;
        if (board) {
            /* Made in the next tick, for what it asks: making it now could
             * keep the console waiting past its frame. Nothing new now. */
            reply->data[0] = applied;
            reply->len = 1;
            return;
        }
    }
    if (again) {
        /* The last batch did not reach the console: the same again. */
        term->agains++;
    } else if (applied == term->sent) {
        if (term->prepared && term->prepared_room <= room && term->prepared_work <= work) {
            /* Made ahead: it is only sent. */
            copy_console(term, &screen->before, &screen->unprepared, copying);
            memcpy(term->batch + 1, term->prepared_batch, term->prepared_len);
            term->prepared = false;
            send_made(term, term->prepared_len, term->prepared_work);
        } else {
            if (term->prepared) {
                /* made for more than it asks */
                copy_console(term, &screen->console, &screen->unprepared, copying);
                term->prepared = false;
            }
            if (board) {
                reply->data[0] = applied;   /* made in the next tick: nothing new now */
                reply->len = 1;
                return;
            }
            copy_console(term, &screen->before, &screen->console, copying);
            size_t left = work;
            size_t len = pump_and_make(term, TIME_REPLY_MAKE, term->batch + 1, room, &left);
            if (len == 0) {
                reply->data[0] = applied;   /* nothing new */
                reply->len = 1;
                return;
            }
            term->made_asked++;
            send_made(term, len, work - left);
        }
    } else {
        reply->status = NESP_ST_FAILED;     /* the console is not where this left it: hello */
        return;
    }
    memcpy(reply->data, term->batch, term->batch_len);
    reply->len = term->batch_len;
}

static void writes(nesp_term_t *term, const nesp_request_t *request, nesp_reply_t *reply)
{
    uint32_t from = clock_us(term);
    uint32_t copying = 0;
    answer(term, request, reply, &copying);
    if (copying > term->slowest[TIME_REPLY_COPY]) {
        term->slowest[TIME_REPLY_COPY] = copying;
    }
    timed(term, TIME_REPLY, from);
}

static void handle(void *ctx, const nesp_request_t *request, nesp_reply_t *reply)
{
    nesp_term_t *term = ctx;
    switch (request->op) {
    case NESP_TERM_WRITES:
        writes(term, request, reply);
        break;
    default:
        reply->status = NESP_ST_NO_OP;
        break;
    }
}

static void demo(nesp_term_t *term, uint32_t now_ms)
{
    if (term->demo_rate == 0) {
        return;
    }
    if (!term->demo_started) {
        term->demo_started = true;
        term->demo_ms = now_ms;
        return;
    }
    uint32_t due = (now_ms - term->demo_ms) * term->demo_rate / 1000;
    if (due == 0) {
        return;
    }
    if (term->screen->waiting_count >= DEMO_AHEAD) {
        term->demo_ms = now_ms;     /* held back, as a connection's sender is */
        return;
    }
    if (due > 64) {
        due = 64;
        term->demo_ms = now_ms;
    } else {
        term->demo_ms += due * 1000 / term->demo_rate;
    }
    uint8_t text[2 * 64];
    size_t len = 0;
    bool petscii = term->screen->emulation == NESP_TERM_PETSCII;
    for (uint32_t at = 0; at < due; at++) {
        uint32_t index = term->demo_at++ % (sizeof(demo_text) - 1);
        uint8_t code = (uint8_t)demo_text[index];
        if (!petscii) {
            text[len++] = code;
            continue;
        }
        if (index == 0) {
            text[len++] = 0x0E;                     /* in lower and upper case */
        }
        if (code == '\r') {
            text[len++] = 0x0D;
        } else if (code >= 0x80) {
            text[len++] = code;                     /* PETSCII as it is */
        } else if (code != '\n') {
            text[len++] = nesp_term_petscii_key(code, false, false);
        }
    }
    nesp_term_feed(term, text, len);
}

/* --- the connection ------------------------------------------------------------- */

/* A line of the nesp32's own on the screen, among the BBS's text: in
 * PETSCII, its letters as the set shows them. */
static void say(nesp_term_t *term, const char *text)
{
    uint8_t line[2 + 2 * NESP_TERM_COLUMNS];
    size_t len = 0;
    bool petscii = term->screen->emulation == NESP_TERM_PETSCII;
    line[len++] = '\r';
    if (!petscii) {
        line[len++] = '\n';
    }
    for (const char *at = text; *at != '\0' && len < sizeof(line) - 2; at++) {
        uint8_t code = (uint8_t)*at;
        if (petscii && code >= 'A' && code <= 'Z' && !term->screen->lower) {
            code = (uint8_t)(code | 0x20);  /* the upper case set's capitals are unshifted */
        }
        line[len++] = petscii ? nesp_term_petscii_key(code, false, false) : code;
    }
    line[len++] = '\r';
    if (!petscii) {
        line[len++] = '\n';
    }
    nesp_term_feed(term, line, len);
}

/* Bytes for the server, as its protocol sends them; what does not fit in
 * out is dropped (a key typed while the network is stuck). */
static void send_out(nesp_term_t *term, const uint8_t *data, size_t len)
{
    if (term->link != NESP_TERM_ONLINE) {
        return;
    }
    size_t room = sizeof(term->out) - term->out_len;
    size_t written = 0;
    if (term->protocol == NESP_TERM_TELNET) {
        nesp_telnet_out(&term->telnet, data, len, term->out + term->out_len, room, &written);
    } else {
        written = len < room ? len : room;
        memcpy(term->out + term->out_len, data, written);
    }
    term->out_len = (uint16_t)(term->out_len + written);
}

static void flush_out(nesp_term_t *term)
{
    const nesp_hal_t *hal = term->hal;
    nesp_telnet_t *telnet = &term->telnet;
    if (telnet->reply_len > 0 && telnet->reply_len <= sizeof(term->out) - term->out_len) {
        memcpy(term->out + term->out_len, telnet->reply, telnet->reply_len);
        term->out_len = (uint16_t)(term->out_len + telnet->reply_len);
        telnet->reply_len = 0;
    }
    if (term->out_len == 0) {
        return;
    }
    size_t sent = hal->tcp_send(hal->ctx, term->out, term->out_len);
    term->out_len = (uint16_t)(term->out_len - sent);
    memmove(term->out, term->out + sent, term->out_len);
}

/* Memory that held a password, cleared where the compiler cannot leave it out. */
static void wipe(void *data, size_t len)
{
    volatile uint8_t *at = data;
    while (len-- > 0) {
        *at++ = 0;
    }
}

/* The terminal's type, as the server is told it (telnet's TTYPE, SSH's
 * pty-req). SSH's are the names of terminfo, which Unix servers look up:
 * "ansi" and not "xterm", whose window titles and scrolling regions
 * NESterm would not have. */
static const char *type_of(uint8_t emulation, uint8_t protocol)
{
    bool ssh = protocol == NESP_TERM_SSH;
    if (emulation == NESP_TERM_PETSCII) {
        return "PETSCII";
    }
    if (emulation == NESP_TERM_ANSI80) {
        return ssh ? "ansi" : "ANSI";
    }
    return ssh ? "dumb" : "DUMB";
}

static void connecting(nesp_term_t *term, const char *host, uint16_t port, uint8_t protocol);
static void answered(nesp_term_t *term);

bool nesp_term_connect(nesp_term_t *term, const char *host, uint16_t port, uint8_t protocol)
{
    const nesp_hal_t *hal = term->hal;
    if (term->screen == NULL || hal->tcp_open == NULL || protocol == NESP_TERM_SSH
        || strlen(host) >= sizeof(term->host) || port == 0) {
        return false;
    }
    if (!hal->tcp_open(hal->ctx, host, port)) {
        return false;
    }
    connecting(term, host, port, protocol);
    return true;
}

bool nesp_term_connect_ssh(nesp_term_t *term, const char *host, uint16_t port,
                           const char *user, const uint8_t *key)
{
    const nesp_hal_t *hal = term->hal;
    if (term->screen == NULL || hal->ssh_open == NULL
        || strlen(host) >= sizeof(term->host) || port == 0) {
        return false;
    }
    nesp_term_login_t login;
    memset(&login, 0, sizeof(login));
    snprintf(login.user, sizeof(login.user), "%s", user);
    snprintf(login.term, sizeof(login.term), "%s",
             type_of(term->screen->emulation, NESP_TERM_SSH));
    login.columns = (uint8_t)width(term->screen);
    login.rows = NESP_TERM_ROWS;
    if (key != NULL) {
        login.known = true;
        memcpy(login.key, key, sizeof(login.key));
    }
    bool opened = hal->ssh_open(hal->ctx, host, port, &login);
    wipe(&login, sizeof(login));
    if (!opened) {
        return false;
    }
    connecting(term, host, port, NESP_TERM_SSH);
    return true;
}

/* A connection begun: the terminal as a new call starts it. */
static void connecting(nesp_term_t *term, const char *host, uint16_t port, uint8_t protocol)
{
    strcpy(term->host, host);
    term->port = port;
    term->protocol = protocol;
    term->link = NESP_TERM_CONNECTING;
    answered(term);
    term->out_len = 0;
    /* PETSCII as a C64 starts: upper case and graphics, which the BBS
     * changes with $0E if it wants. */
    term->screen->lower = false;
    term->screen->locked = false;
    term->screen->reversed = false;
    term->screen->colour = FIRST_COLOUR;
    ansi_reset(term->screen);
    term->screen->answer_len = 0;
    term->demo_rate = 0;
    char line[48];                  /* a line of the screen, and room to spare */
    snprintf(line, sizeof(line), "CONNECTING TO %.24s:%u", host, (unsigned)port);
    say(term, line);
}

/* "SHA256:" and the key in base64 without its padding, as OpenSSH shows a
 * server's key, so that it can be told from the one ssh-keygen -l shows:
 * into out, FINGERPRINT_MAX bytes. */
#define FINGERPRINT_MAX 51
static void fingerprint(const uint8_t *key, char *out)
{
    static const char digits[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t len = (size_t)snprintf(out, FINGERPRINT_MAX, "SHA256:");
    uint32_t bits = 0;
    unsigned have = 0;
    for (size_t at = 0; at < NESP_TERM_KEY_SIZE; at++) {
        bits = bits << 8 | key[at];
        have += 8;
        while (have >= 6) {
            have -= 6;
            out[len++] = digits[(bits >> have) & 63];
        }
    }
    if (have > 0) {
        out[len++] = digits[(bits << (6 - have)) & 63];
    }
    out[len] = '\0';
}

static void settings_keep(nesp_term_t *term);

/* The entry is SSH's to this host and port. */
static bool entry_for(const nesp_term_entry_t *entry, const char *host, uint16_t port)
{
    return entry->protocol == NESP_TERM_SSH && entry->port == port
           && strcmp(entry->host, host) == 0;
}

/* The key trusted for this host and port: the settings', or else the phone
 * book's, however the host came to be on the settings screen (chosen from
 * the book, or typed). NULL: none, and the next login's is trusted. */
static const uint8_t *trusted_key(const nesp_term_t *term, const char *host, uint16_t port)
{
    const nesp_term_settings_t *settings = &term->settings;
    if (entry_for(&settings->now, host, port) && settings->now.known) {
        return settings->now.key;
    }
    for (unsigned at = 0; at < settings->count && at < NESP_TERM_BOOK; at++) {
        if (entry_for(&settings->book[at], host, port) && settings->book[at].known) {
            return settings->book[at].key;
        }
    }
    return NULL;
}

static void forget_key(nesp_term_entry_t *entry)
{
    entry->known = false;
    memset(entry->key, 0, sizeof(entry->key));
}

/* The settings' host, port or protocol changed: the key shown is the one the
 * phone book has for them, or none. */
static void sync_key(nesp_term_t *term)
{
    nesp_term_entry_t *now = &term->settings.now;
    forget_key(now);
    const uint8_t *key = trusted_key(term, now->host, now->port);
    if (key != NULL) {
        now->known = true;
        memcpy(now->key, key, sizeof(now->key));
    }
}

/* The key trusted for the settings' host and port removed, there and in the
 * phone book: the next login's is trusted, as after OpenSSH's ssh-keygen -R. */
static void remove_key(nesp_term_t *term)
{
    nesp_term_settings_t *settings = &term->settings;
    const nesp_term_entry_t now = settings->now;
    forget_key(&settings->now);
    for (unsigned at = 0; at < settings->count && at < NESP_TERM_BOOK; at++) {
        if (entry_for(&settings->book[at], now.host, now.port)) {
            forget_key(&settings->book[at]);
        }
    }
    term->settings_changed = true;
}

/* The server's key, the first time (none trusted for this host and port):
 * trusted from now on, in the settings and in the phone book's entries for
 * this host and port. */
static void trust_key(nesp_term_t *term, const uint8_t *key)
{
    nesp_term_settings_t *settings = &term->settings;
    for (unsigned at = 0; at <= settings->count && at <= NESP_TERM_BOOK; at++) {
        nesp_term_entry_t *entry = at < settings->count ? &settings->book[at] : &settings->now;
        if (entry_for(entry, term->host, term->port)) {
            entry->known = true;
            memcpy(entry->key, key, NESP_TERM_KEY_SIZE);
            term->settings_changed = true;
        }
    }
    settings_keep(term);
}

/* The server's key's fingerprint, said on the terminal where it can be
 * shown as it is: PETSCII's upper case set has no lower case. */
static void say_key(nesp_term_t *term, const char *what, const uint8_t *key)
{
    char text[FINGERPRINT_MAX];
    say(term, what);
    if (term->screen->emulation == NESP_TERM_PETSCII) {
        say(term, "ITS FINGERPRINT IS IN THE SETTINGS");
        return;
    }
    fingerprint(key, text);
    say(term, text);
}

/* An SSH session logged in, or refused: what the server's key was. */
static void ssh_news(nesp_term_t *term, uint8_t state)
{
    const nesp_hal_t *hal = term->hal;
    uint8_t key[NESP_TERM_KEY_SIZE];
    bool have = hal->ssh_key != NULL && hal->ssh_key(hal->ctx, key);
    if (state == NESP_TCP_KEY_CHANGED) {
        say(term, "THE SERVER'S KEY HAS CHANGED");
        if (have) {
            say_key(term, "ITS KEY NOW:", key);
        }
        say(term, "IF EXPECTED, FORGET IT IN THE SETTINGS");
        return;
    }
    if (state != NESP_TCP_OPEN || !have) {
        return;
    }
    if (trusted_key(term, term->host, term->port) == NULL) {
        trust_key(term, key);
        say_key(term, "THE SERVER'S KEY, TRUSTED FROM NOW ON:", key);
    }
}

void nesp_term_hang_up(nesp_term_t *term)
{
    const nesp_hal_t *hal = term->hal;
    if (term->link == NESP_TERM_IDLE) {
        return;
    }
    hal->tcp_close(hal->ctx);
    term->link = NESP_TERM_IDLE;
    answered(term);
    say(term, "HUNG UP");
}

/* --- a login's questions, at the terminal ------------------------------------------ */

/* What is asked: nothing, the user's name, or the server's prompt. */
enum { TERM_ANSWER_NONE, TERM_ANSWER_USER, TERM_ANSWER_SERVER };

/* Text of NESterm's own at the cursor, as say() writes it but with no new
 * line before or after: a prompt, and what is typed to it. */
static void local_text(nesp_term_t *term, const char *text)
{
    uint8_t line[2 * NESP_TERM_PROMPT_MAX];
    size_t len = 0;
    bool petscii = term->screen->emulation == NESP_TERM_PETSCII;
    for (const char *at = text; *at != '\0' && len < sizeof(line); at++) {
        uint8_t code = (uint8_t)*at;
        if (petscii && code == '\n') {
            continue;                   /* PETSCII's RETURN is CR alone */
        }
        if (petscii && code >= 'A' && code <= 'Z' && !term->screen->lower) {
            code = (uint8_t)(code | 0x20);
        }
        line[len++] = petscii && code != '\r' ? nesp_term_petscii_key(code, false, false) : code;
    }
    nesp_term_feed(term, line, len);
}

/* A question asked at the terminal, answered with what is typed until Enter. */
static void ask(nesp_term_t *term, uint8_t what, const char *prompt, bool echo)
{
    wipe(term->answer, sizeof(term->answer));
    term->answering = what;
    term->answer_echo = echo;
    local_text(term, prompt);
}

/* Nothing asked any more: what was typed wiped. */
static void answered(nesp_term_t *term)
{
    term->answering = TERM_ANSWER_NONE;
    wipe(term->answer, sizeof(term->answer));
}

/* The user's name, asked at each login as PuTTY asks it with none set. */
static void ask_user(nesp_term_t *term)
{
    char line[48];
    snprintf(line, sizeof(line), "SSH TO %.24s:%u", term->settings.now.host,
             (unsigned)term->settings.now.port);
    say(term, line);
    ask(term, TERM_ANSWER_USER, "login as: ", true);
}

/* A key typed while something is asked: true if it was the question's. */
static bool answer_key(nesp_term_t *term, uint8_t key)
{
    if (term->answering == TERM_ANSWER_NONE) {
        return false;
    }
    const nesp_hal_t *hal = term->hal;
    bool petscii = term->screen->emulation == NESP_TERM_PETSCII;
    size_t len = strlen(term->answer);
    if (key == NESP_KEY_ENTER) {
        local_text(term, "\r\n");
        uint8_t what = term->answering;
        if (what == TERM_ANSWER_USER) {
            const nesp_term_entry_t *now = &term->settings.now;
            char user[NESP_TERM_USER_MAX];
            snprintf(user, sizeof(user), "%s", term->answer);
            answered(term);
            if (!nesp_term_connect_ssh(term, now->host, now->port, user,
                                       trusted_key(term, now->host, now->port))) {
                say(term, "THIS NESP32 CANNOT CONNECT");
            }
        } else {
            if (hal->ssh_answer != NULL) {
                hal->ssh_answer(hal->ctx, term->answer);
            }
            answered(term);
        }
        return true;
    }
    if (key == NESP_KEY_ESCAPE) {
        /* Given up: the login, and so the connection, as an SSH client's ^C. */
        if (term->answering == TERM_ANSWER_USER) {
            answered(term);
            say(term, "NOT CONNECTED");
        } else {
            nesp_term_hang_up(term);
        }
        return true;
    }
    if (key == NESP_KEY_BACKSPACE || key == NESP_KEY_DELETE) {
        if (len > 0) {
            term->answer[len - 1] = '\0';
            static const uint8_t back[] = {'\b', ' ', '\b'};
            static const uint8_t petscii_delete[] = {0x14};
            nesp_term_feed(term, petscii ? petscii_delete : back,
                           petscii ? sizeof(petscii_delete) : sizeof(back));
        }
        return true;
    }
    size_t room = term->answering == TERM_ANSWER_USER ? NESP_TERM_USER_MAX
                                                      : sizeof(term->answer);
    if (key >= 0x20 && key <= 0x7E && len + 1 < room) {
        term->answer[len] = (char)key;
        term->answer[len + 1] = '\0';
        char shown[2] = {term->answer_echo ? (char)key : '*', '\0'};
        local_text(term, shown);
    }
    return true;                    /* nothing else typed goes anywhere while asked */
}

/* The connection's news, and what has come from the server, as far as the
 * terminal has room for it: the rest waits at the server. */
static void connection(nesp_term_t *term)
{
    const nesp_hal_t *hal = term->hal;
    if (term->link == NESP_TERM_IDLE) {
        return;
    }
    uint8_t state = hal->tcp_state(hal->ctx);
    if (term->link == NESP_TERM_CONNECTING) {
        if (state == NESP_TCP_CONNECTING) {
            char prompt[NESP_TERM_PROMPT_MAX];
            bool echo = false;
            if (term->protocol == NESP_TERM_SSH && hal->ssh_prompt != NULL
                && hal->ssh_prompt(hal->ctx, prompt, sizeof(prompt), &echo)) {
                prompt[sizeof(prompt) - 1] = '\0';
                ask(term, TERM_ANSWER_SERVER, prompt, echo);
            }
            return;
        }
        answered(term);
        if (state != NESP_TCP_OPEN && state != NESP_TCP_CLOSED) {
            term->link = NESP_TERM_IDLE;
            if (term->protocol == NESP_TERM_SSH) {
                ssh_news(term, state);
            }
            hal->tcp_close(hal->ctx);
            say(term, state == NESP_TCP_NO_HOST ? "NO SUCH HOST"
                      : state == NESP_TCP_LOGIN_FAILED ? "LOGIN REFUSED"
                      : state == NESP_TCP_SSH_FAILED ? "THE SSH SESSION FAILED"
                      : state == NESP_TCP_KEY_CHANGED ? "NOT LOGGED IN"
                      : "NO ANSWER");
            return;
        }
        term->link = NESP_TERM_ONLINE;
        if (term->protocol == NESP_TERM_SSH) {
            ssh_news(term, state);
            say(term, "LOGGED IN");
        } else {
            say(term, "CONNECTED");
        }
        if (term->protocol == NESP_TERM_TELNET) {
            uint8_t emulation = term->screen->emulation;
            nesp_telnet_begin(&term->telnet, (uint8_t)columns_of(emulation), NESP_TERM_ROWS,
                              type_of(emulation, NESP_TERM_TELNET));
        }
    }
    uint8_t chunk[256];
    size_t room = nesp_term_room(term);
    size_t count = hal->tcp_recv(hal->ctx, chunk, room < sizeof(chunk) ? room : sizeof(chunk));
    if (term->protocol == NESP_TERM_TELNET) {
        size_t data = 0;
        for (size_t at = 0; at < count; at++) {
            int byte = nesp_telnet_in(&term->telnet, chunk[at]);
            if (byte >= 0) {
                chunk[data++] = (uint8_t)byte;
            }
        }
        count = data;
    }
    nesp_term_feed(term, chunk, count);
    flush_out(term);
    if ((state == NESP_TCP_CLOSED || state == NESP_TCP_FAILED) && count == 0) {
        term->link = NESP_TERM_IDLE;
        hal->tcp_close(hal->ctx);
        say(term, state == NESP_TCP_CLOSED ? "DISCONNECTED" : "THE CONNECTION DROPPED");
    }
}

/* --- the settings screen ---------------------------------------------------------- */

/* The display speed's choices, in characters a second: 0 is as fast as the
 * console draws. None faster than 2400 baud: the console draws some 120 to
 * 370 characters a second (1200 to 3600 baud's worth), so a faster one
 * could only slow it (9600 did, its pages' colours chosen again as they
 * trickled in). */
static const uint16_t speeds[] = {0, 30, 120, 240};
static const char *const speed_names[] = {
    "Maximum", "300 baud", "1200 baud", "2400 baud",
};
#define SPEEDS (sizeof(speeds) / sizeof(*speeds))

/* Its lines, top to bottom, and where each is. Key is SSH's, shown only
 * when the protocol is. */
enum {
    ITEM_HOST, ITEM_PORT, ITEM_PROTOCOL, ITEM_KEY, ITEM_EMULATION, ITEM_SPEED,
    ITEM_ECHO, ITEM_ENTER,
    ITEM_CONNECT, ITEM_BACK, ITEM_SAVE,
    ITEM_ENTRY,                     /* and one for each of the book's entries */
    ITEMS = ITEM_ENTRY + NESP_TERM_BOOK,
};
#define VALUE_COLUMN 13
#define ROW_SAID 23
#define ARROW_LEFT '<'                  /* round a setting that Left and Right change */
#define ARROW_RIGHT '>'

static const char *const item_names[ITEM_ENTRY] = {
    "Host", "Port", "Protocol", "Key", "Terminal", "Speed", "Echo", "Enter",
    "Connect", "Back to the terminal", "Save to the phone book",
};

/* The Protocol line's choices, in the order Right takes them. */
static const char *const protocol_names[NESP_TERM_PROTOCOLS] = {"Telnet", "Raw TCP", "SSH"};
static const uint8_t protocol_order[NESP_TERM_PROTOCOLS] = {
    NESP_TERM_TELNET, NESP_TERM_SSH, NESP_TERM_RAW,
};

/* A controller's buttons, as WRITES brings them. */
#define PAD_A 0x80
#define PAD_B 0x40
#define PAD_SELECT 0x20
#define PAD_START 0x10
#define PAD_UP 0x08
#define PAD_DOWN 0x04
#define PAD_LEFT 0x02
#define PAD_RIGHT 0x01

static bool ssh_shown(const nesp_term_t *term)
{
    return term->settings.now.protocol == NESP_TERM_SSH;
}

/* The settings' lines go one under another, SSH's only when shown. */
static unsigned item_row(const nesp_term_t *term, unsigned item)
{
    if (item < ITEM_CONNECT) {
        bool past_ssh = item > ITEM_KEY && !ssh_shown(term);
        return 2 + item - (past_ssh ? 1u : 0u);
    }
    if (item < ITEM_ENTRY) {
        return 11 + item - ITEM_CONNECT;
    }
    return 17 + item - ITEM_ENTRY;
}

static bool item_there(const nesp_term_t *term, unsigned item)
{
    if (item >= ITEM_ENTRY) {
        return item - ITEM_ENTRY < term->settings.count;
    }
    if (item == ITEM_KEY) {
        return ssh_shown(term);
    }
    return item < ITEMS;
}

/* Left and Right change it. */
static bool item_changes(unsigned item)
{
    return item == ITEM_PROTOCOL || (item >= ITEM_EMULATION && item <= ITEM_ENTER);
}

/* As much of a typed value as the line has room for: its end, where it is typed. */
static const char *end_shown(const char *text)
{
    size_t len = strlen(text);
    return len > 26 ? text + len - 26 : text;
}

static void menu_text(nesp_term_screen_t *screen, unsigned row, unsigned column,
                      const char *text, bool reversed)
{
    for (; *text != '\0' && column < NESP_TERM_COLUMNS; text++, column++) {
        screen->menu_cells[row][column] = (uint8_t)(*text | (reversed ? NESP_TERM_REVERSED : 0));
    }
}

/* The Terminal line's choices, by emulation (NESP_TERM_*). */
static const char *const emulation_names[NESP_TERM_EMULATIONS] = {
    "PETSCII/40", "ASCII/40", "ASCII/80", "ANSI/80",
};

static const char *emulation_name(uint8_t emulation)
{
    return emulation < NESP_TERM_EMULATIONS ? emulation_names[emulation] : "?";
}

static void entry_text(const nesp_term_entry_t *entry, char *out, size_t max)
{
    snprintf(out, max, "%.20s:%u %s", entry->host, (unsigned)entry->port,
             emulation_name(entry->emulation));
}

static const char *protocol_name(uint8_t protocol)
{
    return protocol < NESP_TERM_PROTOCOLS ? protocol_names[protocol] : "?";
}

/* The settings screen as it stands, into its cells. */
static void menu_draw(nesp_term_t *term)
{
    nesp_term_screen_t *screen = term->screen;
    const nesp_term_settings_t *settings = &term->settings;
    const nesp_term_entry_t *now = &settings->now;
    char value[NESP_TERM_COLUMNS + 1];
    char key_text[FINGERPRINT_MAX];
    static uint8_t before[NESP_TERM_ROWS][NESP_TERM_COLUMNS];
    uint8_t cursor_before[3] = {screen->menu_cursor, screen->menu_row, screen->menu_column};
    memcpy(before, screen->menu_cells, sizeof(before));
    memset(screen->menu_cells, BLANK, sizeof(screen->menu_cells));
    for (unsigned column = 0; column < NESP_TERM_COLUMNS; column++) {
        screen->menu_cells[0][column] = BLANK | NESP_TERM_REVERSED;
    }
    if (now->known) {
        fingerprint(now->key, key_text);
    }
    menu_text(screen, 0, 1, "NESterm settings", true);
    menu_text(screen, 0, 28, term->link == NESP_TERM_ONLINE ? "  online" : "", true);
    for (unsigned item = 0; item < ITEM_ENTRY; item++) {
        if (!item_there(term, item)) {
            continue;
        }
        const char *name = item_names[item];
        if (item == ITEM_CONNECT && term->link != NESP_TERM_IDLE) {
            name = "Hang up";
        }
        unsigned row = item_row(term, item);
        menu_text(screen, row, 2, name, false);
        value[0] = '\0';
        switch (item) {
        case ITEM_HOST:
            snprintf(value, sizeof(value), "%.26s", end_shown(now->host));
            break;
        case ITEM_PORT:
            snprintf(value, sizeof(value), "%u", (unsigned)now->port);
            break;
        case ITEM_PROTOCOL:
            snprintf(value, sizeof(value), "%s", protocol_name(now->protocol));
            break;
        case ITEM_KEY:
            /* Its start: the whole of it at the foot, when the line is chosen. */
            snprintf(value, sizeof(value), "%.24s%s", now->known ? key_text : "(not set)",
                     now->known ? ".." : "");
            break;
        case ITEM_EMULATION:
            snprintf(value, sizeof(value), "%s", emulation_name(now->emulation));
            break;
        case ITEM_SPEED:
            snprintf(value, sizeof(value), "%s", speed_names[settings->speed]);
            break;
        case ITEM_ECHO:
            snprintf(value, sizeof(value), "%s", settings->echo ? "On" : "Off");
            break;
        case ITEM_ENTER:
            snprintf(value, sizeof(value), "%s", settings->crlf ? "CR and LF" : "CR");
            break;
        default:
            break;
        }
        menu_text(screen, row, VALUE_COLUMN, value, false);
        if (item == term->menu_item && item_changes(item)) {
            /* Left and Right change it: arrows round it say so. */
            size_t end = VALUE_COLUMN + strlen(value) + 1;
            screen->menu_cells[row][VALUE_COLUMN - 2] = ARROW_LEFT;
            if (end < NESP_TERM_COLUMNS) {
                screen->menu_cells[row][end] = ARROW_RIGHT;
            }
        }
    }
    menu_text(screen, 16, 0, "Phone book", false);
    for (unsigned at = 0; at < settings->count; at++) {
        entry_text(&settings->book[at], value, sizeof(value));
        menu_text(screen, item_row(term, ITEM_ENTRY + at), 2, value, false);
    }
    if (settings->count == 0) {
        menu_text(screen, 17, 2, "(empty)", false);
    }
    unsigned item = term->menu_item;
    unsigned row = item_row(term, item);
    screen->menu_cells[row][0] = '>';
    screen->menu_cursor = item == ITEM_HOST || item == ITEM_PORT;
    screen->menu_row = (uint8_t)row;
    if (item == ITEM_PORT) {
        snprintf(value, sizeof(value), "%u", (unsigned)now->port);
        screen->menu_column = (uint8_t)(VALUE_COLUMN + strlen(value));
    } else {
        screen->menu_column = (uint8_t)(VALUE_COLUMN + strlen(end_shown(now->host)));
    }
    /* What was said, or a hint for the line chosen: on Connect, how to come
     * back here; on a phone book entry, what can be done with it; on Key,
     * the whole of the key, and what Delete does. */
    const char *said = term->menu_said;
    {
        if (!said[0] && item >= ITEM_ENTRY) {
            said = "Enter: Connect  Delete: Remove entry";
        } else if (!said[0] && item == ITEM_CONNECT && term->link == NESP_TERM_IDLE) {
            said = "Ctrl-Esc: Return to Menu";
        } else if (!said[0] && item == ITEM_KEY && now->known) {
            /* Its 50 characters on two lines, and what Delete does. */
            said = key_text;
            snprintf(value, sizeof(value), "%s   Delete: Remove key",
                     key_text + NESP_TERM_COLUMNS);
            menu_text(screen, ROW_SAID + 1, 0, value, false);
        } else if (!said[0] && item == ITEM_KEY) {
            said = "Trusted at the first login";
        }
        menu_text(screen, ROW_SAID, 0, said, false);
    }
    if (screen->menu_column >= NESP_TERM_COLUMNS) {
        screen->menu_column = NESP_TERM_COLUMNS - 1;
    }
    uint8_t cursor_after[3] = {screen->menu_cursor, screen->menu_row, screen->menu_column};
    if (memcmp(before, screen->menu_cells, sizeof(before)) != 0
        || memcmp(cursor_before, cursor_after, sizeof(cursor_after)) != 0) {
        screen->console.at.settled = false;
    }
}

static void menu_say(nesp_term_t *term, const char *text)
{
    snprintf(term->menu_said, sizeof(term->menu_said), "%s", text);
}

static void settings_keep(nesp_term_t *term)
{
    const nesp_hal_t *hal = term->hal;
    if (term->settings_changed && hal->term_settings_keep != NULL) {
        hal->term_settings_keep(hal->ctx, &term->settings);
    }
    term->settings_changed = false;
}

static void menu_open(nesp_term_t *term)
{
    term->screen->menu_on = true;
    /* Drawn again even if its text is what it was when last shown: the
     * console shows the terminal's now, which goes first. */
    term->screen->wipes++;
    term->screen->console.at.settled = false;
    term->menu_said[0] = '\0';
    if (term->link != NESP_TERM_IDLE) {
        term->menu_item = ITEM_BACK;    /* online: back to it, not hang up, first */
    } else if (!item_there(term, term->menu_item)) {
        term->menu_item = ITEM_HOST;
    }
    menu_draw(term);
}

/* Back to the terminal, with what has changed taken at once. */
static void menu_close(nesp_term_t *term)
{
    nesp_term_screen_t *screen = term->screen;
    if (screen->emulation != term->settings.now.emulation) {
        /* The cells' codes are another emulation's: the screen starts clean,
         * and the server is told its new width. */
        bool resized = columns_of(screen->emulation) != columns_of(term->settings.now.emulation);
        screen->emulation = term->settings.now.emulation;
        ansi_reset(screen);
        clear_screen(screen);
        if (resized && term->link == NESP_TERM_ONLINE && term->protocol == NESP_TERM_TELNET) {
            nesp_telnet_resize(&term->telnet, (uint8_t)width(screen), NESP_TERM_ROWS);
            flush_out(term);
        }
        if (resized && term->link == NESP_TERM_ONLINE && term->protocol == NESP_TERM_SSH
            && term->hal->ssh_resize != NULL) {
            term->hal->ssh_resize(term->hal->ctx, (uint8_t)width(screen), NESP_TERM_ROWS);
        }
    }
    screen->menu_on = false;
    screen->wipes++;
    screen->console.at.settled = false;
    settings_keep(term);
    pump(term);
}

static void menu_move(nesp_term_t *term, int step)
{
    unsigned item = term->menu_item;
    do {
        item = (item + ITEMS + (unsigned)step) % ITEMS;
    } while (!item_there(term, item));
    term->menu_item = (uint8_t)item;
    term->menu_said[0] = '\0';         /* what was said was of the line left */
}

static void menu_change(nesp_term_t *term, int step)
{
    nesp_term_settings_t *settings = &term->settings;
    nesp_term_entry_t *now = &settings->now;
    switch (term->menu_item) {
    case ITEM_PROTOCOL: {
        unsigned at = 0;
        while (at < NESP_TERM_PROTOCOLS && protocol_order[at] != now->protocol) {
            at++;
        }
        uint8_t was = now->protocol;
        do {
            at = (at + NESP_TERM_PROTOCOLS + (unsigned)step) % NESP_TERM_PROTOCOLS;
        } while (protocol_order[at] == NESP_TERM_SSH && term->hal->ssh_open == NULL);
        now->protocol = protocol_order[at];
        /* The port each is usually on, if it was the other's. */
        if (now->protocol == NESP_TERM_SSH && now->port == 23) {
            now->port = 22;
        } else if (was == NESP_TERM_SSH && now->port == 22) {
            now->port = 23;
        }
        sync_key(term);
        break;
    }
    case ITEM_EMULATION:
        now->emulation = (uint8_t)((now->emulation % NESP_TERM_EMULATIONS + NESP_TERM_EMULATIONS
                                    + (unsigned)step) % NESP_TERM_EMULATIONS);
        break;
    case ITEM_SPEED:
        settings->speed = (uint8_t)((settings->speed + SPEEDS + (unsigned)step) % SPEEDS);
        break;
    case ITEM_ECHO:
        settings->echo = !settings->echo;
        break;
    case ITEM_ENTER:
        settings->crlf = !settings->crlf;
        break;
    default:
        return;
    }
    term->settings_changed = true;
}

static void menu_save(nesp_term_t *term)
{
    nesp_term_settings_t *settings = &term->settings;
    if (settings->now.host[0] == '\0') {
        menu_say(term, "Type a host first.");
        return;
    }
    unsigned at = 0;
    while (at < settings->count && (strcmp(settings->book[at].host, settings->now.host) != 0
                                    || settings->book[at].port != settings->now.port)) {
        at++;
    }
    if (at == NESP_TERM_BOOK) {
        menu_say(term, "The phone book is full.");
        return;
    }
    settings->book[at] = settings->now;
    if (at == settings->count) {
        settings->count++;
    }
    term->settings_changed = true;
    /* Kept now, not only on leaving the settings: "Saved." is so even if
     * the nesp32 is reset before then. The other settings wait for the
     * leaving, as typing a host would otherwise write the flash at each
     * key. */
    settings_keep(term);
    menu_say(term, "Saved.");
}

/* Connect, from the settings screen: the terminal's, on a clean screen. */
static void call(nesp_term_t *term)
{
    const nesp_term_entry_t *now = &term->settings.now;
    /* A new call starts on a clean screen: what was on it, any lines
     * kept for the console behind it, and the last call's text still
     * waiting (held while the settings showed) are not drawn first. */
    term->screen->waiting_count = 0;
    for (uint32_t line = term->screen->console.at.shown; line < term->screen->top; line++) {
        clear_line(term->screen, line);
    }
    clear_screen(term->screen);
    menu_close(term);
    answered(term);
    bool begun;
    if (now->protocol == NESP_TERM_SSH) {
        ask_user(term);                 /* and connects once it is typed */
        return;
    }
    begun = nesp_term_connect(term, now->host, now->port, now->protocol);
    if (!begun) {
        say(term, "THIS NESP32 CANNOT CONNECT");
    }
}

static void menu_do(nesp_term_t *term)
{
    nesp_term_settings_t *settings = &term->settings;
    unsigned item = term->menu_item;
    switch (item) {
    case ITEM_CONNECT:
        if (term->link != NESP_TERM_IDLE) {
            nesp_term_hang_up(term);
            menu_say(term, "Hung up.");
            return;
        }
        if (settings->now.host[0] == '\0') {
            menu_say(term, "Type a host first.");
            return;
        }
        if (settings->now.protocol == NESP_TERM_SSH && term->hal->ssh_open == NULL) {
            menu_say(term, "This nesp32 has no SSH.");
            return;
        }
        call(term);
        return;
    case ITEM_BACK:
        menu_close(term);
        return;
    case ITEM_SAVE:
        menu_save(term);
        return;
    default:
        break;
    }
    if (item >= ITEM_ENTRY) {
        settings->now = settings->book[item - ITEM_ENTRY];
        term->settings_changed = true;
        term->menu_item = ITEM_CONNECT;
        menu_say(term, "");
        return;
    }
    menu_move(term, 1);             /* on a setting: the next line */
}

/* A key typed into a line of text: true if it changed it. */
static bool typed_into(char *text, size_t size, uint8_t key)
{
    size_t len = strlen(text);
    if (key == NESP_KEY_BACKSPACE || key == NESP_KEY_DELETE) {
        if (len == 0) {
            return false;
        }
        text[len - 1] = '\0';
        return true;
    }
    if (key > 0x20 && key <= 0x7E && len + 1 < size) {
        text[len] = (char)key;
        text[len + 1] = '\0';
        return true;
    }
    return false;
}

/* A key typed at the settings screen. */
static void menu_key(nesp_term_t *term, uint8_t key)
{
    nesp_term_settings_t *settings = &term->settings;
    nesp_term_entry_t *now = &settings->now;
    unsigned item = term->menu_item;
    switch (key) {
    case NESP_KEY_UP:
        menu_move(term, -1);
        return;
    case NESP_KEY_DOWN:
    case NESP_KEY_TAB:
        menu_move(term, 1);
        return;
    case NESP_KEY_LEFT:
        menu_change(term, -1);
        return;
    case NESP_KEY_RIGHT:
        menu_change(term, 1);
        return;
    case NESP_KEY_ENTER:
    case NESP_KEY_START:
        menu_do(term);
        return;
    case NESP_KEY_ESCAPE:
    case NESP_KEY_SELECT:
        menu_close(term);
        return;
    case NESP_KEY_DELETE:
        if (item >= ITEM_ENTRY) {
            unsigned at = item - ITEM_ENTRY;
            memmove(&settings->book[at], &settings->book[at + 1],
                    (settings->count - at - 1) * sizeof(*settings->book));
            settings->count--;
            term->settings_changed = true;
            settings_keep(term);        /* the book at once, as Save keeps it */
            if (!item_there(term, term->menu_item)) {
                menu_move(term, -1);
            }
            menu_say(term, "Taken out of the phone book.");
            return;
        }
        if (item == ITEM_KEY && now->known) {
            remove_key(term);
            menu_say(term, "Removed: the next login's is trusted.");
            return;
        }
        break;
    default:
        break;
    }
    if (item == ITEM_HOST) {
        if (!typed_into(now->host, sizeof(now->host), key)) {
            return;
        }
        sync_key(term);
        term->settings_changed = true;
    } else if (item == ITEM_PORT) {
        if (key == NESP_KEY_BACKSPACE || key == NESP_KEY_DELETE) {
            now->port = (uint16_t)(now->port / 10);
        } else if (key >= '0' && key <= '9' && now->port * 10u + (key - '0') <= 65535u) {
            now->port = (uint16_t)(now->port * 10 + (key - '0'));
        } else {
            return;
        }
        sync_key(term);
        term->settings_changed = true;
    }
}

/* The controller's buttons pressed since the last tick. */
static void buttons(nesp_term_t *term)
{
    uint8_t pressed = term->pad & (uint8_t)~term->pad_seen;
    term->pad_seen = term->pad;
    if (pressed == 0) {
        return;
    }
    if (!term->screen->menu_on) {
        if (pressed & PAD_SELECT) {
            menu_open(term);
        }
        return;
    }
    if (pressed & (PAD_SELECT | PAD_B)) {
        menu_close(term);
        return;
    }
    if (pressed & PAD_UP) {
        menu_move(term, -1);
    }
    if (pressed & PAD_DOWN) {
        menu_move(term, 1);
    }
    if (pressed & PAD_LEFT) {
        menu_change(term, -1);
    }
    if (pressed & PAD_RIGHT) {
        menu_change(term, 1);
    }
    if (pressed & (PAD_A | PAD_START)) {
        menu_do(term);
    }
}

/* The phone book a nesp32 starts with, one that has kept no settings yet.
 * One that has kept them (any setting changed, or an entry saved or taken
 * out) keeps its own book: these are never added to it. */
static const struct {
    const char *host;
    uint16_t port;
} book_default[] = {
    {"petscii.retrobits.tv", 64128},
    {"theoldnet.com", 6400},
    {"8bitatari.com", 23},
};

static void settings_default(nesp_term_t *term)
{
    nesp_term_settings_t *settings = &term->settings;
    unsigned count = sizeof(book_default) / sizeof(book_default[0]);
    for (unsigned at = 0; at < count && at < NESP_TERM_BOOK; at++) {
        nesp_term_entry_t *entry = &settings->book[at];
        memset(entry, 0, sizeof(*entry));
        snprintf(entry->host, sizeof(entry->host), "%s", book_default[at].host);
        entry->port = book_default[at].port;
        entry->protocol = NESP_TERM_TELNET;
        entry->emulation = NESP_TERM_PETSCII;
        settings->count = (uint8_t)(at + 1);
    }
}

/* The settings, as kept, at the first tick (the hal's reads are a tick's). */
static void settings_read(nesp_term_t *term)
{
    const nesp_hal_t *hal = term->hal;
    if (term->settings_read) {
        return;
    }
    term->settings_read = true;
    nesp_term_settings_t kept;
    if (hal->term_settings_last != NULL && hal->term_settings_last(hal->ctx, &kept)
        && kept.count <= NESP_TERM_BOOK) {
        if (kept.speed >= SPEEDS) {
            kept.speed = 0;             /* one no longer offered (9600): Maximum */
        }
        for (unsigned at = 0; at <= kept.count; at++) {
            nesp_term_entry_t *entry = at < kept.count ? &kept.book[at] : &kept.now;
            entry->host[NESP_TERM_HOST_MAX - 1] = '\0';
            if (entry->protocol >= NESP_TERM_PROTOCOLS) {
                entry->protocol = NESP_TERM_TELNET;
            }
        }
        term->settings = kept;
    } else {
        settings_default(term);
    }
}

/* The display speed's allowance, a tick's worth more. */
static void allow(nesp_term_t *term, uint32_t now_ms)
{
    uint16_t speed = speeds[term->settings.speed];
    if (speed == 0) {
        term->allowed_ms = now_ms;
        return;
    }
    uint32_t more = (now_ms - term->allowed_ms) * speed / 1000;
    if (more == 0) {
        return;
    }
    term->allowed_ms += more * 1000 / speed;
    term->allowance += more;
    if (term->allowance > speed / 10u + 1) {
        term->allowance = speed / 10u + 1;     /* no more than a tenth of a second's at once */
    }
    pump(term);
}

/* --- the keys ------------------------------------------------------------------- */

/* What a key sends, into bytes: how many. */
static size_t key_bytes(const nesp_term_t *term, uint8_t key, bool ctrl, bool alt,
                        uint8_t *bytes)
{
    if (term->screen->emulation == NESP_TERM_PETSCII) {
        bytes[0] = nesp_term_petscii_key(key, ctrl, alt);
        return bytes[0] != 0;
    }
    if (alt) {
        return 0;
    }
    if (term->screen->emulation == NESP_TERM_ANSI80 && !ctrl) {
        /* The keys with no character, as ANSI BBSes and their terminals have them. */
        static const struct {
            uint8_t key;
            const char *sends;
        } ansi_keys[] = {
            {NESP_KEY_UP, "\x1b[A"},     {NESP_KEY_DOWN, "\x1b[B"},
            {NESP_KEY_RIGHT, "\x1b[C"},  {NESP_KEY_LEFT, "\x1b[D"},
            {NESP_KEY_HOME, "\x1b[H"},   {NESP_KEY_SHIFT_HOME, "\x1b[K"},
            {NESP_KEY_INSERT, "\x1b[@"}, {NESP_KEY_DELETE, "\x1b[3~"},
            {NESP_KEY_PAGE_UP, "\x1b[V"}, {NESP_KEY_PAGE_DOWN, "\x1b[U"},
            {NESP_KEY_F1, "\x1bOP"},     {NESP_KEY_F2, "\x1bOQ"},
            {NESP_KEY_F3, "\x1bOR"},     {NESP_KEY_F4, "\x1bOS"},
        };
        for (size_t at = 0; at < sizeof(ansi_keys) / sizeof(*ansi_keys); at++) {
            if (ansi_keys[at].key == key) {
                size_t len = strlen(ansi_keys[at].sends);
                memcpy(bytes, ansi_keys[at].sends, len);
                return len;
            }
        }
    }
    if (ctrl) {
        bool letter = (key >= 'a' && key <= 'z') || (key >= 'A' && key <= 'Z');
        bytes[0] = (uint8_t)((key | 0x20) - 'a' + 1);
        return letter;
    }
    switch (key) {
    case NESP_KEY_ENTER:
        bytes[0] = '\r';
        bytes[1] = '\n';
        return term->link == NESP_TERM_ONLINE && !term->settings.crlf ? 1 : 2;
    /* Backspace DEL, as xterm and Linux's console send it: Linux's erase
       character, and BBSes take it as they take BS (Ctrl and H). Delete is
       DEL too in ASCII; ANSI's is VT220's, above. */
    case NESP_KEY_BACKSPACE:
    case NESP_KEY_DELETE:
        bytes[0] = 0x7F;
        return 1;
    case NESP_KEY_ESCAPE:
        bytes[0] = 0x1B;
        return 1;
    case NESP_KEY_TAB:
        bytes[0] = '\t';
        return 1;
    default:
        bytes[0] = key;
        return key >= 0x20 && key <= 0x7E;
    }
}

static void keys(nesp_term_t *term)
{
    const nesp_hal_t *hal = term->hal;
    if (hal->kbd_read == NULL) {
        return;
    }
    uint8_t typed[NESP_KBD_KEYS_MAX];
    size_t count = hal->kbd_read(hal->ctx, typed, sizeof(typed));
    bool ctrl = false;
    bool alt = false;
    for (size_t at = 0; at < count; at++) {
        uint8_t key = typed[at];
        if (key == NESP_KEY_WITH_CTRL) {
            ctrl = true;
            continue;
        }
        if (key == NESP_KEY_WITH_ALT) {
            alt = true;
            continue;
        }
        bool with_ctrl = ctrl;
        bool with_alt = alt;
        ctrl = false;
        alt = false;
        if (term->screen->menu_on) {
            if (!with_ctrl && !with_alt) {
                menu_key(term, key);
            }
            continue;
        }
        if (key == NESP_KEY_SELECT) {
            menu_open(term);
            continue;
        }
        if (!with_ctrl && !with_alt && answer_key(term, key)) {
            continue;                   /* a login's question's, never the server's */
        }
        /* Online, what is typed goes to the server, whose echo brings it
         * back. Otherwise it comes to the screen as an echo would. */
        bool online = term->link == NESP_TERM_ONLINE;
        uint8_t bytes[8];
        size_t len = key_bytes(term, key, with_ctrl, with_alt, bytes);
        if (online) {
            send_out(term, bytes, len);
        }
        if (term->screen->emulation != NESP_TERM_PETSCII && len == 1 && bytes[0] == 0x7F) {
            bytes[0] = '\b';                   /* DEL draws nothing; echoed, a step back */
        }
        if (online ? term->settings.echo : term->link == NESP_TERM_IDLE) {
            nesp_term_feed(term, bytes, len);
        }
    }
}

static void watch(nesp_term_t *term, uint32_t now_ms)
{
    const nesp_hal_t *hal = term->hal;
    if (hal->watch == NULL || now_ms - term->watched_ms < WATCH_MS) {
        return;
    }
    term->watched_ms = now_ms;
    nesp_term_screen_t *screen = term->screen;
    char line[224];
    snprintf(line, sizeof(line),
             "term: %lu batches, %lu bytes; %lu asked, %lu again, %lu smaller, %lu made when asked; "
             "%lu lines behind, %u bytes waiting; demo %u a second",
             (unsigned long)term->batches, (unsigned long)term->bytes,
             (unsigned long)term->asks, (unsigned long)term->agains,
             (unsigned long)term->smallers, (unsigned long)term->made_asked,
             (unsigned long)(screen->top - screen->console.at.shown),
             (unsigned)screen->waiting_count, (unsigned)term->demo_rate);
    hal->watch(hal->ctx, line);
    term->batches = 0;
    term->bytes = 0;
    term->asks = term->agains = term->smallers = term->made_asked = 0;
    if (hal->now_us != NULL) {
        /* The slowest of its work, to tell TERM's from the rest of the
         * board's when the link's ticks are long. */
        const uint32_t *t = term->slowest;
        snprintf(line, sizeof(line),
                 "term time: slowest tick %lu us, %lu over %u (keys %lu, connection %lu, "
                 "menu %lu, copy %lu, make %lu); slowest reply %lu us (copies %lu, make %lu)",
                 (unsigned long)t[TIME_TICK], (unsigned long)term->ticks_long,
                 (unsigned)TERM_TICK_LONG_US, (unsigned long)t[TIME_KEYS],
                 (unsigned long)t[TIME_CONNECTION], (unsigned long)t[TIME_MENU],
                 (unsigned long)t[TIME_TICK_COPY], (unsigned long)t[TIME_TICK_MAKE],
                 (unsigned long)t[TIME_REPLY], (unsigned long)t[TIME_REPLY_COPY],
                 (unsigned long)t[TIME_REPLY_MAKE]);
        hal->watch(hal->ctx, line);
        snprintf(line, sizeof(line),
                 "term make: most a batch spent on pump %lu us, head %lu, sprites planned %lu, "
                 "sprite rows %lu, lines %lu, steps %lu, cursor %lu; most steps in one %lu",
                 (unsigned long)t[TIME_PUMP], (unsigned long)t[TIME_HEAD],
                 (unsigned long)t[TIME_PLAN], (unsigned long)t[TIME_SPRITES],
                 (unsigned long)t[TIME_LINES], (unsigned long)t[TIME_STEP],
                 (unsigned long)t[TIME_CURSOR], (unsigned long)t[TIME_STEPS]);
        hal->watch(hal->ctx, line);
        snprintf(line, sizeof(line),
                 "term head: most a batch spent on setup %lu us, clears %lu, font %lu; colours: "
                 "look-ahead %lu, pixels counted %lu, tallied %lu, palettes searched %lu, "
                 "places picked %lu",
                 (unsigned long)t[TIME_SETUP], (unsigned long)t[TIME_CLEAR],
                 (unsigned long)t[TIME_FONT], (unsigned long)t[TIME_AHEAD],
                 (unsigned long)t[TIME_COUNT],
                 (unsigned long)t[TIME_TALLY], (unsigned long)t[TIME_SEARCH],
                 (unsigned long)t[TIME_PICK]);
        hal->watch(hal->ctx, line);
        memset(term->slowest, 0, sizeof(term->slowest));
        term->ticks_long = 0;
    }
    if (screen->waiting_count > 0 || term->out_len > 0) {
        /* Text not yet on the screen, or keys not yet sent: what holds it. */
        snprintf(line, sizeof(line),
                 "term held: menu %d, settled %d, prepared %d, holding %d, typing waits %d; "
                 "top %lu, console %lu, before %lu; speed %u, allowance %lu; link %u, out %u",
                 screen->menu_on, screen->console.at.settled, term->prepared, screen->holding,
                 screen->typing_waits, (unsigned long)screen->top,
                 (unsigned long)screen->console.at.shown, (unsigned long)screen->before.at.shown,
                 (unsigned)term->settings.speed, (unsigned long)term->allowance,
                 (unsigned)term->link, (unsigned)term->out_len);
        hal->watch(hal->ctx, line);
    }
}

static bool tick(void *ctx, uint32_t now_ms)
{
    nesp_term_t *term = ctx;
    if (term->screen == NULL) {
        return false;
    }
    uint32_t from = clock_us(term);
    settings_read(term);
    uint32_t at = clock_us(term);
    keys(term);
    buttons(term);
    timed(term, TIME_KEYS, at);
    allow(term, now_ms);
    at = clock_us(term);
    connection(term);
    timed(term, TIME_CONNECTION, at);
    demo(term, now_ms);
    if (term->screen->answer_len) {
        /* What the terminal answered the server (where its cursor is). */
        send_out(term, term->screen->answer, term->screen->answer_len);
        flush_out(term);
        term->screen->answer_len = 0;
    }
    if (term->screen->menu_on) {
        at = clock_us(term);
        menu_draw(term);
        timed(term, TIME_MENU, at);
    }
    watch(term, now_ms);
    term->ticked = true;
    prepare(term);
    term->ticks_long += timed(term, TIME_TICK, from) > TERM_TICK_LONG_US;
    return term->demo_rate != 0 || term->link != NESP_TERM_IDLE;
}

static void activate(void *ctx)
{
    nesp_term_t *term = ctx;
    if (term->screen == NULL) {
        term->screen = term->hal->alloc(term->hal->ctx, sizeof(*term->screen));
        if (term->screen == NULL) {
            return;
        }
        memset(term->screen, 0, sizeof(*term->screen));
        memset(term->screen->cells, BLANK, sizeof(term->screen->cells));
        memset(term->screen->colours, FIRST_COLOUR, sizeof(term->screen->colours));
        term->screen->colour = FIRST_COLOUR;
        term->screen->emulation = term->emulation;
        ansi_reset(term->screen);
    }
    forget_console(term->screen);
    term->sent = 0;
    term->batch_len = 0;
    term->prepared = false;
    term->asked_room = term->asked_work = 0;
    term->clears_seen = term->screen->clears;
    term->hold_on = false;
    memset(term->came, 0, sizeof(term->came));
    term->screen->holding = false;
    term->demo_rate = term->demo_first;
    term->demo_started = false;
    /* The settings screen first, unless a connection is up: drawn at the
     * first tick. */
    term->screen->menu_on = term->menu_first && term->link == NESP_TERM_IDLE;
    if (term->screen->menu_on) {
        term->demo_rate = 0;
    }
}

void nesp_term_service(nesp_service_t *service, nesp_term_t *term, const nesp_hal_t *hal)
{
    memset(term, 0, sizeof(*term));
    term->hal = hal;
    term->demo_first = 0;           /* the demo is the tests' alone (host_term_demo) */
    term->menu_first = true;
    term->settings.now.port = 23;
    memset(service, 0, sizeof(*service));
    service->id = NESP_SVC_TERM;
    service->name = "TERM";
    service->activate = activate;
    service->handle = handle;
    service->tick = tick;
    service->ctx = term;
}
