/* TERM: NESterm's screen (apps/nesterm/PLAN.md, docs/PROTOCOL.md).
 *
 * The terminal is 40 by 25 characters of 6 by 8 pixels: 240 by 200, 30 by
 * 25 tiles. The console draws none of it. It asks once a frame for a
 * batch of writes to its PPU, makes them in the next vblank, and says in
 * its next request which batch it has made. The nesp32 keeps a copy of
 * what the PPU holds after every batch sent, and each batch is what
 * brings that copy nearer to the screen the terminal has.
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
 * - The top TERM_SPLIT rows of text are drawn from the first pattern
 *   table, the rest from the second: the console changes table at sprite
 *   0's hit, on the last line of the top rows, a place on the screen that
 *   does not move.
 * - Each tile holds two pictures of one bit a pixel, one in each plane.
 *   A square of 16 by 16 pixels has a palette that shows one plane: the
 *   squares alternate, as a chessboard, and so the attributes never
 *   change.
 * - Each ring row has its own NESP_TERM_GROUP tile numbers, the same in
 *   both pattern tables, and a tile of the row is always the same number
 *   and plane. So a row's names are its numbers, or 0 (the blank tile)
 *   where it is blank, and never anything else. Rows n and n + 15 share
 *   numbers, and are never in the same table on the screen.
 *
 * So a line scrolled moves no row's names. The one row that crosses the
 * split, from the bottom table to the top, needs its tiles drawn in the
 * top table first, where its numbers are free; then one batch clears the
 * names of the row leaving the top and moves the scroll, in one vblank.
 *
 * A batch is runs, each a byte saying what it is (TERM_RUN_*) and what it
 * takes: a copy to the PPU, a copy down a nametable column, a fill, the
 * scroll, the cursor sprite.
 */
#include <stdio.h>
#include <string.h>

#include "nesp_services.h"

extern const uint8_t nesp_term_font[96][8];

/* Rows n and n + 15 of the ring share their tile numbers, so no table may
 * show more than 15 rows of text, nor the top one the row crossing into it
 * beside its own: */
_Static_assert(NESP_TERM_SPLIT >= NESP_TERM_ROWS - 15 && NESP_TERM_SPLIT <= 14,
               "a pattern table would show two rows that share tiles");
_Static_assert(NESP_TERM_HIT_Y == 8 * (NESP_TERM_TOP + NESP_TERM_SPLIT) - 2,
               "sprite 0's dot is on the last line of the top table's rows");

#define TILES 30                    /* across the text: 240 pixels */
#define TABLE 0x1000                /* the second pattern table's address */
#define NAMES 0x2000
#define ATTRIBUTES 0x23C0
#define PALETTE 0x3F00
#define HEAD 3                      /* a run's first byte, the address's low byte, the count */
#define TILE_RUN (HEAD + 8)
#define BLANK 0x20                  /* the screen code of a space */
#define NO_CURSOR 0xFF
#define BACKGROUND 0x02             /* dark blue, and the text light blue, as a C64's */
#define TEXT 0x21
#define SQUARES 0x14                /* an attribute byte: the chessboard of palettes 0 and 1 */
#define WATCH_MS 2000

/* The demo's text, typed again and again. */
static const char demo_text[] =
    "NESterm on a nesp32: 40 columns of 6 by 8, drawn by the nesp32 into "
    "CHR RAM and sent to the console a little each frame. This text types "
    "itself, to try the screen with nothing behind it.\r\n"
    "\r\n"
    "Escape stops it and starts it again. F1 to F4 type it at 30, 120, "
    "240 and 960 characters a second. What is typed on the keyboard comes "
    "to the screen too.\r\n"
    "\r\n"
    "The quick brown fox jumps over the lazy dog. 0123456789\r\n"
    "THE QUICK BROWN FOX JUMPS OVER THE LAZY DOG! @#$%&*()[]{}<>\r\n"
    "\r\n";

static const uint16_t demo_rates[] = {30, 120, 240, 960};
#define DEMO_RATE 120               /* 1200 baud: the link keeps up (2400 falls behind) */

/* --- the batch being made ------------------------------------------------------ */

