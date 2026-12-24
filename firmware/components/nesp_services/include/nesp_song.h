/* An MP3 file as sampled sound for the console: what the file says of
 * itself (mp3info.c), and the file decoded as it plays (song.c).
 */
#ifndef NESP_SONG_H
#define NESP_SONG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "nesp_mp3.h"
#include "nesp_services.h"

#ifdef __cplusplus
extern "C" {
#endif

/* --- what a file says of itself ------------------------------------------------- */

#define NESP_SONG_TEXT 96           /* a name, with its 0 */

typedef struct {
    char title[NESP_SONG_TEXT];     /* in ASCII; empty if the file does not say */
    char artist[NESP_SONG_TEXT];
    uint32_t audio_at;              /* where its first frame of sound is */
    uint32_t ms;                    /* how long it plays, or near enough */
} nesp_mp3_info_t;

/* Bytes of the file from an offset; how many came, as track_read has it. */
typedef size_t (*nesp_mp3_read_t)(void *ctx, uint32_t offset, uint8_t *out, size_t len);

/* The file's ID3v2 tag, and its first frame. False: there is no layer 3
 * where a file's sound begins. */
bool nesp_mp3_info(nesp_mp3_read_t read, void *ctx, uint32_t size, nesp_mp3_info_t *out);

/* --- a file decoded as it plays -------------------------------------------------- */

#define NESP_SONG_IN 8192u          /* of the file, read ahead: a power of two */
#define NESP_SONG_PIECE 512u        /* read at a time: a sector */
#define NESP_SONG_KEEP 16384u       /* samples kept behind the last read, for going back to:
                                       more than the UART and a console's leaving take */

/* Two tasks have it. The link's reads the file into `in` (feed) and takes
 * the samples (read); the other, the hal's work_*, decodes one into the
 * other (step). Each count below has one writer, and is only read by the
 * other task, so there is no lock: `want` says which file is wanted, and
 * until the other task has said `have` to it, having emptied everything,
 * the link's touches nothing else. Counts run on and wrap. */
typedef struct {
    const nesp_hal_t *hal;
    /* The link's task's. */
    uint32_t want;
    uint32_t baud;
    uint16_t track;
    uint32_t file_at;
    uint32_t in_put;                /* bytes read from the file */
    uint32_t in_over;               /* all of it has been */
    uint32_t taken;                 /* samples, up to the end of the last read */
    uint32_t dry;                   /* reads that found nothing, before the end */
    bool started;                   /* the hal's work is this */
    /* The other task's. */
    uint32_t have;
    uint32_t in_got;                /* bytes decoded */
    uint32_t made;                  /* samples */
    uint32_t over;                  /* that is all of them */
    uint8_t last;                   /* the last one's level */
    uint8_t *ring;
    uint32_t ring_size;             /* a power of two */
    nesp_levels_t levels;
    nesp_mp3_t mp3;
    uint8_t in[NESP_SONG_IN];
} nesp_song_t;

/* NULL: the nesp32 has no memory for one, or no task to do the work. */
nesp_song_t *nesp_song_new(const nesp_hal_t *hal);
void nesp_song_free(nesp_song_t *song);

/* Decode a track's file from an offset in it, for a console that takes
 * samples at this baud, in place of whatever was being decoded. */
void nesp_song_begin(nesp_song_t *song, uint16_t track, uint32_t at, uint32_t baud);
/* From the link's task's tick: a piece more of the file, if there is room.
 * True if there is room for another. */
bool nesp_song_feed(nesp_song_t *song);
/* Enough is decoded from this sample on for a run to begin. */
bool nesp_song_ready(const nesp_song_t *song, uint32_t at);
/* The number of samples in all, once that is known; before, UINT32_MAX. */
uint32_t nesp_song_end(const nesp_song_t *song);
/* Levels for the DAC from a sample on. Returns how many: none if there are
 * no more yet, or past the end. */
size_t nesp_song_read(nesp_song_t *song, uint32_t at, uint8_t *out, size_t max);

#ifdef __cplusplus
}
#endif

#endif
