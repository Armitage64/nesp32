/* ZOPHAR: a game's music from Zophar's Domain, for the jukebox
 * (apps/jukebox/PLAN.md, "Planned: music from Zophar's Domain").
 *
 * A search is Zophar's own, kept to the NES (search_consoleid=1), and its
 * reply a page of HTML with a table of games, id "gamelist": a row each,
 * whose cell of class "name" has a link to the game's page, and cells of
 * class "year" and "developer". A game's page has a link to a zip whose
 * name says "(EMU)", which holds its NSF and, mostly, a playlist (.m3u),
 * and a table of its tracks, id "tracklist": a row for each of the NSF's
 * songs, in order, the track's name in its cell of class "name" (the
 * music's rows are of class "trackrow", the sound effects' after them
 * not).
 *
 * The pages are read as they come, never held: a tokenizer of HTML that
 * knows tags from text, skips comments, scripts and styles, and undoes the
 * entities, with a few rules for what it is in (nesp_zophar_page_*). The
 * zip is held whole, and unpacked by zip.c. If Zophar's changes its pages
 * this is what stops working; tools/zophar_probe.py runs it against them.
 *
 * Two tasks meet here, as in weather.c. The link's task asks (search,
 * open, tick, state, take). The fetch's task runs body() and done(): it
 * reads the results into `games`, under the hal's lock a row at a time, and
 * a game's page and zip into its own, and says when it is done. A game's
 * page read, the link's task fetches its zip (tick). `generation` is which
 * fetch is wanted, and a reply to another is not looked at.
 *
 * What a game is when it is opened: its NSF, and its tracks, from the
 * zip's playlist, or an NSFe's own, or else every song of the NSF with
 * the page's names for them in order. These are handed to whoever takes
 * them (nesp_zophar_take), which then has them to release.
 */
#include <stdio.h>
#include <string.h>

#include "nesp_services.h"

#define SITE "https://www.zophar.net"
#define GAMES_PATH "/music/nintendo-nes-nsf/"
#define AGENT "nesp32-jukebox/0.1 (NES music from Zophar's Domain on a nesp32; " \
              "+https://github.com/Armitage64/nesp32)"

enum { STEP_SEARCH = 1, STEP_PAGE, STEP_ZIP };

/* --- a page, read as it comes -------------------------------------------------- */

enum { M_TEXT, M_TAG, M_COMMENT };
enum { T_NONE, T_GAMES, T_TRACKS };
enum { C_NONE, C_NAME, C_YEAR, C_MAKER, C_TRACK, C_OTHER };
enum { RAW_NONE, RAW_SCRIPT, RAW_STYLE };

static char lower(char letter)
{
    return letter >= 'A' && letter <= 'Z' ? (char)(letter - 'A' + 'a') : letter;
}

static bool space(uint8_t byte)
{
    return byte == ' ' || byte == '\t' || byte == '\n' || byte == '\r' || byte == '\f';
}

/* Is the text being read now one of a field's? */
static bool collecting(const nesp_zophar_page_t *page)
{
    return (page->cell == C_NAME && page->in_link) || page->cell == C_YEAR
           || page->cell == C_MAKER || page->cell == C_TRACK;
}

/* A character of text, as the console's font has it: spaces run together
 * and none at the start, and what is not ASCII a "?". */
static void put_text(nesp_zophar_page_t *page, uint32_t character)
{
    if (!collecting(page)) {
        return;
    }
    if (character == ' ' || character == '\t' || character == '\n' || character == '\r'
        || character == 0xA0) {
        page->spaced = page->text_len != 0;
        return;
    }
    if (character < 0x20 || character == 0x7F) {
        return;
    }
    if (page->spaced) {
        page->spaced = false;
        if (page->text_len + 1 < NESP_ZOPHAR_TEXT) {
            page->text[page->text_len++] = ' ';
        }
    }
    if (page->text_len + 1 < NESP_ZOPHAR_TEXT) {
        page->text[page->text_len++] = character < 0x80 ? (char)character : '?';
    }
}

/* A byte of the page's text: a character of UTF-8 is one "?". */
static void put_byte(nesp_zophar_page_t *page, uint8_t byte)
{
    if (byte >= 0x80 && byte < 0xC0 && page->utf8_left != 0) {
        page->utf8_left--;
        return;
    }
    page->utf8_left = byte >= 0xF0 ? 3 : byte >= 0xE0 ? 2 : byte >= 0xC0 ? 1 : 0;
    put_text(page, byte);
}

/* An entity's character (the part between & and ;), or 0 if it is none
 * this knows. */
