/* ZIP: a zip file held whole in memory, its entries found and unpacked
 * (zophar.c's, for an NSF and its playlist).
 *
 * An entry is stored as it is, or deflated (RFC 1951). The inflater here is
 * one of its own rather than the ESP32's (its ROM has miniz's), so that the
 * firmware and the tests on a computer run the same code, and the tests
 * hold it to Python's zlib (tests/test_zip.py). It is the plainest there
 * is, after Mark Adler's puff: each code read a bit at a time against the
 * counts of its lengths. A zip's NSF is tens of kilobytes, so speed is not
 * what matters; that it never reads or writes past what it was given is.
 *
 * The entries are found from the central directory at the zip's end, and
 * each one's data from its local header. Zip64, and the methods other
 * than storing and deflating, are not read.
 */
#include <string.h>

#include "nesp_services.h"

/* --- deflate ------------------------------------------------------------------- */

#define MAX_BITS 15
#define LITERALS 288
#define DISTANCES 30

typedef struct {
    const uint8_t *in;
    size_t in_len;
    size_t in_at;
    uint32_t bits;
    unsigned count;                 /* of bits held */
    uint8_t *out;
    size_t out_max;
    size_t out_at;
} inflate_t;

typedef struct {
    uint16_t counts[MAX_BITS + 1];  /* codes of each length */
    uint16_t symbols[LITERALS];     /* in the order of their codes */
} huffman_t;

/* Some bits of the input, the first in the lowest. -1 past its end. */
static int32_t bits(inflate_t *s, unsigned need)
{
    while (s->count < need) {
        if (s->in_at == s->in_len) {
            return -1;
        }
        s->bits |= (uint32_t)s->in[s->in_at++] << s->count;
        s->count += 8;
    }
    uint32_t value = s->bits & ((1u << need) - 1);
    s->bits >>= need;
    s->count -= need;
    return (int32_t)value;
}

/* A symbol of a code: its bits taken one at a time, the first the code's
 * highest. -1 past the input's end, or a code that is none. */
static int32_t decode(inflate_t *s, const huffman_t *h)
{
    int32_t code = 0;
    int32_t first = 0;
    int32_t index = 0;
    for (unsigned len = 1; len <= MAX_BITS; len++) {
        int32_t bit = bits(s, 1);
        if (bit < 0) {
            return -1;
        }
        code |= bit;
        int32_t count = h->counts[len];
        if (code - count < first) {
            return h->symbols[index + (code - first)];
        }
        index += count;
        first += count;
        first <<= 1;
        code <<= 1;
    }
    return -1;
}

/* A code from the length of each symbol's. False: lengths that make no
 * code (too many of a length). A code with fewer than it could have is
 * taken, as zlib takes one, and a symbol it lacks is an error when read. */
static bool build(huffman_t *h, const uint8_t *lengths, size_t n)
{
    uint16_t offsets[MAX_BITS + 1];
    memset(h->counts, 0, sizeof(h->counts));
    for (size_t symbol = 0; symbol < n; symbol++) {
        h->counts[lengths[symbol]]++;
    }
    int32_t left = 1;
    for (unsigned len = 1; len <= MAX_BITS; len++) {
        left <<= 1;
        left -= h->counts[len];
        if (left < 0) {
            return false;
        }
    }
    offsets[1] = 0;
    for (unsigned len = 1; len < MAX_BITS; len++) {
        offsets[len + 1] = (uint16_t)(offsets[len] + h->counts[len]);
    }
    for (size_t symbol = 0; symbol < n; symbol++) {
        if (lengths[symbol] != 0) {
            h->symbols[offsets[lengths[symbol]]++] = (uint16_t)symbol;
        }
    }
    return true;
}