typedef struct {
    uint8_t *out;
    size_t len;
    size_t room;
} batch_t;

static bool fits(const batch_t *batch, size_t bytes)
{
    return batch->len + bytes <= batch->room;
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
    if (!fits(batch, HEAD + 1)) {
        return 0;
    }
    size_t room = batch->room - batch->len - HEAD;
    if (count > room) {
        count = room;
    }
    if (count > 255) {
        count = 255;
    }
    head(batch, kind, address, (uint8_t)count);
    memcpy(batch->out + batch->len, data, count);
    batch->len += count;
    return count;
}

static bool fill(batch_t *batch, uint16_t address, uint8_t count, uint8_t value)
{
    if (!fits(batch, HEAD + 1)) {
        return false;
    }
    head(batch, NESP_TERM_RUN_FILL, address, count);
    batch->out[batch->len++] = value;
    return true;
}

/* --- the copy of the console's PPU ------------------------------------------- */

#define UNDO_LOST 0xFFFF            /* undo_len: too much changed to take back */

/* A change to the copy, kept so that it can be taken back: count bytes at
 * `at`, from `from`, or all `value` if from is NULL. */
static void change(nesp_term_screen_t *screen, uint8_t *at, const uint8_t *from, uint8_t value,
                   size_t count)
{
    size_t offset = (size_t)(at - (uint8_t *)screen);
    if (screen->undo_len != UNDO_LOST) {
        if (screen->undo_len + 3 + count <= NESP_TERM_UNDO) {
            uint8_t *undo = screen->undo + screen->undo_len;
            undo[0] = (uint8_t)(offset >> 8);
            undo[1] = (uint8_t)offset;
            undo[2] = (uint8_t)count;
            memcpy(undo + 3, at, count);
            screen->undo_len = (uint16_t)(screen->undo_len + 3 + count);
        } else {
            screen->undo_len = UNDO_LOST;
        }
    }
    if (from != NULL) {
        memcpy(at, from, count);
    } else {
        memset(at, value, count);
    }
}

/* A batch begins: nothing of it to take back yet. */
static void begin(nesp_term_screen_t *screen)
{
    screen->before = screen->at;
    screen->undo_len = 0;
}

/* Take the last batch back, as if it had never been made: false if it
 * changed too much to. */
static bool take_back(nesp_term_screen_t *screen)
{
    if (screen->undo_len == UNDO_LOST) {
        return false;
    }
    uint16_t starts[NESP_TERM_UNDO / 4];
    unsigned count = 0;
    for (uint16_t at = 0; at < screen->undo_len; at = (uint16_t)(at + 3 + screen->undo[at + 2])) {
        starts[count++] = at;
    }
    while (count > 0) {             /* the last change first */
        const uint8_t *undo = screen->undo + starts[--count];
        memcpy((uint8_t *)screen + (undo[0] << 8 | undo[1]), undo + 3, undo[2]);
    }
    screen->at = screen->before;
    screen->undo_len = 0;
    return true;
}

/* --- the screen's layout ------------------------------------------------------- */

static unsigned ring_row(uint32_t line)
{
    return (unsigned)((line + NESP_TERM_TOP) % NESP_TERM_RING);
}

/* The plane a tile of the text shows, by its ring row and its column of
 * the text (0 to 29: the nametable's 1 to 30). */
static unsigned plane_of(unsigned row, unsigned column)
{
    return ((row >> 1) + ((column + 1) >> 1)) & 1;
}

/* Its tile number: its row's first, and its place among the row's tiles
 * that show the same plane. */
