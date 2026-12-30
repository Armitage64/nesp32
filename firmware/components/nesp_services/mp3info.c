/* What an MP3 file says of itself (nesp_song.h): who it is by and what it
 * is called, from the ID3v2 tag at its start, and how long it plays, from
 * its first frame. This is read on the way to a list of the tracks, so it
 * is a few short reads: a tag's picture, which may be most of a megabyte,
 * is passed over.
 */
#include <string.h>

#include "nesp_song.h"
#include "nesp_text.h"

#define FIELDS_MAX 64               /* fields of a tag looked at */
#define RAW_MAX 192                 /* bytes of a name read */
#define SEARCH 4096u                /* from the tag's end, for the first frame */
#define WINDOW 256u

typedef struct {
    nesp_mp3_read_t read;
    void *ctx;
    uint32_t size;
} file_t;

static bool get(const file_t *file, uint32_t at, uint8_t *out, size_t len)
{
    return at < file->size && len <= file->size - at && file->read(file->ctx, at, out, len) == len;
}

static uint32_t big(const uint8_t *data, int bytes)
{
    uint32_t value = 0;
    for (int index = 0; index < bytes; index++) {
        value = value << 8 | data[index];
    }
    return value;
}

/* Seven bits of each byte, as a tag writes its lengths. */
static uint32_t synchsafe(const uint8_t *data)
{
    return (uint32_t)(data[0] & 0x7F) << 21 | (uint32_t)(data[1] & 0x7F) << 14
           | (uint32_t)(data[2] & 0x7F) << 7 | (uint32_t)(data[3] & 0x7F);
}

/* --- text ------------------------------------------------------------------------ */

/* The next character of UTF-8. A byte that begins none is itself. */
static uint32_t utf8(const uint8_t *data, size_t len, size_t *at)
{
    uint8_t lead = data[(*at)++];
    int more = lead >= 0xF0 ? 3 : lead >= 0xE0 ? 2 : lead >= 0xC0 ? 1 : 0;
    if (more == 0 || len - *at < (size_t)more) {
        return lead;
    }
    uint32_t code = lead & (0x3Fu >> more);
    for (int index = 0; index < more; index++) {
        if ((data[*at + (size_t)index] & 0xC0) != 0x80) {
            return lead;
        }
        code = code << 6 | (data[*at + (size_t)index] & 0x3Fu);
    }
    *at += (size_t)more;
    return code;
}

/* A name in one of ID3's four encodings, as ASCII. */
static void name(const uint8_t *data, size_t len, char *out)
{
    size_t used = 0;
    size_t at = 1;
    uint8_t encoding = len != 0 ? data[0] : 0;
    bool little = false;
    if (encoding == 1 && len >= 3) {
        little = data[1] == 0xFF && data[2] == 0xFE;
        at = 3;
    }
    while (at < len) {
        uint32_t code;
        if (encoding == 1 || encoding == 2) {
            if (len - at < 2) {
                break;
            }
            code = little ? (uint32_t)(data[at] | data[at + 1] << 8) : big(data + at, 2);
            at += 2;
        } else if (encoding == 3) {
            code = utf8(data, len, &at);
        } else {
            code = data[at++];
        }
        if (code == 0) {
            break;
        }
        char text[4];
        int count = nesp_to_ascii(code, text);
        if (count < 0) {
            text[0] = '?';
            count = 1;
        }
        for (int index = 0; index < count && used < NESP_SONG_TEXT - 1; index++) {
            out[used++] = text[index] == '\n' ? ' ' : text[index];
        }
    }
    while (used != 0 && out[used - 1] == ' ') {
        used--;
    }
    out[used] = 0;
}

/* --- the tag --------------------------------------------------------------------- */

/* The names in the tag at the file's start. Returns where it ends: 0 if
 * there is none. */