static const uint16_t length_base[29] = {
    3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
    35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
static const uint8_t length_extra[29] = {
    0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
static const uint16_t distance_base[30] = {
    1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
    257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
static const uint8_t distance_extra[30] = {
    0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
    7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

/* A block's symbols, by its two codes, up to its end. */
static bool codes(inflate_t *s, const huffman_t *literals, const huffman_t *distances)
{
    for (;;) {
        int32_t symbol = decode(s, literals);
        if (symbol < 0) {
            return false;
        }
        if (symbol < 256) {
            if (s->out_at == s->out_max) {
                return false;
            }
            s->out[s->out_at++] = (uint8_t)symbol;
            continue;
        }
        if (symbol == 256) {
            return true;
        }
        symbol -= 257;
        if (symbol >= 29) {
            return false;
        }
        int32_t extra = bits(s, length_extra[symbol]);
        if (extra < 0) {
            return false;
        }
        size_t length = length_base[symbol] + (size_t)extra;
        int32_t code = decode(s, distances);
        if (code < 0 || code >= 30) {
            return false;
        }
        extra = bits(s, distance_extra[code]);
        if (extra < 0) {
            return false;
        }
        size_t distance = distance_base[code] + (size_t)extra;
        if (distance > s->out_at || length > s->out_max - s->out_at) {
            return false;
        }
        for (; length != 0; length--, s->out_at++) {
            s->out[s->out_at] = s->out[s->out_at - distance];
        }
    }
}

static bool stored(inflate_t *s)
{
    s->bits = 0;                    /* to a byte's start */
    s->count = 0;
    if (s->in_len - s->in_at < 4) {
        return false;
    }
    const uint8_t *at = s->in + s->in_at;
    size_t length = (size_t)(at[0] | at[1] << 8);
    if ((at[2] | at[3] << 8) != (~length & 0xFFFF)) {
        return false;
    }
    s->in_at += 4;
    if (length > s->in_len - s->in_at || length > s->out_max - s->out_at) {
        return false;
    }
    memcpy(s->out + s->out_at, s->in + s->in_at, length);
    s->in_at += length;
    s->out_at += length;
    return true;
}

static bool fixed(inflate_t *s)
{
    static huffman_t literals;
    static huffman_t distances;
    static bool built;
    if (!built) {
        uint8_t lengths[LITERALS];
        size_t symbol = 0;
        for (; symbol < 144; symbol++) {
            lengths[symbol] = 8;
        }
        for (; symbol < 256; symbol++) {
            lengths[symbol] = 9;
        }
        for (; symbol < 280; symbol++) {
            lengths[symbol] = 7;
        }
        for (; symbol < LITERALS; symbol++) {
            lengths[symbol] = 8;
        }
        build(&literals, lengths, LITERALS);
        memset(lengths, 5, DISTANCES);
        build(&distances, lengths, DISTANCES);
        built = true;
    }
    return codes(s, &literals, &distances);
}

static bool dynamic(inflate_t *s)
{
    static const uint8_t order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2,
                                      14, 1, 15};
    uint8_t lengths[LITERALS + DISTANCES];
    huffman_t literals;
    huffman_t distances;
    int32_t nlen = bits(s, 5);
    int32_t ndist = bits(s, 5);
    int32_t ncode = bits(s, 4);
    if (nlen < 0 || ndist < 0 || ncode < 0) {
        return false;
    }
    nlen += 257;
    ndist += 1;
    ncode += 4;
    if (nlen > 286 || ndist > 30) {
        return false;
    }
    memset(lengths, 0, 19);
    for (int32_t index = 0; index < ncode; index++) {
        int32_t length = bits(s, 3);
        if (length < 0) {
            return false;
        }
        lengths[order[index]] = (uint8_t)length;
    }
    if (!build(&literals, lengths, 19)) {
        return false;
    }
    int32_t index = 0;
    while (index < nlen + ndist) {
        int32_t symbol = decode(s, &literals);
        if (symbol < 0) {
            return false;
        }
        if (symbol < 16) {
            lengths[index++] = (uint8_t)symbol;
            continue;
        }
        uint8_t length = 0;
        int32_t repeat;
        if (symbol == 16) {
            if (index == 0) {
                return false;
            }
            length = lengths[index - 1];
            repeat = bits(s, 2);
            repeat = repeat < 0 ? -1 : 3 + repeat;
        } else if (symbol == 17) {
            repeat = bits(s, 3);
            repeat = repeat < 0 ? -1 : 3 + repeat;
        } else {
            repeat = bits(s, 7);
            repeat = repeat < 0 ? -1 : 11 + repeat;
        }
        if (repeat < 0 || index + repeat > nlen + ndist) {
            return false;
        }
        for (; repeat != 0; repeat--) {
            lengths[index++] = length;
        }
    }
    if (lengths[256] == 0) {
        return false;                   /* no end to the block */
    }
    return build(&literals, lengths, (size_t)nlen)
           && build(&distances, lengths + nlen, (size_t)ndist)
           && codes(s, &literals, &distances);
}

bool nesp_inflate(const uint8_t *in, size_t in_len, uint8_t *out, size_t out_max,
                  size_t *out_len)
{
    inflate_t s;
    memset(&s, 0, sizeof(s));
    s.in = in;
    s.in_len = in_len;
    s.out = out;
    s.out_max = out_max;
    int32_t last;
    do {
        last = bits(&s, 1);
        int32_t type = bits(&s, 2);
        bool ok;
        if (last < 0 || type < 0) {
            return false;
        }
        switch (type) {
        case 0: ok = stored(&s); break;
        case 1: ok = fixed(&s); break;
        case 2: ok = dynamic(&s); break;
        default: ok = false; break;
        }
        if (!ok) {
            return false;
        }
    } while (!last);
    *out_len = s.out_at;
    return true;
}

/* --- the zip ------------------------------------------------------------------- */

#define END_SIGNATURE 0x06054B50u
#define CENTRAL_SIGNATURE 0x02014B50u
#define LOCAL_SIGNATURE 0x04034B50u
#define END_SIZE 22
#define CENTRAL_SIZE 46
#define LOCAL_SIZE 30

static uint16_t le16(const uint8_t *at)
{
    return (uint16_t)(at[0] | at[1] << 8);
}

static uint32_t le32(const uint8_t *at)
{
    return (uint32_t)at[0] | (uint32_t)at[1] << 8 | (uint32_t)at[2] << 16 | (uint32_t)at[3] << 24;
}

size_t nesp_zip_entries(const uint8_t *zip, size_t len, nesp_zip_entry_t *entries, size_t max)
{
    if (len < END_SIZE) {
        return 0;
    }
    /* The end's record: the last of its signature, which a comment of up
     * to 64 KB may follow. */
    size_t end = len - END_SIZE + 1;
    size_t stop = len > END_SIZE + 0xFFFF ? len - END_SIZE - 0xFFFF : 0;
    do {
        end--;
        if (le32(zip + end) == END_SIGNATURE) {
            break;
        }
    } while (end > stop);
    if (le32(zip + end) != END_SIGNATURE) {
        return 0;
    }
    uint16_t total = le16(zip + end + 10);
    uint32_t size = le32(zip + end + 12);
    uint32_t offset = le32(zip + end + 16);
    if ((uint64_t)offset + size > end) {
        return 0;
    }
    size_t count = 0;
    size_t at = offset;
    for (uint16_t index = 0; index < total; index++) {
        if (at + CENTRAL_SIZE > (size_t)offset + size || le32(zip + at) != CENTRAL_SIGNATURE) {
            break;
        }
        const uint8_t *central = zip + at;
        uint16_t name_len = le16(central + 28);
        size_t next = at + CENTRAL_SIZE + name_len + le16(central + 30) + le16(central + 32);
        if (next > (size_t)offset + size) {
            break;
        }
        nesp_zip_entry_t entry;
        memset(&entry, 0, sizeof(entry));
        entry.name = (const char *)central + CENTRAL_SIZE;
        entry.name_len = name_len;
        entry.method = le16(central + 10);
        entry.packed_len = le32(central + 20);
        entry.len = le32(central + 24);
        uint32_t local = le32(central + 42);
        if ((uint64_t)local + LOCAL_SIZE <= len && le32(zip + local) == LOCAL_SIGNATURE) {
            size_t data = (size_t)local + LOCAL_SIZE + le16(zip + local + 26)
                          + le16(zip + local + 28);
            if (data <= len && entry.packed_len <= len - data) {
                entry.data = zip + data;
            }
        }
        if (count < max) {
            entries[count] = entry;
        }
        count++;
        at = next;
    }
    return count;
}

bool nesp_zip_unpack(const nesp_zip_entry_t *entry, uint8_t *out, size_t max)
{
    if (entry->data == NULL || entry->len > max) {
        return false;
    }
    if (entry->method == 0) {
        if (entry->packed_len != entry->len) {
            return false;
        }
        memcpy(out, entry->data, entry->len);
        return true;
    }
    size_t made;
    return entry->method == 8
           && nesp_inflate(entry->data, entry->packed_len, out, entry->len, &made)
           && made == entry->len;
}