static uint8_t tile_of(unsigned row, unsigned column)
{
    unsigned plane = plane_of(row, column);
    unsigned rank = 0;
    for (unsigned before = 0; before < column; before++) {
        if (plane_of(row, before) == plane) {
            rank++;
        }
    }
    return (uint8_t)(NESP_TERM_FIRST + NESP_TERM_GROUP * (row % 15) + rank);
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
static bool send_setup(nesp_term_screen_t *screen, batch_t *batch)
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
        if (screen->at.setup >= at + part->count) {
            at = (uint16_t)(at + part->count);
            continue;
        }
        size_t done = screen->at.setup - at;
        if (index == PART_SCROLL) {
            if (!fits(batch, 2)) {
                return false;
            }
            screen->at.scroll = (uint8_t)(screen->at.shown % NESP_TERM_RING);
            batch->out[batch->len++] = NESP_TERM_RUN_SCROLL;
            batch->out[batch->len++] = screen->at.scroll;
        } else if (part->data == NULL) {
            if (!fill(batch, part->address, part->count, part->value)) {
                return false;
            }
        } else {
            size_t step = part->kind == NESP_TERM_RUN_DOWN ? 32 : 1;
            size_t sent = copy(batch, part->kind, (uint16_t)(part->address + done * step),
                               part->data + done, part->count - done);
            if (index == PART_COLUMN) {
                for (size_t row = done; row < done + sent; row++) {
                    change(screen, &screen->names[row][31], &column[row], 0, 1);
                }
            }
            if (sent < part->count - done) {
                screen->at.setup = (uint16_t)(screen->at.setup + sent);
                return false;
            }
        }
        if (index == PART_MARKS_0 || index == PART_MARKS_1 || index == PART_SPRITES) {
            unsigned table = index == PART_MARKS_0 ? 0 : 1;
            uint8_t first = index == PART_SPRITES ? NESP_TERM_HIT_TILE : NESP_TERM_MARK_TILE;
            change(screen, &screen->chr[table][first][0][0], part->data, 0, 32);
        }
        at = (uint16_t)(at + part->count);
        screen->at.setup = at;
    }
    return true;
}

/* --- drawing ------------------------------------------------------------------- */

/* A character's row as 6 bits. */
static uint32_t glyph_row(uint8_t code, unsigned y)
{
    uint8_t character = code & 0x7F;
    uint8_t bits = character >= 0x20 ? nesp_term_font[character - 0x20][y] : 0;
    if (code & 0x80) {
        bits ^= 0xFC;
    }
    return bits >> 2;
}

/* Tile `column` (0 to 29) of a line, one plane's 8 bytes. A tile's left
 * edge is 0, 2 or 4 pixels into a character, so three at most share it. */
static void render(const nesp_term_screen_t *screen, uint32_t line, unsigned column,
                   uint8_t out[8])
{
    const uint8_t *cells = screen->cells[line % NESP_TERM_ROWS];
    unsigned x = 8 * column;
    unsigned first = x / 6;
    unsigned shift = 10 - x % 6;
    for (unsigned y = 0; y < 8; y++) {
        uint32_t window = 0;
        for (unsigned index = 0; index < 3; index++) {
            unsigned at = first + index;
            uint32_t bits = at < NESP_TERM_COLUMNS ? glyph_row(cells[at], y) : 0;
            window = (window << 6) | bits;
        }
        out[y] = (uint8_t)(window >> shift);
    }
}

static bool blank(const uint8_t tile[8])
{
    static const uint8_t none[8];
    return memcmp(tile, none, 8) == 0;
}

/* Bring one ring row's names to these, as far as the batch has room: the
 * span from the first that differs to the last, a fill if they are all
 * one. True if they are all there. */
static bool send_names(nesp_term_screen_t *screen, batch_t *batch, unsigned row,
                       const uint8_t want[TILES])
{
    uint8_t *names = screen->names[row] + 1;
    unsigned first = 0;
    while (first < TILES && names[first] == want[first]) {
        first++;
    }
    if (first == TILES) {
        return true;
    }
    unsigned last = TILES - 1;
    while (names[last] == want[last]) {
        last--;
    }
    unsigned count = last - first + 1;
    uint16_t address = (uint16_t)(NAMES + 32 * row + 1 + first);
    bool same = true;
    for (unsigned at = first; at <= last; at++) {
        same = same && want[at] == want[first];
    }
    if (same && count > 1) {
        if (!fill(batch, address, (uint8_t)count, want[first])) {
            return false;
        }
        change(screen, names + first, NULL, want[first], count);
        return true;
    }
    size_t sent = copy(batch, NESP_TERM_RUN_COPY, address, want + first, count);
    change(screen, names + first, want + first, 0, sent);
    return sent == count;
}