static uint32_t entity_value(const char *name, size_t len)
{
    static const struct {
        const char *name;
        uint32_t value;
    } named[] = {{"amp", '&'}, {"lt", '<'}, {"gt", '>'}, {"quot", '"'}, {"apos", '\''},
                 {"nbsp", 0xA0}, {"ndash", '-'}, {"mdash", '-'}, {"rsquo", '\''},
                 {"lsquo", '\''}, {"rdquo", '"'}, {"ldquo", '"'}, {"hellip", 0x2026}};
    if (len > 1 && name[0] == '#') {
        uint32_t value = 0;
        bool hex = name[1] == 'x' || name[1] == 'X';
        size_t at = hex ? 2 : 1;
        if (at == len) {
            return 0;
        }
        for (; at < len; at++) {
            char digit = lower(name[at]);
            uint32_t of;
            if (digit >= '0' && digit <= '9') {
                of = (uint32_t)(digit - '0');
            } else if (hex && digit >= 'a' && digit <= 'f') {
                of = (uint32_t)(digit - 'a' + 10);
            } else {
                return 0;
            }
            value = value * (hex ? 16 : 10) + of;
            if (value > 0x10FFFF) {
                return 0;
            }
        }
        return value;
    }
    for (size_t index = 0; index < sizeof(named) / sizeof(named[0]); index++) {
        if (strlen(named[index].name) == len && memcmp(named[index].name, name, len) == 0) {
            return named[index].value;
        }
    }
    return 0;
}

/* An entity begun with & and not ended: what it was, as text. */
static void entity_flush(nesp_zophar_page_t *page)
{
    put_byte(page, '&');
    for (uint8_t index = 0; index < page->entity_len; index++) {
        put_byte(page, (uint8_t)page->entity[index]);
    }
    page->entity_len = 0;
}

/* A tag's value of an attribute, its entities undone, into out. False if
 * it has none. */
static bool attribute(const nesp_zophar_page_t *page, const char *name, char *out, size_t max)
{
    const char *tag = page->tag;
    size_t len = page->tag_len;
    size_t name_len = strlen(name);
    size_t at = 0;
    while (at < len && !space((uint8_t)tag[at])) {
        at++;                       /* past the tag's own name */
    }
    while (at < len) {
        while (at < len && (space((uint8_t)tag[at]) || tag[at] == '/')) {
            at++;
        }
        size_t from = at;
        while (at < len && tag[at] != '=' && !space((uint8_t)tag[at])) {
            at++;
        }
        size_t key_len = at - from;
        while (at < len && space((uint8_t)tag[at])) {
            at++;
        }
        const char *value = "";
        size_t value_len = 0;
        if (at < len && tag[at] == '=') {
            at++;
            while (at < len && space((uint8_t)tag[at])) {
                at++;
            }
            char quote = at < len && (tag[at] == '"' || tag[at] == '\'') ? tag[at] : 0;
            if (quote != 0) {
                at++;
            }
            value = tag + at;
            while (at < len && (quote != 0 ? tag[at] != quote : !space((uint8_t)tag[at]))) {
                at++;
            }
            value_len = (size_t)(tag + at - value);
            if (quote != 0 && at < len) {
                at++;
            }
        }
        bool same = key_len == name_len;
        for (size_t index = 0; same && index < name_len; index++) {
            same = lower(tag[from + index]) == name[index];
        }
        if (same) {
            size_t made = 0;
            for (size_t index = 0; index < value_len && made + 1 < max; index++) {
                if (value[index] == '&' && value_len - index >= 5
                    && memcmp(value + index, "&amp;", 5) == 0) {
                    out[made++] = '&';
                    index += 4;
                } else {
                    out[made++] = value[index];
                }
            }
            out[made] = 0;
            return true;
        }
        if (key_len == 0) {
            at++;
        }
    }
    return false;
}

/* Does a tag's class have this word among its words? */
static bool has_class(const nesp_zophar_page_t *page, const char *word)
{
    char classes[64];
    if (!attribute(page, "class", classes, sizeof(classes))) {
        return false;
    }
    size_t len = strlen(word);
    for (const char *at = classes; *at != 0;) {
        while (*at == ' ') {
            at++;
        }
        const char *end = at;
        while (*end != 0 && *end != ' ') {
            end++;
        }
        if ((size_t)(end - at) == len && memcmp(at, word, len) == 0) {
            return true;
        }
        at = end;
    }
    return false;
}

