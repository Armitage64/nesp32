/* TERM: NESterm's screen (apps/nesterm/PLAN.md, docs/PROTOCOL.md).
 *
 * The terminal is 40 by 25 characters of 6 by 8 pixels: 240 by 200, 30 by
 * 25 tiles. The console draws the characters, from its own font; this
 * says which, and where. It asks once a frame for a batch, draws it
 * before its split, makes its writes in the next vblank, and says in its
 * next request which batch it has taken. The nesp32 keeps a copy of what
 * the console's screen shows after every batch sent, and each batch is
 * what brings that copy nearer to the screen the terminal has.
 *
 * The screen on the console:
 *
 * - Nametable 0 is a ring of 30 rows, scrolled by the hardware: 2 border
 *   rows, the 25 of text, 3 of border. Line n of the terminal (counted
 *   from its start) is always in ring row (n + 2) % 30, and a line
 *   scrolled is the scroll one row on. Border rows are blank in the
 *   nametable, always: a row's names are cleared as it leaves the text.
 * - Columns 1 to 30 are the text. Column 0 is blank, and column 31 has
 *   the mark that sprite 0 hits, in every row.
 * - A line is 10 groups of 4 characters, and a group is 3 tiles: the
 *   console's unit of drawing. Given its 4 codes it draws its 3 tiles and
 *   writes their 3 names in one vblank.
 * - The top TERM_SPLIT rows of text are drawn from the first pattern
 *   table, the rest from the second: the console changes table at sprite
 *   0's hit, on the last line of the top rows, a place on the screen that
 *   does not move.
 * - Each tile holds two pictures of one bit a pixel, one in each plane.
 *   A square of 16 by 16 pixels has a palette that shows one plane: the
 *   squares alternate, as a chessboard, and so the attributes never
 *   change.
 * - Each ring row has its own TERM_ROW_TILES tile numbers, the same in
 *   both pattern tables, and a tile of the row is always the same number
 *   and plane. So a group's names are its tiles' numbers, or 0 (the blank
 *   tile) where it is blank. Rows n and n + 15 share numbers, and are
 *   never in the same table on the screen.
 *
 * So a line scrolled moves no row's names. The one row that crosses the
 * split, from the bottom table to the top, has its groups drawn in the
 * top table first, where its numbers are free; then one batch clears the
 * names of the row leaving the top and moves the scroll, in one vblank.
 *
 * A batch is runs, each a byte saying what it is (TERM_RUN_*) and what it
 * takes: groups to draw, a copy to the PPU, a copy down a nametable
 * column, a fill, the scroll, the cursor sprite. The console says how
 * much of its vblank a batch may take (WORK, in groups) as well as how
 * many bytes it may be.
 */
#include <stdio.h>
#include <string.h>

#include "nesp_services.h"

/* Rows n and n + 15 of the ring share their tile numbers, so no table may
 * show more than 15 rows of text, nor the top one the row crossing into it
 * beside its own: */
_Static_assert(NESP_TERM_SPLIT >= NESP_TERM_ROWS - NESP_TERM_ROW_TILES
               && NESP_TERM_SPLIT <= NESP_TERM_ROW_TILES - 1,
               "a pattern table would show two rows that share tiles");
_Static_assert(NESP_TERM_HIT_Y == 8 * (NESP_TERM_TOP + NESP_TERM_SPLIT) - 2,
               "sprite 0's dot is on the last line of the top table's rows");
_Static_assert(NESP_TERM_GROUPS * NESP_TERM_CODES == NESP_TERM_COLUMNS, "a line is its groups");
_Static_assert(NESP_TERM_CODES == 4, "4 characters of 6 are 3 tiles of 8");

#define TILES 30                    /* across the text: 240 pixels */
#define TABLE 0x1000                /* the second pattern table's address */
#define NAMES 0x2000
#define ATTRIBUTES 0x23C0
#define PALETTE 0x3F00
#define HEAD 3                      /* a run's first byte, the address's low byte, the count */
#define GROUP_HEAD 4                /* a group run's: its kind, the row, the first group, the count */
#define STEP (HEAD + 1 + 2)         /* a step's fill of the names, and its scroll */
#define ROOM_LEAST (GROUP_HEAD + NESP_TERM_CODES + STEP)
#define BLANK 0x20                  /* the code of a space, ASCII's and a C64's screen code alike */
#define NO_CURSOR 0xFF
#define BACKGROUND 0x02             /* dark blue, and the text light blue, as a C64's */
#define TEXT 0x21
#define SQUARES 0x14                /* an attribute byte: the chessboard of palettes 0 and 1 */
#define LIGHT_BLUE 14               /* a C64's colour as it starts: TEXT */
#define WATCH_MS 2000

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

static const uint16_t demo_rates[] = {120, 240, 480, 960};
#define DEMO_RATE 240               /* 2400 baud */
#define DEMO_AHEAD 256              /* the most it keeps waiting for the terminal */

static const uint8_t spaces[NESP_TERM_CODES] = {BLANK, BLANK, BLANK, BLANK};

/* --- the batch being made ------------------------------------------------------ */