/* A ring row's tiles, both planes, are NESP_TERM_GROUP tiles in a row of a
 * pattern table: one block of the PPU's memory, and of the copy. */
#define BLOCK (NESP_TERM_GROUP * 16)
#define GAP (HEAD + 1)              /* bytes alike between two changes: cheaper sent than a new run */

static uint8_t group_of(unsigned row)
{
    return (uint8_t)(NESP_TERM_FIRST + NESP_TERM_GROUP * (row % 15));
}

static uint8_t *block_of(nesp_term_screen_t *screen, unsigned table, uint8_t first)
{
    return &screen->chr[table][0][0][0] + first * 16;
}

/* Bring a row's block in a table to `want`, in runs of the bytes that
 * differ, as far as `budget` bytes of the batch go. True if it is all
 * there. */
static size_t send_block(nesp_term_screen_t *screen, batch_t *batch, unsigned table, uint8_t first,
                         const uint8_t want[BLOCK], size_t upto, bool send)
{
    uint8_t *held = block_of(screen, table, first);
    size_t cost = 0;
    size_t at = 0;
    while (at < upto) {
        if (held[at] == want[at]) {
            at++;
            continue;
        }
        size_t last = at;
        for (size_t end = at + 1; end < upto && end - last <= GAP; end++) {
            if (held[end] != want[end]) {
                last = end;
            }
        }
        size_t count = last - at + 1;
        cost += HEAD + count;
        if (send) {
            copy(batch, NESP_TERM_RUN_COPY, (uint16_t)(table * TABLE + first * 16 + at),
                 want + at, count);
            change(screen, held + at, want + at, 0, count);
        }
        at = last + 1;
    }
    return cost;
}

/* What bringing a ring row's names to these costs the batch. */
static size_t names_cost(const nesp_term_screen_t *screen, unsigned row, const uint8_t want[TILES])
{
    const uint8_t *names = screen->names[row] + 1;
    unsigned first = 0;
    while (first < TILES && names[first] == want[first]) {
        first++;
    }
    if (first == TILES) {
        return 0;
    }
    unsigned last = TILES - 1;
    while (names[last] == want[last]) {
        last--;
    }
    bool same = true;
    for (unsigned at = first; at <= last; at++) {
        same = same && want[at] == want[first];
    }
    return same && last > first ? HEAD + 1 : HEAD + last - first + 1;
}

/* Bring a line of the text on the console's screen, at row `shown` of the
 * text, to the terminal's. True if it is there. */
static bool send_line(nesp_term_screen_t *screen, batch_t *batch, unsigned shown)
{
    uint32_t line = screen->at.shown + shown;
    if (line < screen->top) {
        return true;                /* gone from the terminal: it goes from the console too */
    }
    unsigned row = ring_row(line);
    unsigned table = shown < NESP_TERM_SPLIT ? 0 : 1;
    uint8_t first = group_of(row);
    const uint8_t *held = block_of(screen, table, first);
    uint8_t want[BLOCK];
    uint8_t names[TILES];
    unsigned ends[TILES];           /* where each lit column's tile ends in the block; 0 if blank */
    memcpy(want, held, BLOCK);
    for (unsigned column = 0; column < TILES; column++) {
        uint8_t pixels[8];
        render(screen, line, column, pixels);
        uint8_t tile = tile_of(row, column);
        unsigned at = (tile - first) * 16 + plane_of(row, column) * 8;
        uint8_t name = screen->names[row][column + 1];
        ends[column] = 0;
        if (!blank(pixels)) {
            memcpy(want + at, pixels, 8);
            ends[column] = at + 8;
        } else {
            names[column] = name == tile && blank(held + at) ? tile : 0;
        }
    }
    if (memcmp(held, want, BLOCK) == 0) {
        for (unsigned column = 0; column < TILES; column++) {
            if (ends[column] != 0) {
                names[column] = tile_of(row, column);
            }
        }
        return send_names(screen, batch, row, names);
    }
    /* As far into the block as the batch has room for, with the names of
     * the columns whose tiles that brings: never a tile without its name,
     * nor a name before its tile. */
    size_t room = batch->room - batch->len;
    size_t upto = 0;
    for (size_t end = BLOCK; end > 0 && room > HEAD; end -= 8) {
        for (unsigned column = 0; column < TILES; column++) {
            if (ends[column] != 0) {
                bool there = ends[column] <= end
                    || memcmp(held + ends[column] - 8, want + ends[column] - 8, 8) == 0;
                names[column] = there ? tile_of(row, column) : screen->names[row][column + 1];
            }
        }
        if (send_block(screen, batch, table, first, want, end, false)
            + names_cost(screen, row, names) <= room) {
            upto = end;
            break;
        }
    }
    if (upto == 0) {
        for (unsigned column = 0; column < TILES; column++) {
            if (ends[column] != 0) {
                bool there = memcmp(held + ends[column] - 8, want + ends[column] - 8, 8) == 0;
                names[column] = there ? tile_of(row, column) : screen->names[row][column + 1];
            }
        }
    }
    send_block(screen, batch, table, first, want, upto, true);
    bool names_done = send_names(screen, batch, row, names);
    return names_done && memcmp(held, want, BLOCK) == 0;
}