static bool ends_with(const char *text, const char *end)
{
    size_t len = strlen(text);
    size_t end_len = strlen(end);
    if (len < end_len) {
        return false;
    }
    for (size_t index = 0; index < end_len; index++) {
        if (lower(text[len - end_len + index]) != end[index]) {
            return false;
        }
    }
    return true;
}

static bool contains(const char *text, const char *part)
{
    size_t len = strlen(part);
    for (; *text != 0; text++) {
        size_t index = 0;
        while (index < len && text[index] != 0 && lower(text[index]) == part[index]) {
            index++;
        }
        if (index == len) {
            return true;
        }
    }
    return false;
}

/* The text read so far of a field, into it, and no more read. */
static void take_text(nesp_zophar_page_t *page, char *out, size_t max)
{
    size_t len = page->text_len < max - 1 ? page->text_len : max - 1;
    memcpy(out, page->text, len);
    out[len] = 0;
    page->text_len = 0;
    page->spaced = false;
}

/* A link of a game's, from a search's results or anywhere: its slug. */
static bool game_slug(const char *href, char *slug)
{
    const char *path = href;
    if (strncmp(path, SITE, strlen(SITE)) == 0) {
        path += strlen(SITE);
    }
    if (strncmp(path, GAMES_PATH, strlen(GAMES_PATH)) != 0) {
        return false;
    }
    path += strlen(GAMES_PATH);
    size_t len = 0;
    while (path[len] != 0 && path[len] != '?' && path[len] != '#' && path[len] != '/') {
        len++;
    }
    if (len == 0 || len >= NESP_ZOPHAR_SLUG) {
        return false;
    }
    memcpy(slug, path, len);
    slug[len] = 0;
    return true;
}

static void tag_done(nesp_zophar_page_t *page)
{
    page->tag[page->tag_len] = 0;
    const char *tag = page->tag;
    bool closing = tag[0] == '/';
    if (closing) {
        tag++;
    }
    char name[12];
    size_t len = 0;
    while (tag[len] != 0 && !space((uint8_t)tag[len]) && tag[len] != '/' && len + 1 < sizeof(name)) {
        name[len] = lower(tag[len]);
        len++;
    }
    name[len] = 0;
    char value[NESP_ZOPHAR_URL];

    if (!closing && (strcmp(name, "script") == 0 || strcmp(name, "style") == 0)) {
        page->raw = name[1] == 'c' ? RAW_SCRIPT : RAW_STYLE;
        page->raw_match = 0;
        return;
    }
    if (strcmp(name, "table") == 0) {
        if (closing) {
            page->table = T_NONE;
        } else if (attribute(page, "id", value, sizeof(value))) {
            page->table = strcmp(value, "gamelist") == 0    ? T_GAMES
                          : strcmp(value, "tracklist") == 0 ? T_TRACKS
                                                            : T_NONE;
        }
        page->cell = C_NONE;
        return;
    }
    if (strcmp(name, "a") == 0 && !closing && attribute(page, "href", value, sizeof(value))) {
        if (page->zip[0] == 0 && (contains(value, "(emu)") || contains(value, "%28emu%29"))
            && ends_with(value, ".zip") && strncmp(value, "https://", 8) == 0) {
            snprintf(page->zip, sizeof(page->zip), "%s", value);
        }
        if (page->table == T_GAMES && page->cell == C_NAME && !page->row_game
            && game_slug(value, page->row.slug)) {
            page->row_game = true;
            page->in_link = true;
            page->text_len = 0;
            page->spaced = false;
        }
        return;
    }
    if (strcmp(name, "a") == 0 && closing) {
        if (page->cell == C_NAME && page->in_link) {
            take_text(page, page->row.title, sizeof(page->row.title));
            page->in_link = false;
        }
        return;
    }
    if (page->table == T_NONE) {
        return;
    }
    if (strcmp(name, "tr") == 0) {
        if (closing) {
            if (page->table == T_GAMES && page->row_game && page->row.title[0] != 0
                && page->game != NULL) {
                page->game(page->ctx, &page->row);
            }
        } else {
            memset(&page->row, 0, sizeof(page->row));
            /* In the tracks, every row is a song's, in order: the music's
             * rows ("trackrow") and the sound effects' after them alike. */
            page->row_game = page->table == T_TRACKS;
        }
        page->cell = C_NONE;
        page->in_link = false;
        return;
    }
    if (strcmp(name, "td") == 0) {
        if (closing) {
            if (page->cell == C_YEAR) {
                take_text(page, page->row.year, sizeof(page->row.year));
            } else if (page->cell == C_MAKER) {
                take_text(page, page->row.maker, sizeof(page->row.maker));
            } else if (page->cell == C_TRACK) {
                char track[NESP_ZOPHAR_NAME];
                take_text(page, track, sizeof(track));
                if (page->track != NULL) {
                    page->track(page->ctx, track);
                }
            }
            page->cell = C_NONE;
            page->in_link = false;
            return;
        }
        page->text_len = 0;
        page->spaced = false;
        if (page->table == T_GAMES) {
            page->cell = has_class(page, "name")        ? C_NAME
                         : has_class(page, "year")      ? C_YEAR
                         : has_class(page, "developer") ? C_MAKER
                                                        : C_OTHER;
        } else {
            page->cell = page->row_game && has_class(page, "name") ? C_TRACK : C_OTHER;
        }
    }
}

