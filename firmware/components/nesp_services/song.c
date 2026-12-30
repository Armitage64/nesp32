/* An MP3 file decoded as it plays, into levels for the console's DAC
 * (nesp_song.h).
 *
 * Decoding a frame takes milliseconds, which the link's task has not got,
 * so another does it (the hal's work_*): a piece of the file in, whatever
 * samples that completes out, for as long as there is room for them. That
 * task never touches the file: the link's, which reads every other track,
 * reads it a sector at a time, and a song wants only some 6 to 40 KB of it
 * a second.
 */
#include <string.h>

#include "nesp_song.h"

#define DECODE 128u             /* bytes of the file decoded at a step */
#define ROOM 8192u              /* samples a step may make: more than that many bytes at 8 kbps */
#define READY_MS 500u           /* decoded before a run begins */
#define FADE(song) ((song)->baud / NESP_TO_NES_BITS / 50u)  /* 20 ms, to the DAC's rest */

static const uint32_t rings[] = {256 * 1024, 128 * 1024, 64 * 1024};

static uint32_t load(const uint32_t *at)
{
    return __atomic_load_n(at, __ATOMIC_ACQUIRE);
}

static void store(uint32_t *at, uint32_t value)
{
    __atomic_store_n(at, value, __ATOMIC_RELEASE);
}

/* --- the other task's ------------------------------------------------------------ */

static void keep(void *ctx, const uint8_t *levels, size_t count)
{
    nesp_song_t *song = ctx;
    uint32_t at = song->made & (song->ring_size - 1);
    uint32_t first = song->ring_size - at;
    if (count == 0) {
        return;
    }
    if (first > count) {
        first = (uint32_t)count;
    }
    memcpy(song->ring + at, levels, first);
    memcpy(song->ring, levels + first, count - first);
    song->last = levels[count - 1];
    store(&song->made, song->made + (uint32_t)count);
}

static void frame(void *ctx, const int16_t *pcm, size_t count, int channels, int hz)
{
    nesp_song_t *song = ctx;
    nesp_levels_put(&song->levels, pcm, count, channels, hz);
}

/* The sound is over: down to the DAC's rest, or it would end in a click. */
static void fade(nesp_song_t *song)
{
    uint8_t from = song->last;
    uint32_t steps = FADE(song);
    if (song->made == 0) {
        return;
    }
    for (uint32_t step = 1; step <= steps; step++) {
        uint8_t level = (uint8_t)(from * (steps - step) / steps);
        keep(song, &level, 1);
    }
}

/* True if there is more to do now. */
static bool step(void *ctx)
{
    nesp_song_t *song = ctx;
    uint32_t want = load(&song->want);
    if (song->have != want) {
        if (want == 0) {
            return false;
        }
        nesp_mp3_init(&song->mp3);
        nesp_levels_init(&song->levels, song->baud, keep, song);
        song->in_put = song->in_got = song->in_over = 0;
        song->made = song->taken = song->over = 0;
        store(&song->have, want);
        return true;
    }
    if (song->over) {
        return false;
    }
    uint32_t taken = load(&song->taken);
    uint32_t from = taken > NESP_SONG_KEEP ? taken - NESP_SONG_KEEP : 0;
    if (song->made - from + ROOM > song->ring_size) {
        return false;
    }
    /* That it is all of the file is read before how much that is. */
    bool all = load(&song->in_over) != 0;
    uint32_t held = load(&song->in_put) - song->in_got;
    if (held != 0) {
        uint32_t at = song->in_got % NESP_SONG_IN;
        uint32_t take = held < DECODE ? held : DECODE;
        if (take > NESP_SONG_IN - at) {
            take = NESP_SONG_IN - at;
        }
        nesp_mp3_feed(&song->mp3, song->in + at, take, frame, song);
        store(&song->in_got, song->in_got + take);
        return true;
    }
    if (!all) {
        return false;
    }
    if (nesp_mp3_drain(&song->mp3, frame, song)) {
        return true;
    }
    nesp_levels_flush(&song->levels);
    fade(song);
    store(&song->over, 1);
    return false;
}

/* --- the link's task's ------------------------------------------------------------- */

nesp_song_t *nesp_song_new(const nesp_hal_t *hal)
{
    if (hal->work_begin == NULL) {
        return NULL;
    }
    nesp_song_t *song = hal->alloc(hal->ctx, sizeof(*song));
    if (song == NULL) {
        return NULL;
    }
    memset(song, 0, sizeof(*song));
    song->hal = hal;
    for (size_t index = 0; index < sizeof(rings) / sizeof(rings[0]) && song->ring == NULL;
         index++) {
        song->ring = hal->alloc(hal->ctx, rings[index]);
        song->ring_size = rings[index];
    }
    song->started = song->ring != NULL && hal->work_begin(hal->ctx, step, song);
    if (!song->started) {
        nesp_song_free(song);
        return NULL;
    }
    return song;
}

void nesp_song_free(nesp_song_t *song)
{
    if (song == NULL) {
        return;
    }
    const nesp_hal_t *hal = song->hal;
    if (song->started) {
        hal->work_end(hal->ctx);    /* once this returns, nothing but this task has it */
    }
    if (song->ring != NULL) {
        hal->release(hal->ctx, song->ring);
    }
    hal->release(hal->ctx, song);
}

void nesp_song_begin(nesp_song_t *song, uint16_t track, uint32_t at, uint32_t baud)
{
    song->track = track;
    song->file_at = at;
    song->baud = baud;
    song->dry = 0;
    uint32_t want = song->want + 1;
    store(&song->want, want != 0 ? want : 1);
    song->hal->work_wake(song->hal->ctx);
}

static bool begun(const nesp_song_t *song)
{
    return load(&song->have) == song->want;
}

static bool room(const nesp_song_t *song)
{
    return song->in_put - load(&song->in_got) <= NESP_SONG_IN - NESP_SONG_PIECE;
}

bool nesp_song_feed(nesp_song_t *song)
{
    if (!begun(song) || song->in_over || !room(song)) {
        return false;
    }
    /* A piece never goes past the end of `in`: each is as long as the
     * last, and only the file's last is shorter. */
    size_t got = song->hal->track_read(song->hal->ctx, song->track, song->file_at,
                                       song->in + song->in_put % NESP_SONG_IN, NESP_SONG_PIECE);
    song->file_at += (uint32_t)got;
    store(&song->in_put, song->in_put + (uint32_t)got);
    if (got < NESP_SONG_PIECE) {
        store(&song->in_over, 1);
    }
    song->hal->work_wake(song->hal->ctx);
    return !song->in_over && room(song);
}

uint32_t nesp_song_end(const nesp_song_t *song)
{
    return begun(song) && load(&song->over) ? song->made : UINT32_MAX;
}

bool nesp_song_ready(const nesp_song_t *song, uint32_t at)
{
    if (!begun(song)) {
        return false;
    }
    return load(&song->over) != 0
           || load(&song->made) - at >= song->baud / NESP_TO_NES_BITS * READY_MS / 1000u;
}

size_t nesp_song_read(nesp_song_t *song, uint32_t at, uint8_t *out, size_t max)
{
    if (!begun(song)) {
        return 0;
    }
    uint32_t count = load(&song->made) - at;
    if (count > max) {
        count = (uint32_t)max;
    }
    for (uint32_t index = 0; index < count; index++) {
        out[index] = song->ring[(at + index) & (song->ring_size - 1)];
    }
    store(&song->taken, at + count);
    song->hal->work_wake(song->hal->ctx);
    return count;
}