/* The console's screen one line on, if the row that crosses the split has
 * its tiles in the top table, or as many of them as the batch has room
 * for. True if it moved. */
static bool send_step(nesp_term_screen_t *screen, batch_t *batch)
{
    uint32_t line = screen->at.shown + NESP_TERM_SPLIT;
    unsigned row = ring_row(line);
    uint8_t first = group_of(row);
    uint8_t want[BLOCK];
    memcpy(want, block_of(screen, 0, first), BLOCK);
    for (unsigned column = 0; column < TILES; column++) {
        if (screen->names[row][column + 1] == 0) {
            continue;
        }
        uint8_t tile = tile_of(row, column);
        unsigned at = (tile - first) * 16 + plane_of(row, column) * 8;
        if (line >= screen->top) {
            render(screen, line, column, want + at);
        } else {
            memcpy(want + at, block_of(screen, 1, first) + at, 8);   /* as the console has it */
        }
    }
    /* As much of the block as fits, in whole runs. */
    size_t room = batch->room - batch->len;
    size_t upto = BLOCK;
    while (upto > 0 && send_block(screen, batch, 0, first, want, upto, false) > room) {
        upto -= 8;
    }
    send_block(screen, batch, 0, first, want, upto, true);
    if (memcmp(block_of(screen, 0, first), want, BLOCK) != 0 || !fits(batch, HEAD + 1 + 2)) {
        return false;
    }
    unsigned leaving = ring_row(screen->at.shown);
    fill(batch, (uint16_t)(NAMES + 32 * leaving + 1), TILES, 0);
    change(screen, screen->names[leaving] + 1, NULL, 0, TILES);
    screen->at.shown++;
    screen->at.scroll = (uint8_t)(screen->at.shown % NESP_TERM_RING);
    batch->out[batch->len++] = NESP_TERM_RUN_SCROLL;
    batch->out[batch->len++] = screen->at.scroll;
    return true;
}

/* So far behind that every line is new: clear the console's text and move
 * the scroll to the terminal's in one go. True once it has. */
static bool send_jump(nesp_term_screen_t *screen, batch_t *batch)
{
    static const uint8_t none[TILES];
    for (unsigned shown = 0; shown < NESP_TERM_ROWS; shown++) {
        unsigned row = ring_row(screen->at.shown + shown);
        if (!send_names(screen, batch, row, none)) {
            return false;
        }
    }
    if (!fits(batch, 2)) {
        return false;
    }
    screen->at.shown = screen->top;
    screen->at.scroll = (uint8_t)(screen->at.shown % NESP_TERM_RING);
    batch->out[batch->len++] = NESP_TERM_RUN_SCROLL;
    batch->out[batch->len++] = screen->at.scroll;
    return true;
}