typedef struct {
    uint8_t *out;
    size_t len;
    size_t room;
    size_t work;                    /* what is left of the console's vblank, in groups */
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

/* The plane a tile of the text shows, by its ring row and its column of
 * the text (0 to 29: the nametable's 1 to 30). The console has the rest of
 * the layout, which tile each column is. */
static unsigned plane_of(unsigned row, unsigned column)
{
    return ((row >> 1) + ((column + 1) >> 1)) & 1;
}

/* --- the fixed part, sent first ------------------------------------------------ */

static const uint8_t palette[32] = {
    BACKGROUND, TEXT, BACKGROUND, TEXT,         /* palette 0 shows plane 0 */
    BACKGROUND, BACKGROUND, TEXT, TEXT,         /* palette 1 shows plane 1 */
    BACKGROUND, BACKGROUND, BACKGROUND, BACKGROUND,
    BACKGROUND, BACKGROUND, BACKGROUND, BACKGROUND,
    BACKGROUND, TEXT, TEXT, TEXT,               /* the sprites: the cursor */
    BACKGROUND, TEXT, TEXT, TEXT,
    BACKGROUND, TEXT, TEXT, TEXT,
    BACKGROUND, TEXT, TEXT, TEXT,
};

/* Tiles 1 and 2, the marks: a dot at the bottom left, in plane 0 and in
 * plane 1. A mark is in the right border column, in the square with the
 * text's column 29, and is the one with the dot in the plane its palette
 * does not show: lit for sprite 0's hit, and the background's colour. */
static const uint8_t marks[32] = {
    0, 0, 0, 0, 0, 0, 0, 0x80, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x80,
};

/* Tiles $FE and $FF of the second table, the sprites': sprite 0's dot at
 * its top left, and the cursor, a block as wide as a character. */
static const uint8_t sprites[32] = {
    0x80, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0xFC, 0xFC, 0xFC, 0xFC, 0xFC, 0xFC, 0xFC, 0xFC, 0, 0, 0, 0, 0, 0, 0, 0,
};

static uint8_t mark_of(unsigned row)
{
    unsigned shown = plane_of(row, TILES - 1);
    return (uint8_t)(NESP_TERM_MARK_TILE + 1 - shown);
}

typedef struct {
    uint8_t kind;
    uint16_t address;
    uint8_t count;
    const uint8_t *data;            /* NULL: a fill of value */
    uint8_t value;
} part_t;

enum { PART_PALETTE, PART_ATTRIBUTES, PART_MARKS_0, PART_MARKS_1, PART_SPRITES, PART_COLUMN,
       PART_SCROLL, PARTS };

/* Send what is left of the fixed part. True once all of it has gone. */
static bool send_setup(nesp_term_console_t *console, batch_t *batch)
{
    uint8_t column[NESP_TERM_RING];
    for (unsigned row = 0; row < NESP_TERM_RING; row++) {
        column[row] = mark_of(row);
    }
    const part_t parts[PARTS] = {
        {NESP_TERM_RUN_COPY, PALETTE, 32, palette, 0},
        {NESP_TERM_RUN_FILL, ATTRIBUTES, 64, NULL, SQUARES},
        {NESP_TERM_RUN_COPY, 16 * NESP_TERM_MARK_TILE, 32, marks, 0},
        {NESP_TERM_RUN_COPY, TABLE + 16 * NESP_TERM_MARK_TILE, 32, marks, 0},
        {NESP_TERM_RUN_COPY, TABLE + 16 * NESP_TERM_HIT_TILE, 32, sprites, 0},
        {NESP_TERM_RUN_DOWN, NAMES + 31, NESP_TERM_RING, column, 0},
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
            size_t step = part->kind == NESP_TERM_RUN_DOWN ? 32 : 1;
            size_t sent = copy(batch, part->kind, (uint16_t)(part->address + done * step),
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

/* --- groups -------------------------------------------------------------------- */

typedef uint8_t group_t[NESP_TERM_CODES];

static bool blank(const group_t codes)
{
    return memcmp(codes, spaces, NESP_TERM_CODES) == 0;
}

/* The piece a column of the text (0 to 29) of a ring row is, in a table:
 * its tile is the row's first and column / 2 after, in plane_of. */
static nesp_term_piece_t *piece_of(nesp_term_console_t *console, unsigned table, unsigned row,
                                   unsigned column)
{
    return &console->pieces[table][row % NESP_TERM_ROW_TILES][column / 2][plane_of(row, column)];
}

static bool piece_is(const nesp_term_piece_t *piece, const group_t codes, unsigned part)
{
    if (piece->part == NESP_TERM_NO_PART) {
        return blank(codes);
    }
    if (piece->part == NESP_TERM_STALE_PART) {
        return false;
    }
    return piece->part == part && memcmp(piece->codes, codes, NESP_TERM_CODES) == 0;
}

/* Whether a group of a ring row shows these codes in a table: its tiles
 * have drawn them, and its names are there; or they are blank, and its
 * names are not. */
static bool showing(nesp_term_console_t *console, unsigned row, unsigned table, unsigned group,
                    const group_t codes)
{
    if (!console->named[row][group]) {
        return blank(codes);
    }
    for (unsigned part = 0; part < 3; part++) {
        if (!piece_is(piece_of(console, table, row, 3 * group + part), codes, part)) {
            return false;
        }
    }
    return true;
}

/* Bring the groups of a ring row marked in `need` to `want`, in a table:
 * those to be blank by clearing their names, the rest drawn. Left to
 * right, as far as the batch goes. True if all of them are done. */
static bool send_row(nesp_term_console_t *console, batch_t *batch, unsigned row, unsigned table,
                     const group_t want[NESP_TERM_GROUPS], const bool need[NESP_TERM_GROUPS])
{
    unsigned group = 0;
    while (group < NESP_TERM_GROUPS) {
        if (!need[group]) {
            group++;
            continue;
        }
        bool clear = blank(want[group]);
        unsigned end = group + 1;
        if (clear) {                /* and over blank groups already clear: one fill */
            while (end < NESP_TERM_GROUPS && blank(want[end])
                   && (need[end] || !console->named[row][end])) {
                end++;
            }
        } else {
            while (end < NESP_TERM_GROUPS && need[end] && !blank(want[end])) {
                end++;
            }
        }
        unsigned count = end - group;
        if (clear) {
            if (!fill(batch, (uint16_t)(NAMES + 32 * row + 1 + 3 * group), (uint8_t)(3 * count),
                      0)) {
                return false;
            }
            memset(&console->named[row][group], false, count);
        } else {
            size_t room = batch->room - batch->len;
            size_t fit = room < GROUP_HEAD ? 0 : (room - GROUP_HEAD) / NESP_TERM_CODES;
            if (fit > batch->work) {
                fit = batch->work;
            }
            if (fit > count) {
                fit = count;
            }
            if (fit == 0) {
                return false;
            }
            batch->out[batch->len++] = NESP_TERM_RUN_GROUP;
            batch->out[batch->len++] = (uint8_t)(row | (table ? 0x80 : 0));
            batch->out[batch->len++] = (uint8_t)group;
            batch->out[batch->len++] = (uint8_t)fit;
            for (unsigned at = group; at < group + fit; at++) {
                memcpy(batch->out + batch->len, want[at], NESP_TERM_CODES);
                batch->len += NESP_TERM_CODES;
                for (unsigned part = 0; part < 3; part++) {
                    nesp_term_piece_t *piece = piece_of(console, table, row, 3 * at + part);
                    memcpy(piece->codes, want[at], NESP_TERM_CODES);
                    piece->part = (uint8_t)part;
                }
                console->named[row][at] = true;
            }
            batch->work -= fit;
            if (fit < count) {
                return false;
            }
        }
        group = end;
    }
    return true;
}

/* The font the screen is drawn from: the settings screen's ASCII, or the
 * emulation's; PETSCII's set is the whole screen's, as on a C64. */
static uint8_t screen_font(const nesp_term_screen_t *screen)
{
    if (screen->menu_on || screen->emulation != NESP_TERM_PETSCII) {
        return NESP_TERM_FONT_ASCII;
    }
    return screen->lower ? NESP_TERM_FONT_LOWER : NESP_TERM_FONT_UPPER;
}

static void line_groups(const nesp_term_screen_t *screen, uint32_t line,
                        group_t want[NESP_TERM_GROUPS])
{
    if (screen->menu_on) {
        /* The settings screen's row there: its codes are the font's. */
        const uint8_t *cells = screen->menu_cells[(line - screen->console.at.shown)
                                                  % NESP_TERM_ROWS];
        memcpy(want, cells, NESP_TERM_COLUMNS);
        return;
    }
    /* A cell is the font's code: a screen code in PETSCII's, ASCII in ASCII's. */
    memcpy(want, screen->cells[line % NESP_TERM_LINES], NESP_TERM_COLUMNS);
}

/* Bring a line of the text on the console's screen, at row `shown` of the
 * text, to the terminal's. True if it is there. */
static bool send_line(nesp_term_screen_t *screen, batch_t *batch, unsigned shown)
{
    nesp_term_console_t *console = &screen->console;
    uint32_t line = console->at.shown + shown;
    unsigned row = ring_row(line);
    unsigned table = shown < NESP_TERM_SPLIT ? 0 : 1;
    group_t want[NESP_TERM_GROUPS];
    bool need[NESP_TERM_GROUPS];
    line_groups(screen, line, want);
    for (unsigned group = 0; group < NESP_TERM_GROUPS; group++) {
        need[group] = !showing(console, row, table, group, want[group]);
    }
    return send_row(console, batch, row, table, want, need);
}

/* The console's screen one line on, once the row that crosses the split
 * has its groups in the top table, which may take more than one batch.
 * True if it moved. */
static bool send_step(nesp_term_screen_t *screen, batch_t *batch)
{
    nesp_term_console_t *console = &screen->console;
    uint32_t line = console->at.shown + NESP_TERM_SPLIT;
    unsigned row = ring_row(line);
    group_t want[NESP_TERM_GROUPS];
    bool need[NESP_TERM_GROUPS];
    line_groups(screen, line, want);
    /* Only the groups with their names: one drawn with its names still 0
     * would show the bottom table's tiles of it at once, as they are. */
    for (unsigned group = 0; group < NESP_TERM_GROUPS; group++) {
        need[group] = console->named[row][group] && !showing(console, row, 0, group, want[group]);
    }
    if (!send_row(console, batch, row, 0, want, need) || !fits(batch, STEP, 1)) {
        return false;
    }
    unsigned leaving = ring_row(console->at.shown);
    fill(batch, (uint16_t)(NAMES + 32 * leaving + 1), TILES, 0);
    memset(console->named[leaving], false, sizeof(console->named[leaving]));
    console->at.shown++;
    scroll(console, batch);
    return true;
}

/* --- colour ------------------------------------------------------------------------ */

/* Version 1 of the plan's colour: one text colour a square of 16 by 16.
 * A square's palette must show its plane (the chessboard of plane_of): so
 * two of the four palettes show plane 0 (0 and 2) and two plane 1 (1 and
 * 3), each the background and a text colour. The two colours are the
 * whole screen's, the same for both planes (0 and 1 the first, 2 and 3 the
 * second): a pair for each plane would show one colour of the text in two,
 * square by square, as a chessboard (so it did, on the MiSTer). A square
 * takes the colour most of its characters' pixels have, or the nearer of
 * the two. The pair is held: a colour goes only when it is no longer on
 * the screen, or another has more than twice its pixels, so that what is
 * shown does not change colour line by line as the text comes. */
#define CHALLENGE_LEAST 32          /* pixels a colour needs, besides twice, to take a place */

/* A C64's 16 colours, as the NES's nearest: black, white, red, cyan,
 * purple, green, blue, yellow, orange, brown, light red, dark grey, grey,
 * light green, light blue, light grey. */
static const uint8_t nes_colours[16] = {
    0x0F, 0x30, 0x16, 0x2C, 0x14, 0x1A, 0x12, 0x28,
    0x27, 0x17, 0x26, 0x2D, 0x00, 0x2A, 0x21, 0x10,
};

/* And as a C64 shows them, for which is nearer. */
static const uint8_t c64_rgb[16][3] = {
    {0, 0, 0}, {255, 255, 255}, {104, 55, 43}, {112, 164, 178},
    {111, 61, 134}, {88, 141, 67}, {53, 40, 121}, {184, 199, 111},
    {111, 79, 37}, {67, 57, 0}, {154, 103, 89}, {68, 68, 68},
    {108, 108, 108}, {154, 210, 132}, {108, 94, 181}, {149, 149, 149},
};

#define SQUARES_ACROSS 16
#define SQUARES_DOWN (NESP_TERM_RING / 2)

static unsigned distance(unsigned a, unsigned b)
{
    unsigned sum = 0;
    for (unsigned at = 0; at < 3; at++) {
        int step = (int)c64_rgb[a][at] - (int)c64_rgb[b][at];
        sum += (unsigned)(step * step);
    }
    return sum;
}

/* Whether a cell lights any pixel: a space, and PETSCII's shifted space,
 * do not, reversed they do. */
static bool lit(const nesp_term_screen_t *screen, uint8_t cell)
{
    if (screen->emulation == NESP_TERM_PETSCII && !screen->menu_on) {
        return cell != BLANK && cell != 0x60;
    }
    return cell != BLANK;
}

/* The colours the console's screen is to have: each square's palette, by
 * the attributes' bytes, and the four palettes' colours. */
static void colours_wanted(const nesp_term_screen_t *screen, uint8_t palettes[4],
                           uint8_t attributes[64], uint8_t pair[2])
{
    memcpy(pair, screen->console.at.pair, 2);
    const nesp_term_console_t *console = &screen->console;
    /* Each square's colour, the one most of its pixels lit have (16: none
     * lit); and each plane's pixels by colour, over its squares. A row of
     * squares at a time: its two lines, if the console shows them. */
    uint8_t mine[SQUARES_DOWN][SQUARES_ACROSS];
    uint32_t used[16] = {0};            /* the screen's lit pixels, by colour */
    for (unsigned down = 0; down < SQUARES_DOWN; down++) {
        uint8_t tally[SQUARES_ACROSS][16];          /* at most 32 pixels a square */
        memset(tally, 0, sizeof(tally));
        for (unsigned half = 0; half < 2; half++) {
            /* The line in ring row 2 * down + half, if the console shows one. */
            unsigned shown = (2 * down + half + NESP_TERM_RING - ring_row(console->at.shown))
                             % NESP_TERM_RING;
            if (shown >= NESP_TERM_ROWS) {
                continue;
            }
            uint32_t line = console->at.shown + shown;
            const uint8_t *cells = screen->menu_on ? screen->menu_cells[shown]
                                                   : screen->cells[line % NESP_TERM_LINES];
            const uint8_t *colours = screen->colours[line % NESP_TERM_LINES];
            for (unsigned column = 0; column < NESP_TERM_COLUMNS; column++) {
                if (!lit(screen, cells[column])) {
                    continue;
                }
                unsigned colour = screen->menu_on ? LIGHT_BLUE : colours[column] & 15;
                unsigned left = 6 * column + 8;     /* its pixels in the nametable's */
                for (unsigned x = left; x < left + 6; x++) {
                    tally[x / 16][colour]++;
                }
            }
        }
        for (unsigned across = 0; across < SQUARES_ACROSS; across++) {
            unsigned best = 16;
            for (unsigned colour = 0; colour < 16; colour++) {
                if (tally[across][colour] > 0
                    && (best == 16 || tally[across][colour] > tally[across][best])) {
                    best = colour;
                }
            }
            mine[down][across] = (uint8_t)best;
            for (unsigned colour = 0; colour < 16; colour++) {
                used[colour] += tally[across][colour];
            }
        }
    }
    /* The pair: those it has that are still on the screen, a free place to
     * the most used, and the least of the two given up to a colour with
     * more than twice its pixels. */
    for (unsigned at = 0; at < 2; at++) {
        if (pair[at] < 16 && used[pair[at]] == 0) {
            pair[at] = 16;
        }
    }
    for (;;) {
        unsigned best = 16;
        for (unsigned colour = 0; colour < 16; colour++) {
            if (used[colour] > 0 && colour != pair[0] && colour != pair[1]
                && (best == 16 || used[colour] > used[best])) {
                best = colour;
            }
        }
        if (best == 16) {
            break;
        }
        unsigned place = pair[0] == 16 ? 0 : pair[1] == 16 ? 1
                         : used[pair[0]] <= used[pair[1]] ? 0 : 1;
        if (pair[place] < 16 && used[best] <= 2 * used[pair[place]] + CHALLENGE_LEAST) {
            break;
        }
        pair[place] = (uint8_t)best;
    }
    memcpy(palettes, console->at.palettes, 4);
    for (unsigned at = 0; at < 2; at++) {
        if (pair[at] < 16) {
            palettes[2 * at] = palettes[2 * at + 1] = nes_colours[pair[at]];
        }
    }
    /* Each square's palette: its colour's, or the nearer; a square with
     * nothing lit keeps what it has. */
    memcpy(attributes, console->at.attributes, 64);
    for (unsigned down = 0; down < SQUARES_DOWN; down++) {
        for (unsigned across = 0; across < SQUARES_ACROSS; across++) {
            unsigned colour = mine[down][across];
            if (colour == 16 || (pair[0] == 16 && pair[1] == 16)) {
                continue;
            }
            unsigned plane = (down + across) & 1;
            unsigned place = 0;
            if (pair[0] == 16 || (pair[1] < 16 && pair[0] != colour
                                  && (pair[1] == colour
                                      || distance(colour, pair[1]) < distance(colour, pair[0])))) {
                place = 1;
            }
            unsigned pick = plane + 2 * place;
            unsigned index = (down / 2) * 8 + across / 2;
            unsigned shift = 2 * (2 * (down & 1) + (across & 1));
            attributes[index] = (uint8_t)((attributes[index] & ~(3u << shift)) | (pick << shift));
        }
    }
}

/* The console's colours brought to the screen's: palettes, then the
 * attributes' bytes that differ. True once they are. */
static bool send_colours(nesp_term_screen_t *screen, batch_t *batch)
{
    nesp_term_console_t *console = &screen->console;
    uint8_t palettes[4];
    uint8_t attributes[64];
    uint8_t pair[2];
    colours_wanted(screen, palettes, attributes, pair);
    for (unsigned index = 0; index < 4; index++) {
        if (palettes[index] == console->at.palettes[index]) {
            continue;
        }
        uint8_t colour = palettes[index];
        uint8_t entries[3] = {colour, BACKGROUND, colour};      /* shows plane 0 */
        if (index & 1) {
            entries[0] = BACKGROUND;                            /* shows plane 1 */
            entries[1] = colour;
        }
        if (copy(batch, NESP_TERM_RUN_COPY, (uint16_t)(PALETTE + 4 * index + 1), entries, 3) < 3) {
            return false;
        }
        console->at.palettes[index] = colour;
    }
    memcpy(console->at.pair, pair, 2);
    unsigned at = 0;
    while (at < 64) {
        if (attributes[at] == console->at.attributes[at]) {
            at++;
            continue;
        }
        unsigned end = at + 1;
        while (end < 64 && attributes[end] != console->at.attributes[end]) {
            end++;
        }
        size_t sent = copy(batch, NESP_TERM_RUN_COPY, (uint16_t)(ATTRIBUTES + at),
                           attributes + at, end - at);
        memcpy(console->at.attributes + at, attributes + at, sent);
        if (sent < end - at) {
            return false;
        }
        at = end;
    }
    return true;
}

/* The console's font, if the screen wants another: every tile drawn is
 * then stale, and drawn again from it as its line comes. True if it has the
 * font. */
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
    nesp_term_piece_t *pieces = &console->pieces[0][0][0][0];
    for (size_t at = 0; at < sizeof(console->pieces) / sizeof(*pieces); at++) {
        if (pieces[at].part != NESP_TERM_NO_PART) {
            pieces[at].part = NESP_TERM_STALE_PART;
        }
    }
    return true;
}

static bool send_cursor(nesp_term_screen_t *screen, batch_t *batch)
{
    nesp_term_console_t *console = &screen->console;
    uint8_t x = 0;
    uint8_t y = NO_CURSOR;
    uint32_t line = screen->top + screen->row;
    if (screen->menu_on) {
        if (screen->menu_cursor) {
            x = (uint8_t)(8 + 6 * screen->menu_column);
            y = (uint8_t)(8 * (NESP_TERM_TOP + screen->menu_row) - 1);
        }
    } else if (line >= console->at.shown && line < console->at.shown + NESP_TERM_ROWS) {
        x = (uint8_t)(8 + 6 * screen->column);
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
    if (!send_setup(console, batch) || !send_font(screen, batch)
        || !send_colours(screen, batch)) {
        return false;
    }
    for (;;) {
        for (unsigned shown = 0; shown < NESP_TERM_ROWS; shown++) {
            if (!send_line(screen, batch, shown)) {
                return false;
            }
        }
        if (console->at.shown == screen->top || screen->menu_on) {
            break;                  /* the settings screen stays where it is */
        }
        if (!send_step(screen, batch)) {
            return false;
        }
    }
    return send_cursor(screen, batch);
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

static void clear_line(nesp_term_screen_t *screen, uint32_t line)
{
    memset(screen->cells[line % NESP_TERM_LINES], BLANK, NESP_TERM_COLUMNS);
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
    if (++screen->column == NESP_TERM_COLUMNS) {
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

static void put(nesp_term_screen_t *screen, uint8_t code)
{
    if (screen->emulation == NESP_TERM_PETSCII) {
        put_petscii(screen, code);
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
    if (len > 0) {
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
    memset(console, 0, sizeof(*console));
    nesp_term_piece_t *pieces = &console->pieces[0][0][0][0];
    for (size_t at = 0; at < sizeof(console->pieces) / sizeof(*pieces); at++) {
        pieces[at].part = NESP_TERM_NO_PART;
    }
    console->at.cursor_y = NO_CURSOR;
    console->at.shown = screen->top;
    console->at.palettes[0] = console->at.palettes[1] = TEXT;
    console->at.palettes[2] = console->at.palettes[3] = BACKGROUND;
    console->at.pair[0] = LIGHT_BLUE;
    console->at.pair[1] = 16;              /* none yet */
    memset(console->at.attributes, SQUARES, sizeof(console->at.attributes));
    screen->before = *console;
}

static void writes(nesp_term_t *term, const nesp_request_t *request, nesp_reply_t *reply)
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
    bool again = applied == (uint8_t)(term->sent - 1) && term->batch_len > 0;
    if (again && ((size_t)term->batch_len - 1 > room || term->batch_work > work)) {
        /* The last batch did not reach the console, and it asks for less:
         * the console as it was before it, and a smaller one in its place.
         * Its reply was too long for the frame, or so the console guesses. */
        screen->console = screen->before;
        term->sent--;
        again = false;
    }
    if (again) {
        /* The last batch did not reach the console: the same again. */
    } else if (applied == term->sent) {
        screen->before = screen->console;
        pump(term);
        size_t left = work;
        size_t len = make_batch(screen, term->batch + 1, room, &left);
        if (len == 0) {
            reply->data[0] = applied;   /* nothing new */
            reply->len = 1;
            return;
        }
        term->sent++;
        term->batch[0] = term->sent;
        term->batch_len = (uint8_t)(1 + len);
        term->batch_work = (uint8_t)(work - left);
        term->batches++;
        term->bytes += (uint32_t)len;
    } else {
        reply->status = NESP_ST_FAILED;     /* the console is not where this left it: hello */
        return;
    }
    memcpy(reply->data, term->batch, term->batch_len);
    reply->len = term->batch_len;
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

bool nesp_term_connect(nesp_term_t *term, const char *host, uint16_t port, uint8_t protocol)
{
    const nesp_hal_t *hal = term->hal;
    if (term->screen == NULL || hal->tcp_open == NULL
        || strlen(host) >= sizeof(term->host) || port == 0) {
        return false;
    }
    if (!hal->tcp_open(hal->ctx, host, port)) {
        return false;
    }
    strcpy(term->host, host);
    term->port = port;
    term->protocol = protocol;
    term->link = NESP_TERM_CONNECTING;
    term->out_len = 0;
    /* PETSCII as a C64 starts: upper case and graphics, which the BBS
     * changes with $0E if it wants. */
    term->screen->lower = false;
    term->screen->locked = false;
    term->screen->reversed = false;
    term->screen->colour = LIGHT_BLUE;
    term->demo_rate = 0;
    char line[48];                  /* a line of the screen, and room to spare */
    snprintf(line, sizeof(line), "CONNECTING TO %.24s:%u", host, (unsigned)port);
    say(term, line);
    return true;
}

void nesp_term_hang_up(nesp_term_t *term)
{
    const nesp_hal_t *hal = term->hal;
    if (term->link == NESP_TERM_IDLE) {
        return;
    }
    hal->tcp_close(hal->ctx);
    term->link = NESP_TERM_IDLE;
    say(term, "HUNG UP");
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
            return;
        }
        if (state != NESP_TCP_OPEN && state != NESP_TCP_CLOSED) {
            term->link = NESP_TERM_IDLE;
            hal->tcp_close(hal->ctx);
            say(term, state == NESP_TCP_NO_HOST ? "NO SUCH HOST" : "NO ANSWER");
            return;
        }
        term->link = NESP_TERM_ONLINE;
        say(term, "CONNECTED");
        if (term->protocol == NESP_TERM_TELNET) {
            bool petscii = term->screen->emulation == NESP_TERM_PETSCII;
            nesp_telnet_begin(&term->telnet, NESP_TERM_COLUMNS, NESP_TERM_ROWS,
                              petscii ? "PETSCII" : "DUMB");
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
 * console draws. */
static const uint16_t speeds[] = {0, 30, 120, 240, 960};
static const char *const speed_names[] = {
    "As fast as it draws", "300 baud", "1200 baud", "2400 baud", "9600 baud",
};
#define SPEEDS (sizeof(speeds) / sizeof(*speeds))

/* Its lines, top to bottom, and where each is. */
enum {
    ITEM_HOST, ITEM_PORT, ITEM_PROTOCOL, ITEM_EMULATION, ITEM_SPEED,
    ITEM_ECHO, ITEM_ENTER,
    ITEM_CONNECT, ITEM_BACK, ITEM_SAVE, ITEM_DEMO,
    ITEM_ENTRY,                     /* and one for each of the book's entries */
    ITEMS = ITEM_ENTRY + NESP_TERM_BOOK,
};
#define VALUE_COLUMN 13
#define ROW_SAID 23

static const char *const item_names[ITEM_ENTRY] = {
    "Host", "Port", "Protocol", "Terminal", "Speed", "Echo", "Enter",
    "Connect", "Back to the terminal", "Save to the phone book", "Demo text",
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

static unsigned item_row(unsigned item)
{
    if (item < ITEM_CONNECT) {
        return 2 + item;
    }
    if (item < ITEM_ENTRY) {
        return 11 + item - ITEM_CONNECT;
    }
    return 17 + item - ITEM_ENTRY;
}

static bool item_there(const nesp_term_t *term, unsigned item)
{
    if (item == ITEM_DEMO) {
        return term->link == NESP_TERM_IDLE;
    }
    if (item >= ITEM_ENTRY) {
        return item - ITEM_ENTRY < term->settings.count;
    }
    return item < ITEMS;
}

static void menu_text(nesp_term_screen_t *screen, unsigned row, unsigned column,
                      const char *text, bool reversed)
{
    for (; *text != '\0' && column < NESP_TERM_COLUMNS; text++, column++) {
        screen->menu_cells[row][column] = (uint8_t)(*text | (reversed ? NESP_TERM_REVERSED : 0));
    }
}

static void entry_text(const nesp_term_entry_t *entry, char *out, size_t max)
{
    snprintf(out, max, "%.24s:%u %s", entry->host, (unsigned)entry->port,
             entry->emulation == NESP_TERM_PETSCII ? "PETSCII" : "ASCII");
}

/* As much of a host's name as the line has room for: its end, where it is typed. */
static const char *host_shown(const char *host)
{
    size_t len = strlen(host);
    return len > 26 ? host + len - 26 : host;
}

/* The settings screen as it stands, into its cells. */
static void menu_draw(nesp_term_t *term)
{
    nesp_term_screen_t *screen = term->screen;
    const nesp_term_settings_t *settings = &term->settings;
    const nesp_term_entry_t *now = &settings->now;
    char value[NESP_TERM_COLUMNS + 1];
    static uint8_t before[NESP_TERM_ROWS][NESP_TERM_COLUMNS];
    uint8_t cursor_before[3] = {screen->menu_cursor, screen->menu_row, screen->menu_column};
    memcpy(before, screen->menu_cells, sizeof(before));
    memset(screen->menu_cells, BLANK, sizeof(screen->menu_cells));
    for (unsigned column = 0; column < NESP_TERM_COLUMNS; column++) {
        screen->menu_cells[0][column] = BLANK | NESP_TERM_REVERSED;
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
        menu_text(screen, item_row(item), 2, name, false);
        value[0] = '\0';
        switch (item) {
        case ITEM_HOST:
            snprintf(value, sizeof(value), "%.26s", host_shown(now->host));
            break;
        case ITEM_PORT:
            snprintf(value, sizeof(value), "%u", (unsigned)now->port);
            break;
        case ITEM_PROTOCOL:
            snprintf(value, sizeof(value), "%s",
                     now->protocol == NESP_TERM_TELNET ? "Telnet" : "Raw TCP");
            break;
        case ITEM_EMULATION:
            snprintf(value, sizeof(value), "%s",
                     now->emulation == NESP_TERM_PETSCII ? "PETSCII" : "ASCII");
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
        menu_text(screen, item_row(item), VALUE_COLUMN, value, false);
    }
    menu_text(screen, 16, 0, "Phone book", false);
    for (unsigned at = 0; at < settings->count; at++) {
        entry_text(&settings->book[at], value, sizeof(value));
        menu_text(screen, item_row(ITEM_ENTRY + at), 2, value, false);
    }
    if (settings->count == 0) {
        menu_text(screen, 17, 2, "(empty)", false);
    }
    menu_text(screen, ROW_SAID, 0, term->menu_said, false);
    menu_text(screen, 24, 0, "Arrows: choose, change. Enter, A: do it", false);
    unsigned item = term->menu_item;
    screen->menu_cells[item_row(item)][0] = '>';
    screen->menu_cursor = item == ITEM_HOST || item == ITEM_PORT;
    screen->menu_row = (uint8_t)item_row(item);
    screen->menu_column = (uint8_t)(VALUE_COLUMN + strlen(host_shown(now->host)));
    if (item == ITEM_PORT) {
        snprintf(value, sizeof(value), "%u", (unsigned)now->port);
        screen->menu_column = (uint8_t)(VALUE_COLUMN + strlen(value));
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
    term->menu_said[0] = '\0';
    if (!item_there(term, term->menu_item)) {
        term->menu_item = ITEM_HOST;
    }
    menu_draw(term);
}

/* Back to the terminal, with what has changed taken at once. */
static void menu_close(nesp_term_t *term)
{
    nesp_term_screen_t *screen = term->screen;
    if (screen->emulation != term->settings.now.emulation) {
        /* The cells' codes are another emulation's: the screen starts clean. */
        screen->emulation = term->settings.now.emulation;
        clear_screen(screen);
    }
    screen->menu_on = false;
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
}

static void menu_change(nesp_term_t *term, int step)
{
    nesp_term_settings_t *settings = &term->settings;
    nesp_term_entry_t *now = &settings->now;
    switch (term->menu_item) {
    case ITEM_PROTOCOL:
        now->protocol = now->protocol == NESP_TERM_TELNET ? NESP_TERM_RAW : NESP_TERM_TELNET;
        break;
    case ITEM_EMULATION:
        now->emulation = now->emulation == NESP_TERM_PETSCII ? NESP_TERM_ASCII : NESP_TERM_PETSCII;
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
    menu_say(term, "Saved.");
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
        menu_close(term);
        if (!nesp_term_connect(term, settings->now.host, settings->now.port,
                               settings->now.protocol)) {
            say(term, "THIS NESP32 CANNOT CONNECT");
        }
        return;
    case ITEM_BACK:
        menu_close(term);
        return;
    case ITEM_SAVE:
        menu_save(term);
        return;
    case ITEM_DEMO:
        menu_close(term);
        term->demo_rate = DEMO_RATE;
        term->demo_started = false;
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
            if (!item_there(term, term->menu_item)) {
                menu_move(term, -1);
            }
            menu_say(term, "Taken out of the phone book.");
            return;
        }
        break;
    default:
        break;
    }
    size_t len = strlen(now->host);
    if (item == ITEM_HOST) {
        if (key == NESP_KEY_BACKSPACE || key == NESP_KEY_DELETE) {
            if (len > 0) {
                now->host[len - 1] = '\0';
            }
        } else if (key > 0x20 && key <= 0x7E && len + 1 < sizeof(now->host)) {
            now->host[len] = (char)key;
            now->host[len + 1] = '\0';
        } else {
            return;
        }
        term->settings_changed = true;
    } else if (item == ITEM_PORT) {
        if (key == NESP_KEY_BACKSPACE || key == NESP_KEY_DELETE) {
            now->port = (uint16_t)(now->port / 10);
        } else if (key >= '0' && key <= '9' && now->port * 10u + (key - '0') <= 65535u) {
            now->port = (uint16_t)(now->port * 10 + (key - '0'));
        } else {
            return;
        }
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
        && kept.count <= NESP_TERM_BOOK && kept.speed < SPEEDS) {
        kept.now.host[NESP_TERM_HOST_MAX - 1] = '\0';
        for (unsigned at = 0; at < kept.count; at++) {
            kept.book[at].host[NESP_TERM_HOST_MAX - 1] = '\0';
        }
        term->settings = kept;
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
    case NESP_KEY_BACKSPACE:
        bytes[0] = '\b';
        return 1;
    case NESP_KEY_ESCAPE:
        bytes[0] = 0x1B;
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
        /* Online, what is typed goes to the server, whose echo brings it
         * back. Otherwise it comes to the screen as an echo would; and
         * Escape and F1 to F4 are the demo's. */
        bool online = term->link == NESP_TERM_ONLINE;
        if (!online && !with_ctrl && !with_alt) {
            if (key == NESP_KEY_ESCAPE) {
                term->demo_rate = term->demo_rate ? 0 : DEMO_RATE;
                term->demo_started = false;
                continue;
            }
            if (key >= NESP_KEY_F1 && key <= NESP_KEY_F4) {
                term->demo_rate = demo_rates[key - NESP_KEY_F1];
                term->demo_started = false;
                continue;
            }
        }
        uint8_t bytes[2];
        size_t len = key_bytes(term, key, with_ctrl, with_alt, bytes);
        if (online) {
            send_out(term, bytes, len);
            if (term->settings.echo) {
                nesp_term_feed(term, bytes, len);
            }
        } else if (term->link == NESP_TERM_IDLE) {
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
    char line[112];
    snprintf(line, sizeof(line),
             "term: %lu batches, %lu bytes; %lu lines behind, %u bytes waiting; demo %u a second",
             (unsigned long)term->batches, (unsigned long)term->bytes,
             (unsigned long)(screen->top - screen->console.at.shown),
             (unsigned)screen->waiting_count, (unsigned)term->demo_rate);
    hal->watch(hal->ctx, line);
    term->batches = 0;
    term->bytes = 0;
}

static bool tick(void *ctx, uint32_t now_ms)
{
    nesp_term_t *term = ctx;
    if (term->screen == NULL) {
        return false;
    }
    settings_read(term);
    keys(term);
    buttons(term);
    allow(term, now_ms);
    connection(term);
    demo(term, now_ms);
    if (term->screen->menu_on) {
        menu_draw(term);
    }
    watch(term, now_ms);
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
        memset(term->screen->colours, LIGHT_BLUE, sizeof(term->screen->colours));
        term->screen->colour = LIGHT_BLUE;
        term->screen->emulation = term->emulation;
    }
    forget_console(term->screen);
    term->sent = 0;
    term->batch_len = 0;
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
    term->demo_first = DEMO_RATE;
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