void nesp_zophar_page_init(nesp_zophar_page_t *page, void *ctx,
                           void (*game)(void *, const nesp_zophar_game_t *),
                           void (*track)(void *, const char *))
{
    memset(page, 0, sizeof(*page));
    page->ctx = ctx;
    page->game = game;
    page->track = track;
}

void nesp_zophar_page_feed(nesp_zophar_page_t *page, const uint8_t *data, size_t len)
{
    static const char script_end[] = "</script";
    static const char style_end[] = "</style";
    for (size_t at = 0; at < len; at++) {
        uint8_t byte = data[at];
        switch (page->mode) {
        case M_TEXT:
            if (page->raw != RAW_NONE) {
                const char *end = page->raw == RAW_SCRIPT ? script_end : style_end;
                size_t end_len = strlen(end);
                page->raw_match = lower((char)byte) == end[page->raw_match]
                                      ? (uint8_t)(page->raw_match + 1)
                                      : (lower((char)byte) == end[0] ? 1 : 0);
                if (page->raw_match == end_len) {
                    page->raw = RAW_NONE;
                    page->mode = M_TAG;
                    page->tag_len = (uint16_t)(end_len - 1);
                    memcpy(page->tag, end + 1, end_len - 1);
                    page->tag_over = false;
                }
                break;
            }
            if (page->in_entity) {
                if (byte == ';') {
                    uint32_t value = entity_value(page->entity, page->entity_len);
                    page->in_entity = false;
                    if (value != 0) {
                        put_text(page, value);
                        page->entity_len = 0;
                    } else {
                        entity_flush(page);
                        put_byte(page, ';');
                    }
                    break;
                }
                bool part = (byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z')
                            || (byte >= '0' && byte <= '9') || byte == '#';
                if (part && page->entity_len < sizeof(page->entity)) {
                    page->entity[page->entity_len++] = (char)byte;
                    break;
                }
                /* Not an entity after all: what it was is text, and this
                 * byte is read as any other. */
                page->in_entity = false;
                entity_flush(page);
            }
            if (byte == '&') {
                page->in_entity = true;
                page->entity_len = 0;
            } else if (byte == '<') {
                page->mode = M_TAG;
                page->tag_len = 0;
                page->tag_over = false;
            } else {
                put_byte(page, byte);
            }
            break;
        case M_TAG:
            if (byte == '>') {
                page->mode = M_TEXT;
                if (!page->tag_over) {
                    tag_done(page);
                }
                break;
            }
            if (page->tag_len + 1 < NESP_ZOPHAR_TAG) {
                page->tag[page->tag_len++] = (char)byte;
                if (page->tag_len == 3 && memcmp(page->tag, "!--", 3) == 0) {
                    page->mode = M_COMMENT;
                    page->raw_match = 0;
                }
            } else {
                page->tag_over = true;
            }
            break;
        default:                    /* a comment, to its --> */
            if (byte == '-') {
                page->raw_match = page->raw_match < 2 ? (uint8_t)(page->raw_match + 1) : 2;
            } else if (byte == '>' && page->raw_match == 2) {
                page->mode = M_TEXT;
                page->raw_match = 0;
            } else {
                page->raw_match = 0;
            }
            break;
        }
    }
}

/* --- the addresses ------------------------------------------------------------- */

static size_t put_encoded(const char *text, size_t len, char *out, size_t made, size_t max,
                          bool plus)
{
    static const char hex[] = "0123456789ABCDEF";
    for (size_t index = 0; index < len; index++) {
        uint8_t byte = (uint8_t)text[index];
        bool plain = (byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z')
                     || (byte >= '0' && byte <= '9') || byte == '-' || byte == '_' || byte == '.'
                     || byte == '~';
        if (plain || (plus && byte == ' ')) {
            if (made + 1 >= max) {
                return 0;
            }
            out[made++] = plain ? (char)byte : '+';
        } else {
            if (made + 3 >= max) {
                return 0;
            }
            out[made++] = '%';
            out[made++] = hex[byte >> 4];
            out[made++] = hex[byte & 0x0F];
        }
    }
    return made;
}

static size_t put_plain(const char *text, char *out, size_t made, size_t max)
{
    size_t len = strlen(text);
    if (made + len >= max) {
        return 0;
    }
    memcpy(out + made, text, len);
    return made + len;
}

size_t nesp_zophar_search_url(const char *words, size_t len, char *out, size_t max)
{
    if (len == 0 || len > NESP_ZOPHAR_WORDS) {
        return 0;
    }
    size_t made = put_plain(SITE "/music/search?search=", out, 0, max);
    made = made != 0 ? put_encoded(words, len, out, made, max, true) : 0;
    made = made != 0 ? put_plain("&search_consoleid=1", out, made, max) : 0;
    if (made != 0) {
        out[made] = 0;
    }
    return made;
}

size_t nesp_zophar_page_url(const char *slug, char *out, size_t max)
{
    size_t len = strlen(slug);
    if (len == 0) {
        return 0;
    }
    size_t made = put_plain(SITE GAMES_PATH, out, 0, max);
    made = made != 0 ? put_encoded(slug, len, out, made, max, false) : 0;
    if (made != 0) {
        out[made] = 0;
    }
    return made;
}

/* --- the fetch's task ---------------------------------------------------------- */

static void lock(nesp_zophar_t *zophar)
{
    zophar->hal->lock(zophar->hal->ctx);
}

static void unlock(nesp_zophar_t *zophar)
{
    zophar->hal->unlock(zophar->hal->ctx);
}

static bool current(nesp_zophar_t *zophar, uint32_t id)
{
    lock(zophar);
    bool same = zophar->generation == id;
    unlock(zophar);
    return same;
}

/* As the console's own messages are: capitals. Called locked. */
static void say(nesp_zophar_t *zophar, const char *why)
{
    size_t len = 0;
    for (; why[len] != 0 && len + 1 < NESP_ZOPHAR_WHY; len++) {
        char letter = why[len];
        zophar->why[len] = letter >= 'a' && letter <= 'z' ? (char)(letter - 'a' + 'A') : letter;
    }
    zophar->why[len] = 0;
}

static void fail(nesp_zophar_t *zophar, uint32_t id, const char *why)
{
    lock(zophar);
    if (zophar->generation == id) {
        zophar->state = NESP_ZOPHAR_FAILED;
        say(zophar, why);
    }
    unlock(zophar);
}

static void on_game(void *ctx, const nesp_zophar_game_t *game)
{
    nesp_zophar_t *zophar = ctx;
    lock(zophar);
    if (zophar->generation == zophar->parsing && zophar->game_count < NESP_ZOPHAR_GAMES) {
        zophar->games[zophar->game_count++] = *game;
    }
    unlock(zophar);
}

static void on_track(void *ctx, const char *name)
{
    nesp_zophar_t *zophar = ctx;
    if (zophar->name_count < NESP_ZOPHAR_TRACKS) {
        snprintf(zophar->names[zophar->name_count++], NESP_ZOPHAR_NAME, "%s", name);
    }
}

static void release(nesp_zophar_t *zophar, void *memory)
{
    if (memory != NULL) {
        zophar->hal->release(zophar->hal->ctx, memory);
    }
}

/* The first of a reply: what it is of, and nothing of the last one's. */
static void begin_reply(nesp_zophar_t *zophar, uint32_t id)
{
    lock(zophar);
    zophar->step = zophar->wanted_step;
    unlock(zophar);
    zophar->parsing = id;
    zophar->status = 200;
    zophar->known = false;
    zophar->length = 0;
    release(zophar, zophar->zip);
    zophar->zip = NULL;
    zophar->zip_len = zophar->zip_max = 0;
    if (zophar->step == STEP_PAGE) {
        zophar->name_count = 0;
    }
    nesp_zophar_page_init(&zophar->page, zophar, on_game, on_track);
}

static void head(void *ctx, uint32_t id, uint16_t status, const char *type, uint32_t length)
{
    (void)type;
    nesp_zophar_t *zophar = ctx;
    if (!current(zophar, id)) {
        return;
    }
    begin_reply(zophar, id);
    zophar->status = status;
    zophar->known = length != NESP_HTTP_LENGTH_UNKNOWN;
    zophar->length = length;
}

static bool body(void *ctx, uint32_t id, const uint8_t *data, size_t len)
{
    nesp_zophar_t *zophar = ctx;
    if (!current(zophar, id)) {
        return false;
    }
    if (zophar->parsing != id) {
        begin_reply(zophar, id);
    }
    if (zophar->status != 200) {
        return false;               /* what it says is not looked at */
    }
    if (zophar->step != STEP_ZIP) {
        nesp_zophar_page_feed(&zophar->page, data, len);
        return true;
    }
    if (zophar->zip == NULL) {
        zophar->zip_max = zophar->known && zophar->length <= NESP_ZOPHAR_ZIP_MAX
                              ? zophar->length : NESP_ZOPHAR_ZIP_MAX;
        zophar->zip = zophar->hal->alloc(zophar->hal->ctx, zophar->zip_max != 0
                                                               ? zophar->zip_max : 1);
        if (zophar->zip == NULL) {
            return false;
        }
    }
    if (len > zophar->zip_max - zophar->zip_len) {
        zophar->zip_max = 0;        /* too big: given up */
        return false;
    }
    memcpy(zophar->zip + zophar->zip_len, data, len);
    zophar->zip_len += len;
    return true;
}

/* The zip, read: its NSF and its tracks, ready to be taken. */
static void opened(nesp_zophar_t *zophar, uint32_t id)
{
    nesp_zip_entry_t entries[32];
    size_t count = nesp_zip_entries(zophar->zip, zophar->zip_len, entries,
                                    sizeof(entries) / sizeof(entries[0]));
    if (count > sizeof(entries) / sizeof(entries[0])) {
        count = sizeof(entries) / sizeof(entries[0]);
    }
    const nesp_zip_entry_t *music = NULL;
    const nesp_zip_entry_t *playlist = NULL;
    for (size_t index = 0; index < count; index++) {
        char name[16];
        size_t tail = entries[index].name_len < sizeof(name) - 1 ? entries[index].name_len
                                                                 : sizeof(name) - 1;
        memcpy(name, entries[index].name + entries[index].name_len - tail, tail);
        name[tail] = 0;
        if (music == NULL && (ends_with(name, ".nsf") || ends_with(name, ".nsfe"))) {
            music = &entries[index];
        } else if (playlist == NULL && ends_with(name, ".m3u")) {
            playlist = &entries[index];
        }
    }
    if (music == NULL) {
        fail(zophar, id, "No NSF in the game's zip");
        return;
    }
    const nesp_hal_t *hal = zophar->hal;
    uint8_t *nsf = music->len != 0 ? hal->alloc(hal->ctx, music->len) : NULL;
    nesp_nsf_track_t *tracks = hal->alloc(hal->ctx, NESP_ZOPHAR_TRACKS * sizeof(*tracks));
    nesp_nsf_t *probe = hal->alloc(hal->ctx, sizeof(*probe));
    uint8_t *text = playlist != NULL && playlist->len != 0 && playlist->len <= 65536
                        ? hal->alloc(hal->ctx, playlist->len) : NULL;
    const char *why = NULL;
    char needs[NESP_ZOPHAR_WHY];
    size_t track_count = 0;
    if (nsf == NULL || tracks == NULL || probe == NULL) {
        why = "The nesp32 is out of memory";
    } else if (!nesp_zip_unpack(music, nsf, music->len)) {
        why = "The game's zip is damaged";
    } else if (!nesp_nsf_open(probe, nsf, music->len)) {
        if (probe->why == NESP_NSF_CHIPS) {
            static const char *const chips[] = {"VRC6", "VRC7", "FDS", "MMC5", "N163", "5B"};
            size_t at = (size_t)snprintf(needs, sizeof(needs), "Needs");
            for (size_t bit = 0; bit < 6 && at < sizeof(needs); bit++) {
                if (probe->chips & (1u << bit)) {
                    at += (size_t)snprintf(needs + at, sizeof(needs) - at, " %s", chips[bit]);
                }
            }
            why = needs;
        } else {
            why = "Not an NSF this can play";
        }
    } else {
        if (text != NULL && nesp_zip_unpack(playlist, text, playlist->len)) {
            nesp_nsf_track_t *all = hal->alloc(hal->ctx, NESP_ZOPHAR_TRACKS * sizeof(*all));
            size_t listed = all != NULL ? nesp_m3u_tracks(text, playlist->len, all,
                                                          NESP_ZOPHAR_TRACKS) : 0;
            for (size_t index = 0; index < listed && index < NESP_ZOPHAR_TRACKS; index++) {
                if (all[index].song < probe->songs) {
                    tracks[track_count++] = all[index];
                }
            }
            release(zophar, all);
        }
        if (track_count == 0) {
            track_count = nesp_nsfe_tracks(nsf, music->len, tracks, NESP_ZOPHAR_TRACKS);
            if (track_count > NESP_ZOPHAR_TRACKS) {
                track_count = NESP_ZOPHAR_TRACKS;
            }
        }
        if (track_count == 0) {
            for (unsigned song = 0; song < probe->songs; song++) {
                nesp_nsf_track_t *track = &tracks[track_count++];
                memset(track, 0, sizeof(*track));
                track->song = (uint8_t)song;
                track->length_ms = -1;
                track->fade_ms = -1;
                if (song < zophar->name_count) {
                    snprintf(track->title, sizeof(track->title), "%s", zophar->names[song]);
                }
            }
        }
    }
    release(zophar, text);
    release(zophar, probe);
    if (why != NULL) {
        release(zophar, nsf);
        release(zophar, tracks);
        fail(zophar, id, why);
        return;
    }
    lock(zophar);
    if (zophar->generation == id) {
        release(zophar, zophar->nsf);   /* one not taken */
        release(zophar, zophar->tracks);
        zophar->nsf = nsf;
        zophar->nsf_len = music->len;
        zophar->tracks = tracks;
        zophar->track_count = (uint16_t)track_count;
        zophar->state = NESP_ZOPHAR_OPENED;
        nsf = NULL;
        tracks = NULL;
    }
    unlock(zophar);
    release(zophar, nsf);
    release(zophar, tracks);
}

static void done(void *ctx, uint32_t id, bool ok, const char *why)
{
    nesp_zophar_t *zophar = ctx;
    if (!current(zophar, id)) {
        return;
    }
    if (zophar->parsing != id) {
        begin_reply(zophar, id);    /* nothing came */
    }
    if (!ok) {
        fail(zophar, id, why != NULL && why[0] != 0 ? why : "The fetch failed");
    } else if (zophar->status != 200) {
        char said[NESP_ZOPHAR_WHY];
        snprintf(said, sizeof(said), zophar->status == 404 ? "Zophar's has no such game"
                                                            : "The site said %u",
                 zophar->status);
        fail(zophar, id, said);
    } else if (zophar->step == STEP_SEARCH) {
        lock(zophar);
        if (zophar->generation == id) {
            zophar->state = NESP_ZOPHAR_FOUND;
        }
        unlock(zophar);
    } else if (zophar->step == STEP_PAGE) {
        if (zophar->page.zip[0] == 0) {
            fail(zophar, id, "The game's page has no NSF");
        } else {
            memcpy(zophar->zip_url, zophar->page.zip, sizeof(zophar->zip_url));
            lock(zophar);
            if (zophar->generation == id) {
                zophar->page_landed = true;
            }
            unlock(zophar);
        }
    } else if (zophar->zip == NULL || zophar->zip_max == 0) {
        fail(zophar, id, zophar->zip == NULL ? "The nesp32 is out of memory"
                                             : "The game's zip is too big");
    } else {
        opened(zophar, id);
    }
    release(zophar, zophar->zip);
    zophar->zip = NULL;
}

/* --- the link's task ----------------------------------------------------------- */

bool nesp_zophar_init(nesp_zophar_t *zophar, const nesp_hal_t *hal)
{
    memset(zophar, 0, sizeof(*zophar));
    zophar->hal = hal;
    zophar->sink.ctx = zophar;
    zophar->sink.body = body;
    zophar->sink.done = done;
    zophar->sink.head = head;
    zophar->games = hal->alloc(hal->ctx, NESP_ZOPHAR_GAMES * sizeof(*zophar->games));
    zophar->names = hal->alloc(hal->ctx, NESP_ZOPHAR_TRACKS * sizeof(*zophar->names));
    if (zophar->games == NULL || zophar->names == NULL) {
        nesp_zophar_free(zophar);
        return false;
    }
    return true;
}

void nesp_zophar_free(nesp_zophar_t *zophar)
{
    if (zophar->hal == NULL) {
        return;
    }
    lock(zophar);
    zophar->generation++;           /* no fetch's any more */
    unlock(zophar);
    zophar->hal->fetch_stop(zophar->hal->ctx);
    release(zophar, zophar->games);
    release(zophar, zophar->names);
    release(zophar, zophar->nsf);
    release(zophar, zophar->tracks);
    release(zophar, zophar->zip);
    zophar->games = NULL;
    zophar->names = NULL;
    zophar->nsf = NULL;
    zophar->tracks = NULL;
    zophar->zip = NULL;
}

/* A fetch, of what step says, in place of any other. */
static bool fetch(nesp_zophar_t *zophar, uint8_t step, uint8_t state, const char *url)
{
    nesp_wifi_t wifi;
    memset(&wifi, 0, sizeof(wifi));
    zophar->hal->wifi(zophar->hal->ctx, &wifi);
    lock(zophar);
    zophar->generation++;
    zophar->wanted_step = step;
    zophar->page_landed = false;
    zophar->state = state;
    zophar->why[0] = 0;
    uint32_t id = zophar->generation;
    if (wifi.state != NESP_WIFI_JOINED) {
        zophar->state = NESP_ZOPHAR_FAILED;
        say(zophar, "The nesp32 has no Wi-Fi");
    }
    unlock(zophar);
    if (wifi.state != NESP_WIFI_JOINED) {
        zophar->hal->fetch_stop(zophar->hal->ctx);
        return false;
    }
    if (!zophar->hal->fetch(zophar->hal->ctx, url, AGENT, id, &zophar->sink)) {
        fail(zophar, id, "The nesp32 is busy");
        return false;
    }
    return true;
}

bool nesp_zophar_search(nesp_zophar_t *zophar, const char *words, size_t len)
{
    char url[NESP_ZOPHAR_URL];
    if (zophar->games == NULL) {
        return false;
    }
    lock(zophar);
    zophar->game_count = 0;
    unlock(zophar);
    if (nesp_zophar_search_url(words, len, url, sizeof(url)) == 0) {
        lock(zophar);
        zophar->generation++;
        zophar->state = NESP_ZOPHAR_FAILED;
        say(zophar, "No words to search for");
        unlock(zophar);
        return false;
    }
    return fetch(zophar, STEP_SEARCH, NESP_ZOPHAR_SEARCHING, url);
}

bool nesp_zophar_open(nesp_zophar_t *zophar, uint16_t index)
{
    char url[NESP_ZOPHAR_URL];
    char slug[NESP_ZOPHAR_SLUG];
    lock(zophar);
    bool there = zophar->games != NULL && index < zophar->game_count;
    if (there) {
        memcpy(slug, zophar->games[index].slug, sizeof(slug));
        zophar->opened = index;
    }
    unlock(zophar);
    if (!there || nesp_zophar_page_url(slug, url, sizeof(url)) == 0) {
        return false;
    }
    return fetch(zophar, STEP_PAGE, NESP_ZOPHAR_OPENING, url);
}

void nesp_zophar_tick(nesp_zophar_t *zophar)
{
    lock(zophar);
    bool landed = zophar->page_landed;
    zophar->page_landed = false;
    unlock(zophar);
    if (landed) {
        /* The page's link to its zip: the fetch's task has done with it. */
        char url[NESP_ZOPHAR_URL];
        memcpy(url, zophar->zip_url, sizeof(url));
        fetch(zophar, STEP_ZIP, NESP_ZOPHAR_OPENING, url);
    }
}

uint8_t nesp_zophar_state(nesp_zophar_t *zophar, char *why)
{
    lock(zophar);
    uint8_t state = zophar->state;
    if (why != NULL) {
        memcpy(why, zophar->why, NESP_ZOPHAR_WHY);
    }
    unlock(zophar);
    return state;
}

bool nesp_zophar_take(nesp_zophar_t *zophar, uint8_t **nsf, size_t *nsf_len,
                      nesp_nsf_track_t **tracks, uint16_t *track_count)
{
    lock(zophar);
    bool there = zophar->state == NESP_ZOPHAR_OPENED && zophar->nsf != NULL;
    if (there) {
        *nsf = zophar->nsf;
        *nsf_len = zophar->nsf_len;
        *tracks = zophar->tracks;
        *track_count = zophar->track_count;
        zophar->nsf = NULL;
        zophar->tracks = NULL;
    }
    unlock(zophar);
    return there;
}

bool nesp_zophar_game(nesp_zophar_t *zophar, uint16_t index, nesp_zophar_game_t *game)
{
    lock(zophar);
    bool there = zophar->games != NULL && index < zophar->game_count;
    if (there) {
        *game = zophar->games[index];
    }
    unlock(zophar);
    return there;
}

uint16_t nesp_zophar_games(nesp_zophar_t *zophar)
{
    lock(zophar);
    uint16_t count = zophar->game_count;
    unlock(zophar);
    return count;
}