static bool send_cursor(nesp_term_screen_t *screen, batch_t *batch)
{
    uint8_t x = 0;
    uint8_t y = NO_CURSOR;
    uint32_t line = screen->top + screen->row;
    if (line >= screen->at.shown && line < screen->at.shown + NESP_TERM_ROWS) {
        x = (uint8_t)(8 + 6 * screen->column);
        y = (uint8_t)(8 * (NESP_TERM_TOP + line - screen->at.shown) - 1);
    }
    if (x == screen->at.cursor_x && y == screen->at.cursor_y) {
        return true;
    }
    if (!fits(batch, 3)) {
        return false;
    }
    batch->out[batch->len++] = NESP_TERM_RUN_CURSOR;
    batch->out[batch->len++] = x;
    batch->out[batch->len++] = y;
    screen->at.cursor_x = x;
    screen->at.cursor_y = y;
    return true;
}

/* The next batch's runs, into out. How many bytes; 0 for nothing to do. */
static size_t make_batch(nesp_term_screen_t *screen, uint8_t *out, size_t room)
{
    batch_t batch = {out, 0, room};
    if (screen->at.settled) {
        return 0;
    }
    if (!send_setup(screen, &batch)) {
        return batch.len;
    }
    if (screen->top >= screen->at.shown + NESP_TERM_ROWS) {
        if (!send_jump(screen, &batch)) {
            return batch.len;
        }
    }
    while (screen->at.shown < screen->top) {
        if (!send_step(screen, &batch)) {
            return batch.len;
        }
    }
    bool done = true;
    /* The cursor's line first: that is where the typing is. */
    unsigned cursor = screen->row;
    done = send_line(screen, &batch, cursor) && done;
    for (unsigned shown = 0; shown < NESP_TERM_ROWS; shown++) {
        if (shown != cursor) {
            done = send_line(screen, &batch, shown) && done;
        }
    }
    done = send_cursor(screen, &batch) && done;
    if (done) {
        screen->at.settled = true;
    }
    return batch.len;
}

/* --- the terminal -------------------------------------------------------------- */

static void clear_line(nesp_term_screen_t *screen, uint32_t line)
{
    memset(screen->cells[line % NESP_TERM_ROWS], BLANK, NESP_TERM_COLUMNS);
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

static void put(nesp_term_screen_t *screen, uint8_t code)
{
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
            screen->cells[(screen->top + screen->row) % NESP_TERM_ROWS][screen->column] = BLANK;
        }
        return;
    case '\f':
        for (unsigned row = 0; row < NESP_TERM_ROWS; row++) {
            clear_line(screen, screen->top + row);
        }
        screen->row = 0;
        screen->column = 0;
        return;
    default:
        break;
    }
    if (code < 0x20 || code > 0x7E) {
        return;
    }
    screen->cells[(screen->top + screen->row) % NESP_TERM_ROWS][screen->column] = code;
    if (++screen->column == NESP_TERM_COLUMNS) {
        screen->column = 0;
        new_line(screen);
    }
}

void nesp_term_feed(nesp_term_t *term, const uint8_t *data, size_t len)
{
    nesp_term_screen_t *screen = term->screen;
    if (screen == NULL) {
        return;
    }
    for (size_t at = 0; at < len; at++) {
        put(screen, data[at]);
    }
    if (len > 0) {
        screen->at.settled = false;
    }
}

/* --- the service --------------------------------------------------------------- */

/* The console has just been cleared: its PPU is blank, and has nothing of
 * the screen. The terminal keeps what it has. */
static void forget_console(nesp_term_screen_t *screen)
{
    memset(screen->chr, 0, sizeof(screen->chr));
    memset(screen->names, 0, sizeof(screen->names));
    screen->at.setup = 0;
    screen->at.cursor_x = 0;
    screen->at.cursor_y = NO_CURSOR;
    screen->at.shown = screen->top;
    screen->at.scroll = 0;
    screen->at.settled = false;
    screen->undo_len = 0;
}