static uint32_t tag(const file_t *file, nesp_mp3_info_t *out)
{
    uint8_t head[10];
    if (!get(file, 0, head, sizeof(head)) || memcmp(head, "ID3", 3) != 0) {
        return 0;
    }
    uint8_t version = head[3];
    uint32_t end = 10 + synchsafe(head + 6);
    uint32_t after = end + (version == 4 && (head[5] & 0x10) ? 10 : 0);     /* its footer */
    uint32_t at = 10;
    if (version < 2 || version > 4) {
        return after;
    }
    if (version > 2 && (head[5] & 0x40)) {      /* an extended header */
        if (!get(file, at, head, 4)) {
            return after;
        }
        at += version == 4 ? synchsafe(head) : 4 + big(head, 4);
    }
    size_t header = version == 2 ? 6 : 10;
    for (int field = 0; field < FIELDS_MAX && at + header < end; field++) {
        if ((out->title[0] != 0 && out->artist[0] != 0) || !get(file, at, head, header)
            || head[0] == 0) {
            break;
        }
        uint32_t len = version == 2 ? big(head + 3, 3)
                       : version == 3 ? big(head + 4, 4) : synchsafe(head + 4);
        at += (uint32_t)header;
        if (len > end - at) {
            break;
        }
        bool title = memcmp(head, version == 2 ? "TT2" : "TIT2", version == 2 ? 3 : 4) == 0;
        bool artist = memcmp(head, version == 2 ? "TP1" : "TPE1", version == 2 ? 3 : 4) == 0;
        if (title || artist) {
            uint8_t raw[RAW_MAX];
            size_t take = len < RAW_MAX ? len : RAW_MAX;
            if (get(file, at, raw, take)) {
                name(raw, take, title ? out->title : out->artist);
            }
        }
        at += len;
    }
    return after;
}

/* --- the first frame -------------------------------------------------------------- */

typedef struct {
    uint32_t hz;
    uint32_t kbps;
    uint32_t samples;
    uint32_t bytes;
    uint32_t side;                  /* the header and what follows it, before the frame's data */
} frame_t;

static bool frame(const uint8_t *head, frame_t *out)
{
    static const uint16_t rates[2][15] = {
        {0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320},
        {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160},
    };
    static const uint16_t hertz[3] = {44100, 48000, 32000};
    uint8_t version = head[1] >> 3 & 3;         /* 3: MPEG 1, 2: 2, 0: 2.5 */
    uint8_t rate = head[2] >> 4;
    uint8_t sampling = head[2] >> 2 & 3;
    if (head[0] != 0xFF || (head[1] & 0xE6) != 0xE2 || version == 1 || rate == 0 || rate == 15
        || sampling == 3) {
        return false;
    }
    bool first = version == 3;
    bool mono = head[3] >> 6 == 3;
    out->hz = (uint32_t)hertz[sampling] >> (first ? 0 : version == 2 ? 1 : 2);
    out->kbps = rates[first ? 0 : 1][rate];
    out->samples = first ? 1152 : 576;
    out->bytes = out->samples / 8 * out->kbps * 1000 / out->hz + (head[2] >> 1 & 1);
    out->side = 4 + (first ? (mono ? 17 : 32) : (mono ? 9 : 17));
    return true;
}

/* A header, with another of its kind where its frame ends or the file's
 * end there. */
static bool sure(const file_t *file, uint32_t at, const uint8_t *head, frame_t *out)
{
    uint8_t next[4];
    frame_t after;
    if (!frame(head, out)) {
        return false;
    }
    if (at + out->bytes >= file->size) {
        return at + out->bytes == file->size;
    }
    return get(file, at + out->bytes, next, 4) && frame(next, &after) && after.hz == out->hz;
}

bool nesp_mp3_info(nesp_mp3_read_t read, void *ctx, uint32_t size, nesp_mp3_info_t *out)
{
    const file_t file = {read, ctx, size};
    uint8_t window[WINDOW];
    frame_t found;
    memset(out, 0, sizeof(*out));
    uint32_t start = tag(&file, out);
    for (uint32_t from = start; from - start < SEARCH && from < size; from += WINDOW - 3) {
        size_t got = read(ctx, from, window, WINDOW);
        for (size_t index = 0; index + 4 <= got; index++) {
            uint32_t at = from + (uint32_t)index;
            if (window[index] != 0xFF || !sure(&file, at, window + index, &found)) {
                continue;
            }
            out->audio_at = at;
            /* An encoder's note of how many frames there are takes the
             * place of the first one's sound. */
            uint8_t note[12];
            uint32_t frames = 0;
            if (get(&file, at + found.side, note, sizeof(note))
                && (memcmp(note, "Xing", 4) == 0 || memcmp(note, "Info", 4) == 0)) {
                out->audio_at = at + found.bytes;
                frames = note[7] & 1 ? big(note + 8, 4) : 0;
            }
            out->ms = frames != 0
                      ? (uint32_t)((uint64_t)frames * found.samples * 1000 / found.hz)
                      : (uint32_t)((uint64_t)(size - out->audio_at) * 8 / found.kbps);
            return true;
        }
        if (got < WINDOW) {
            break;
        }
    }
    return false;
}