static void writes(nesp_term_t *term, const nesp_request_t *request, nesp_reply_t *reply)
{
    if (request->len != 2) {
        reply->status = NESP_ST_BAD_ARG;
        return;
    }
    nesp_term_screen_t *screen = term->screen;
    if (screen == NULL) {
        reply->status = NESP_ST_FAILED;
        return;
    }
    uint8_t applied = request->data[0];
    size_t room = request->data[1];
    if (room > NESP_TERM_ROOM_MAX) {
        room = NESP_TERM_ROOM_MAX;
    }
    if (room > (size_t)reply->max - 1) {
        room = (size_t)reply->max - 1;
    }
    if (room < TILE_RUN + HEAD + 1 + 2) {
        reply->status = NESP_ST_BAD_ARG;
        return;
    }
    bool again = applied == (uint8_t)(term->sent - 1) && term->batch_len > 0;
    if (again && (size_t)term->batch_len - 1 > room && take_back(screen)) {
        /* The last batch did not reach the console, and it asks for less:
         * the console as it was before it, and a smaller one in its place.
         * Its reply was too long for the frame, or so the console guesses. */
        term->sent--;
        again = false;
    }
    if (again) {
        /* The last batch did not reach the console: the same again. */
    } else if (applied == term->sent) {
        begin(screen);
        size_t len = make_batch(screen, term->batch + 1, room);
        if (len == 0) {
            reply->data[0] = applied;   /* nothing new */
            reply->len = 1;
            return;
        }
        term->sent++;
        term->batch[0] = term->sent;
        term->batch_len = (uint8_t)(1 + len);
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
    if (due > 64) {
        due = 64;
        term->demo_ms = now_ms;
    } else {
        term->demo_ms += due * 1000 / term->demo_rate;
    }
    uint8_t text[64];
    for (uint32_t at = 0; at < due; at++) {
        text[at] = (uint8_t)demo_text[term->demo_at++ % (sizeof(demo_text) - 1)];
    }
    nesp_term_feed(term, text, due);
}

static void keys(nesp_term_t *term)
{
    const nesp_hal_t *hal = term->hal;
    if (hal->kbd_read == NULL) {
        return;
    }
    uint8_t typed[NESP_KBD_KEYS_MAX];
    size_t count = hal->kbd_read(hal->ctx, typed, sizeof(typed));
    bool chord = false;
    for (size_t at = 0; at < count; at++) {
        uint8_t key = typed[at];
        if (key == NESP_KEY_WITH_CTRL || key == NESP_KEY_WITH_ALT) {
            chord = true;
            continue;
        }
        if (chord) {
            chord = false;
            continue;
        }
        switch (key) {
        case NESP_KEY_ENTER:
            nesp_term_feed(term, (const uint8_t *)"\r\n", 2);
            break;
        case NESP_KEY_BACKSPACE:
            nesp_term_feed(term, (const uint8_t *)"\b", 1);
            break;
        case NESP_KEY_ESCAPE:
            term->demo_rate = term->demo_rate ? 0 : DEMO_RATE;
            term->demo_started = false;
            break;
        case NESP_KEY_F1:
        case NESP_KEY_F2:
        case NESP_KEY_F3:
        case NESP_KEY_F4:
            term->demo_rate = demo_rates[key - NESP_KEY_F1];
            term->demo_started = false;
            break;
        default:
            if (key >= 0x20 && key <= 0x7E) {
                nesp_term_feed(term, &key, 1);
            }
            break;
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
    char line[96];
    snprintf(line, sizeof(line), "term: %lu batches, %lu bytes; %lu lines behind; demo %u a second",
             (unsigned long)term->batches, (unsigned long)term->bytes,
             (unsigned long)(screen->top - screen->at.shown), (unsigned)term->demo_rate);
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
    keys(term);
    demo(term, now_ms);
    watch(term, now_ms);
    return term->demo_rate != 0;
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
    }
    forget_console(term->screen);
    term->sent = 0;
    term->batch_len = 0;
    term->demo_rate = term->demo_first;
    term->demo_started = false;
}

void nesp_term_service(nesp_service_t *service, nesp_term_t *term, const nesp_hal_t *hal)
{
    memset(term, 0, sizeof(*term));
    term->hal = hal;
    term->demo_first = DEMO_RATE;
    memset(service, 0, sizeof(*service));
    service->id = NESP_SVC_TERM;
    service->name = "TERM";
    service->activate = activate;
    service->handle = handle;
    service->tick = tick;
    service->ctx = term;
}
