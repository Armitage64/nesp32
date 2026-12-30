/* JUKE: the jukebox's music, as a stream the console asks for by position
 * (docs/PROTOCOL.md). nes-jukebox's service.
 *
 * The nesp32 holds the tracks, as files (the hal's tracks): .jbs, a stream
 * of register writes for the console's sound chip, and .pcm, sampled sound.
 * Their formats are nes-jukebox's (its docs/PROTOCOL.md, parts 1, 2 and 4).
 * The console holds about a second of the stream in a ring and plays a
 * frame of it at every vblank; this keeps the ring fed.
 *
 * The playlist is one stream: each track's names and length as control
 * records, then its bytes, round its loop as often as `loops` says, then
 * the next track's. Nothing here decodes it. It may be cut anywhere, since
 * the console plays only whole frames.
 *
 * STREAM is "I have this much of it, and room for that much more". The
 * console says where it has got to, and the reply is the bytes from there.
 * The nesp32 keeps what it sent until the console's position has moved past
 * it, so a reply that was lost is sent again by the next request, and a
 * request that was lost changes nothing. No reply is held for a repeat.
 *
 * An epoch is a stretch of the stream with no jump inside it. Whatever
 * should be heard at once (another track, stop, the music after a sound)
 * begins a new one: positions start again from 0, and the console, seeing
 * an epoch that is not its own, drops what it had buffered and starts
 * from the reply's bytes.
 *
 * A .pcm track is not part of the stream. Its place there is its names
 * and then a sound record, after which the stream gives nothing more. The
 * console plays what it has, comes to the record, and asks for the sound
 * (SOUND); the samples then go as a run of RAW's, and the music after them
 * begins a new epoch.
 *
 * A .pcm file's samples are at an NTSC console's rates: its period's
 * cycles a bit of the NTSC clock. On a PAL console the same period is
 * 7.6% slower, so the nesp32 resamples them to the PAL rate (resample.c),
 * and a sound plays as long, and as high, as on NTSC (docs/PAL.md). Its
 * length on the screen is the file's own, either way.
 *
 * An .mp3 file is a sound too, at the fastest rate, decoded as it plays
 * (song.c). Its places are samples of it, made for the console's own clock,
 * NTSC or PAL, so nothing of the above is done to them. The console is told
 * to wait (NESP_SOUND_WAIT) until enough is decoded for the run to begin.
 *
 * A console can leave a sound: button A of its controller, which is all of
 * it that it looks at then. It says so on a line that is the run's, where
 * nothing it sends can be read, so any NESP_JUKE_HEARD bytes heard in a
 * run mean that. The run is ended, the music is paused, and the sound is
 * due again, from as near as can be told to where the console stopped
 * listening; it asks for it when the music is played again.
 *
 * The console has a menu of the tracks, and asks for their names one at a
 * time (LIST): the game's, and the track's. The first asking of a track is
 * answered without them, and tick reads them for the next. CHOOSE plays a
 * track of the menu's from its beginning, and BUTTON's STOP is back to it.
 *
 * handle answers from `pending` and never reads a file. tick, which runs
 * after the reply has gone, reads ahead.
 *
 * A track may be being made as it plays, as a track of an NSF's is
 * (nsf.c): the hal's track_ready says how much of it there is yet, and
 * tick reads that and comes back soon for the rest. Its header is whole
 * from the start, so it is a file to everything else here.
 *
 * The menu is one of three lists: the files; the results of a search of
 * Zophar's Domain (zophar.c), a game a row; and an opened game's tracks,
 * which are its NSF's songs. SEARCH and OPEN are each both "do this" and
 * "how is it going", as WIKI's SEARCH is: sent again unchanged until they
 * have ended. Their results move the menu on to the next list, and BACK
 * moves it back; each move stops the music. LIST and CHOOSE are of the
 * list the menu is. A game's tracks are made as they play, by the hal on
 * another task (make_*), one at a time: the one playing. The others have
 * a header made here from the playlist, for their names. What is found
 * and opened is not kept: a hello lets it go.
 */
#include <stdio.h>
#include <string.h>

#include "nesp_services.h"
#include "nesp_song.h"

/* Where the stream comes from next. */
enum {
    OPEN,           /* a track's file, not yet looked at */
    INTRO,          /* its names and length */
    RECORD,         /* a sound's record */
    DATA,           /* its bytes */
    WAIT,           /* a sound is due: nothing more until it is over */
    FINISHED,       /* the playlist has ended */
};

/* A sound track. */
enum {
    S_NONE,
    S_DUE,          /* its record is in the stream; the console will ask */
    S_ARMED,        /* the console was told to expect it */
    S_PLAYING,      /* the line is its */
};

#define FILL 64                 /* bytes kept ready for the console */
#define CHUNK 48                /* read from a file at a time */
#define READS 4                 /* reads in one tick */
#define SHOW_MS 500

#define JBS_HEADER 24
#define JBS_LOOPS 0x01
#define PCM_HEADER 8
#define TITLE_FILE_MAX 255
#define FRAMES_PER_SECOND 60
#define MORE 0x80               /* in what the console holds of every sample but the last */
#define RAMPS_PER_SECOND 50     /* a sound that was paused rises from the DAC's rest in 20 ms */

/* The stream's records (nes-jukebox's docs/PROTOCOL.md, part 1). */
#define OP_CONTROL 0x80
#define CTRL_END 0x00
#define CTRL_TITLE 0x02
#define CTRL_GAME 0x03
#define CTRL_LENGTH 0x04
#define CTRL_SOUND 0x05

/* An MP3 file's rate, as an index into periods: the fastest, 23244 samples
 * a second. */
#define SONG_RATE (NESP_JUKE_SOUND_RATES - 1)
/* A sound's rates, in CPU cycles a bit; the console is told the index. */
static const uint8_t periods[NESP_JUKE_SOUND_RATES] = {21, 16, 14, 12, 10, 8, 7};

/* --- the tracks of the list the menu is ------------------------------------------ */

#define NONE 0xFFFF
/* DOING_TAKEN: a game opened has been taken from zophar.c, and is the
 * menu at the next OPEN. */
enum { DOING_NONE, DOING_SEARCH, DOING_OPEN, DOING_TAKEN };

/* A search of Zophar's and the game opened from it (juke.c's alone). */
struct nesp_juke_find {
    nesp_zophar_t zophar;
    bool ready;                     /* zophar's own memory was had */
    /* The last SEARCH and OPEN as the console sent them, and how each
     * stands. `doing` is which of the two zophar's state is of, or a
     * game taken and not yet shown. */
    bool searched;
    uint8_t search_id;
    uint8_t words_len;
    char words[NESP_JUKE_WORDS_MAX];
    uint8_t search_state;           /* NESP_FIND_* */
    char search_why[NESP_ZOPHAR_WHY];
    uint32_t searches;              /* counts those begun */
    bool open_asked;
    uint8_t open_id;
    uint16_t open_index;
    uint8_t open_state;
    char open_why[NESP_ZOPHAR_WHY];
    uint8_t doing;
    uint16_t results;               /* the results, once they are in */
    uint16_t results_index;         /* the menu's place in them */
    /* The game opened: its NSF, its tracks and its name, and which result
     * of which search it is. */
    uint8_t *nsf;
    size_t nsf_len;
    nesp_nsf_track_t *tracks;
    uint16_t track_count;
    char game[NESP_ZOPHAR_NAME];
    uint16_t game_result;
    uint32_t game_search;
    uint16_t making;                /* the track the hal is making, or NONE */
    /* The header of a track not being made, and which it is of (or NONE). */
    uint8_t head[JBS_HEADER + 1 + TITLE_FILE_MAX + 1];
    uint16_t head_len;
    uint16_t head_of;
};

static bool game_listed(const nesp_juke_t *juke)
{
    return juke->list == NESP_LIST_GAME && juke->find != NULL && juke->find->nsf != NULL;
}

/* "game - track": the game's name, and the track's own or its number, as
 * nes-jukebox's tools/nsf2jbs.py has it. */
static void game_title(const nesp_juke_t *juke, uint16_t index, char *out, size_t max)
{
    const struct nesp_juke_find *find = juke->find;
    const nesp_nsf_track_t *track = &find->tracks[index];
    char own[24];
    const char *name = track->title;
    if (name[0] == 0) {
        snprintf(own, sizeof(own), "Track %u", (unsigned)track->song + 1u);
        name = own;
    }
    snprintf(out, max, find->game[0] != 0 ? "%s - %s" : "%s%s", find->game, name);
}

static uint32_t length_frames(int64_t ms, int64_t otherwise)
{
    return nesp_nsf_frames_of(ms >= 0 ? ms : otherwise);
}

/* The track being made is this one, and its bytes can be read. */
static bool is_made(const nesp_juke_t *juke, uint16_t index)
{
    return juke->find->making == index
           && juke->hal->make_state(juke->hal->ctx) == NESP_MAKE_READY;
}

/* A game's track that is not being made: a header from its playlist, with
 * its title and its length and fade, and a stream of a byte, which is
 * never read. */
static bool game_head(nesp_juke_t *juke, uint16_t index)
{
    struct nesp_juke_find *find = juke->find;
    if (index >= find->track_count) {
        return false;
    }
    if (find->head_of != index) {
        char title[TITLE_FILE_MAX + 1];
        const nesp_nsf_track_t *track = &find->tracks[index];
        game_title(juke, index, title, sizeof(title));
        size_t len = strlen(title);
        uint32_t frames = length_frames(track->length_ms, NESP_NSF_LIMIT_MS)
                          + length_frames(track->fade_ms, NESP_NSF_FADE_MS);
        uint8_t *head = find->head;
        memset(head, 0, JBS_HEADER);
        memcpy(head, "JBS\x1a\x01", 5);
        for (int at = 0; at < 4; at++) {
            head[8 + at] = (uint8_t)(frames >> (8 * at));
            head[12 + at] = 0xFF;   /* no loop */
        }
        head[20] = 1;               /* the stream's length */
        head[JBS_HEADER] = (uint8_t)len;
        memcpy(head + JBS_HEADER + 1, title, len);
        head[JBS_HEADER + 1 + len] = OP_CONTROL;
        find->head_len = (uint16_t)(JBS_HEADER + 1 + len + 1);
        find->head_of = index;
    }
    return true;
}

static uint16_t track_count(const nesp_juke_t *juke)
{
    if (juke->list == NESP_LIST_FILES) {
        return juke->hal->tracks(juke->hal->ctx);
    }
    return game_listed(juke) ? juke->find->track_count : 0;
}

static uint32_t track_size(nesp_juke_t *juke, uint16_t index)
{
    const nesp_hal_t *hal = juke->hal;
    if (!game_listed(juke)) {
        return hal->track_size(hal->ctx, index);
    }
    if (is_made(juke, index)) {
        return hal->make_size(hal->ctx);
    }
    return game_head(juke, index) ? juke->find->head_len : 0;
}

static size_t track_read(nesp_juke_t *juke, uint16_t index, uint32_t offset, uint8_t *out,
                         size_t len)
{
    const nesp_hal_t *hal = juke->hal;
    if (!game_listed(juke)) {
        return hal->track_read(hal->ctx, index, offset, out, len);
    }
    if (is_made(juke, index)) {
        return hal->make_read(hal->ctx, offset, out, len);
    }
    if (!game_head(juke, index) || offset >= juke->find->head_len) {
        return 0;
    }
    if (len > juke->find->head_len - offset) {
        len = juke->find->head_len - offset;
    }
    memcpy(out, juke->find->head + offset, len);
    return len;
}

/* How many of a track's bytes from an offset are there now. */
static size_t track_ready(nesp_juke_t *juke, uint16_t index, uint32_t offset, size_t len)
{
    const nesp_hal_t *hal = juke->hal;
    if (!game_listed(juke)) {
        return hal->track_ready != NULL ? hal->track_ready(hal->ctx, index, offset, len) : len;
    }
    return is_made(juke, index) ? hal->make_ready(hal->ctx, offset, len) : 0;
}

/* The game's track about to be played is the one being made, or begins
 * to be: how that stands (NESP_MAKE_*). */
static uint8_t make_track(nesp_juke_t *juke)
{
    struct nesp_juke_find *find = juke->find;
    const nesp_hal_t *hal = juke->hal;
    if (find->making != juke->index) {
        char title[TITLE_FILE_MAX + 1];
        const nesp_nsf_track_t *track = &find->tracks[juke->index];
        game_title(juke, juke->index, title, sizeof(title));
        find->making = juke->index;
        if (!hal->make_begin(hal->ctx, find->nsf, find->nsf_len, track->song,
                             length_frames(track->length_ms, NESP_NSF_LIMIT_MS),
                             length_frames(track->fade_ms, NESP_NSF_FADE_MS), title)) {
            find->making = NONE;
            return NESP_MAKE_FAILED;
        }
    }
    return hal->make_state(hal->ctx);
}

typedef struct {
    bool sound;
    bool song;                  /* a sound that is an MP3 file */
    uint8_t rate;               /* a sound's, as an index into periods */
    uint32_t frames;            /* how long it plays */
    uint32_t data_at;           /* where its bytes are in the file */
    uint32_t data_end;
    uint32_t loop_at;           /* 0: it does not loop */
    uint8_t title_len;
    uint8_t title[TITLE_FILE_MAX];
} track_t;

static uint32_t get32(const uint8_t *data)
{
    return (uint32_t)data[0] | (uint32_t)data[1] << 8 | (uint32_t)data[2] << 16
           | (uint32_t)data[3] << 24;
}

/* A sound's rate at its period, in baud, as its file was made: an NTSC
 * console's. */
static uint32_t made_baud(uint8_t period)
{
    return (NESP_CPU_HZ + period / 2u) / period;
}

typedef struct {
    nesp_juke_t *juke;
    uint16_t index;
} file_t;

static size_t file_read(void *ctx, uint32_t offset, uint8_t *out, size_t len)
{
    const file_t *file = ctx;
    return track_read(file->juke, file->index, offset, out, len);
}

/* An MP3 file, as a sound at the best rate there is: its title from its
 * tag, "artist - title", or from its name. */
static bool look_song(nesp_juke_t *juke, uint16_t index, uint32_t size, track_t *track)
{
    file_t file = {juke, index};
    nesp_mp3_info_t info;
    char title[2 * NESP_SONG_TEXT + 3];
    if (juke->hal->work_begin == NULL || !nesp_mp3_info(file_read, &file, size, &info)) {
        return false;
    }
    if (info.title[0] == 0) {
        if (juke->hal->track_name == NULL
            || !juke->hal->track_name(juke->hal->ctx, index, title, sizeof(title))) {
            snprintf(title, sizeof(title), "MP3 %u", (unsigned)index + 1u);
        }
        char *ending = strrchr(title, '.');
        if (ending != NULL) {
            *ending = 0;
        }
    } else {
        snprintf(title, sizeof(title), "%s%s%s", info.artist, info.artist[0] != 0 ? " - " : "",
                 info.title);
    }
    track->title_len = (uint8_t)strlen(title);
    memcpy(track->title, title, track->title_len);
    track->sound = track->song = true;
    track->rate = SONG_RATE;
    track->data_at = info.audio_at;
    track->data_end = size;
    track->frames = (uint32_t)((uint64_t)info.ms * FRAMES_PER_SECOND / 1000u);
    return true;
}

/* A track's header and title. False if the file is not one, or is cut
 * short. */
static bool look(nesp_juke_t *juke, uint16_t index, track_t *track)
{
    uint8_t head[JBS_HEADER + 1 + TITLE_FILE_MAX];
    size_t got = track_read(juke, index, 0, head, sizeof(head));
    uint32_t size = track_size(juke, index);
    memset(track, 0, sizeof(*track));

    if (got > JBS_HEADER && memcmp(head, "JBS\x1a", 4) == 0 && head[4] == 1) {
        uint32_t frames = get32(head + 8);
        uint32_t loop_frame = get32(head + 12);
        uint32_t loop_offset = get32(head + 16);
        uint32_t length = get32(head + 20);
        track->title_len = head[JBS_HEADER];
        track->data_at = (uint32_t)JBS_HEADER + 1 + track->title_len;
        if (got < track->data_at || length == 0 || length > size
            || track->data_at > size - length) {
            return false;
        }
        memcpy(track->title, head + JBS_HEADER + 1, track->title_len);
        track->data_end = track->data_at + length;
        if ((head[5] & JBS_LOOPS) && loop_offset < length && loop_frame <= frames
            && juke->loops > 1) {
            track->loop_at = track->data_at + loop_offset;
            frames += (uint32_t)(juke->loops - 1) * (frames - loop_frame);
        }
        track->frames = frames;
        return true;
    }
    if (got >= PCM_HEADER && memcmp(head, "NPCM", 4) == 0 && head[4] == 1) {
        uint8_t rate = 0;
        while (rate < NESP_JUKE_SOUND_RATES && periods[rate] != head[5]) {
            rate++;
        }
        track->title_len = head[6];
        track->data_at = (uint32_t)PCM_HEADER + track->title_len;
        if (rate == NESP_JUKE_SOUND_RATES || got < track->data_at || size < track->data_at) {
            return false;
        }
        memcpy(track->title, head + PCM_HEADER, track->title_len);
        track->sound = true;
        track->rate = rate;
        track->data_end = size;
        /* A byte is a sample, and the nesp32 sends it as 11 bits, at the
         * rate it was made for: on a PAL console it is resampled, and
         * plays as long. */
        uint32_t baud = made_baud(head[5]);
        track->frames = (uint32_t)((uint64_t)(size - track->data_at) * FRAMES_PER_SECOND
                                   * NESP_TO_NES_BITS / baud);
        return true;
    }
    return juke->list == NESP_LIST_FILES && look_song(juke, index, size, track);
}

/* A name as the console's screen has it: cut to a line of it, trimmed,
 * and in printable ASCII, which its font is. Returns its length. */
static uint8_t screen_name(uint8_t *out, const uint8_t *text, size_t len)
{
    if (len > NESP_JUKE_TITLE_MAX) {
        len = NESP_JUKE_TITLE_MAX;
    }
    while (len != 0 && text[0] == ' ') {
        text++;
        len--;
    }
    while (len != 0 && text[len - 1] == ' ') {
        len--;
    }
    for (size_t index = 0; index < len; index++) {
        out[index] = text[index] >= 0x20 && text[index] < 0x7F ? text[index] : (uint8_t)'?';
    }
    return (uint8_t)len;
}

/* A control record with a name in it. */
static uint8_t put_name(uint8_t *out, uint8_t code, const uint8_t *text, size_t len)
{
    out[0] = OP_CONTROL;
    out[1] = code;
    out[2] = screen_name(out + 3, text, len);
    return (uint8_t)(3 + out[2]);
}

/* A title is "game - track"; one with no " - " is a track's name with no
 * game. Where the game's name ends, or len if there is none. */
static size_t game_ends(const uint8_t *title, size_t len)
{
    for (size_t index = 0; index + 3 <= len; index++) {
        if (memcmp(title + index, " - ", 3) == 0) {
            return index;
        }
    }
    return len;
}

/* What goes ahead of a track: the game's name, the track's, and how long
 * it will play, as nes-jukebox's tools/jbs.py builds them. */
static void make_intro(nesp_juke_t *juke, const track_t *track)
{
    const uint8_t *title = track->title;
    size_t len = track->title_len;
    size_t cut = game_ends(title, len);
    uint8_t *out = juke->intro;
    if (cut == len) {
        out += put_name(out, CTRL_GAME, title, 0);
        out += put_name(out, CTRL_TITLE, title, len);
    } else {
        out += put_name(out, CTRL_GAME, title, cut);
        out += put_name(out, CTRL_TITLE, title + cut + 3, len - cut - 3);
    }
    uint32_t seconds = track->frames / FRAMES_PER_SECOND;
    if (seconds > 99 * 60 + 59) {
        seconds = 99 * 60 + 59;
    }
    uint32_t minutes = seconds / 60;
    seconds %= 60;
    *out++ = OP_CONTROL;
    *out++ = CTRL_LENGTH;
    uint8_t *text = out;
    if (minutes >= 10) {
        *out++ = (uint8_t)('0' + minutes / 10);
    }
    *out++ = (uint8_t)('0' + minutes % 10);
    *out++ = ':';
    *out++ = (uint8_t)('0' + seconds / 10);
    *out++ = (uint8_t)('0' + seconds % 10);
    if (out - text < 5) {
        *out++ = ' ';
    }
    juke->intro_len = (uint8_t)(out - juke->intro);
    juke->intro_at = 0;
}

static void name_track(nesp_juke_t *juke, const track_t *track)
{
    size_t len = track->title_len;
    if (len > sizeof(juke->name) - 1) {
        len = sizeof(juke->name) - 1;
    }
    memcpy(juke->name, track->title, len);
    juke->name[len] = 0;
    juke->named = juke->index;
    juke->show = true;
}

/* Begin a new epoch: the console holds nothing of what comes next. */
static void new_epoch(nesp_juke_t *juke)
{
    juke->epoch++;
    juke->base = 0;
    juke->offered = 0;
    juke->pending_len = 0;
}

/* The stream starts again from the current track's beginning. */
static void rewind_track(nesp_juke_t *juke)
{
    juke->phase = OPEN;
    juke->song_on = false;
    juke->sound = S_NONE;
    juke->sound_press = 0;
    juke->failed = 0;
}

static void start(nesp_juke_t *juke)
{
    juke->state = NESP_PLAYER_PLAYING;
    rewind_track(juke);
    new_epoch(juke);
    juke->show = true;
}

static void stop(nesp_juke_t *juke)
{
    juke->state = NESP_PLAYER_STOPPED;
    rewind_track(juke);
    new_epoch(juke);
    juke->show = true;
}

/* The track has given all it has: on to the next, or the end. */
static void advance(nesp_juke_t *juke)
{
    if (juke->index + 1 < juke->count || juke->repeat) {
        juke->index = (uint16_t)((juke->index + 1) % juke->count);
        juke->phase = OPEN;
    } else {
        juke->pending[juke->pending_len++] = OP_CONTROL;
        juke->pending[juke->pending_len++] = CTRL_END;
        juke->phase = FINISHED;
    }
}

/* A press or a choice is to be done. False if there is nothing to do it
 * to. A sound the console was told to expect is due again: it asks when
 * the music it is in plays. */
static bool pressing(nesp_juke_t *juke)
{
    if (juke->count == 0 || juke->state == NESP_PLAYER_NO_TRACKS) {
        return false;
    }
    juke->sound_press = 0;
    if (juke->sound == S_ARMED) {
        nesp_raw_drop(juke->raw);
        juke->sound = S_DUE;
    }
    return true;
}

/* Do what a button asks (NESP_PRESS_*), the console's or the nesp32's own.
 * Stop is the console's menu, with the track it was at. Next and previous
 * change the track and play it, also from stopped or paused. Play pauses
 * and resumes; from stopped, or after the playlist's end, it plays the
 * current track from its beginning. */
static void press(nesp_juke_t *juke, uint8_t buttons)
{
    if (!pressing(juke)) {
        return;
    }
    if (buttons & NESP_PRESS_STOP) {
        stop(juke);
    } else if (buttons & (NESP_PRESS_NEXT | NESP_PRESS_PREVIOUS)) {
        uint16_t step = buttons & NESP_PRESS_NEXT ? 1 : (uint16_t)(juke->count - 1);
        juke->index = (uint16_t)((juke->index + step) % juke->count);
        start(juke);
    } else if (buttons & NESP_PRESS_PLAY) {
        if (juke->state == NESP_PLAYER_STOPPED || juke->phase == FINISHED) {
            start(juke);
        } else {
            juke->state = juke->state == NESP_PLAYER_PAUSED ? NESP_PLAYER_PLAYING
                                                             : NESP_PLAYER_PAUSED;
            juke->show = true;
        }
    }
}

/* --- a sound, as a run of RAW's ------------------------------------------------ */

/* A sound's samples on their way from an NTSC rate to the PAL one: from
 * the hal's memory, the first time a PAL console plays a sound. */
#define PAL_IN 128              /* bytes of the file read at a time */
#define PAL_READY 512           /* samples made before a run: 24 ms at the fastest rate */
struct nesp_juke_pal {
    nesp_resample_t resample;
    uint8_t level[NESP_DAC_STEPS];
    float loudest;              /* what the DAC puts out at its top level */
    uint8_t in[PAL_IN];         /* read from the file, and not yet resampled */
    uint8_t in_at;
    uint8_t in_len;
    uint32_t tail;              /* samples of silence fed after the file's last */
    uint8_t period;             /* the rate the filter was worked out for; 0: none */
    /* The run's first samples, made in tick once the console has been told
     * to expect it (S_ARMED): the run then begins with no read of the file
     * and no work, which a console at the fastest rates cannot wait for. */
    bool primed;
    uint32_t primed_from;       /* the file's place they were made from, */
    uint32_t primed_to;         /* and the place after what they took */
    uint16_t ready_at;
    uint16_t ready_len;
    uint8_t ready[PAL_READY];
};

static uint8_t mirror(uint8_t byte)
{
    uint8_t out = 0;
    for (int bit = 0; bit < 8; bit++) {
        out = (uint8_t)(out << 1 | (byte >> bit & 1));
    }
    return out;
}

/* A sample on the wire and its level for the DAC, each way. The console's
 * receiver ends up with a byte's bits reversed and inverted, and with the
 * $40 its port's unused bits read left in from its last two reads (the
 * jukebox's tools/pcm.py). Every sample's has MORE: the one without it
 * ends the sound. */
static uint8_t sample_level(uint8_t byte)
{
    return (uint8_t)((mirror(byte) ^ 0x3F) & 0x7F);
}

static uint8_t sample_byte(uint8_t level)
{
    return mirror((uint8_t)((level | MORE) ^ 0x3F));
}

/* A sample on the wire, less loud. */
static uint8_t quieter(uint8_t byte, uint32_t part, uint32_t whole)
{
    return sample_byte((uint8_t)((uint32_t)sample_level(byte) * part / whole));
}

static bool resampled(const nesp_juke_t *juke)
{
    return !juke->song_on && juke->pal != NULL && juke->link->region == NESP_REGION_PAL;
}

/* A PAL console's resampler for the sound of the track being sent: made,
 * and its filter worked out, which takes milliseconds. So this is done in
 * tick, from when the track is opened, long before the run: a run at the
 * fastest rates begins with a lead the console's receiver settles on, and
 * a pause after it, while this was done, lost the console its place.
 * False: no memory for one, and the sound goes as it is, slow and low. */
static bool resample_ready(nesp_juke_t *juke)
{
    if (juke->pal == NULL) {
        juke->pal = juke->hal->alloc(juke->hal->ctx, sizeof(*juke->pal));
        if (juke->pal == NULL) {
            return false;
        }
        nesp_dac_levels(juke->pal->level);
        juke->pal->loudest = nesp_dac_out(NESP_DAC_LEVELS - 1);
        juke->pal->period = 0;
    }
    if (juke->pal->period != juke->sound_period) {
        uint32_t from = made_baud(juke->sound_period);
        uint32_t to = nesp_link_baud(juke->link, juke->sound_period);
        nesp_resample_init(&juke->pal->resample, (float)to / (float)from,
                           (uint32_t)((uint64_t)from * NESP_RESAMPLE_ONE / to));
        juke->pal->period = juke->sound_period;
    }
    return true;
}

static void resample_restart(struct nesp_juke_pal *pal)
{
    nesp_resample_restart(&pal->resample);
    pal->in_at = pal->in_len = 0;
    pal->tail = 0;
    pal->ready_at = pal->ready_len = 0;
}

/* Samples at the PAL rate from the file's place *at, which moves on with
 * what is read: up to max, and fewer rather than read the file again once
 * there are some. None only at the sound's end, after the file's last and
 * the filter's own reach of silence, which lets out what it still holds. */
static size_t resample_read(nesp_juke_t *juke, uint32_t *at, uint8_t *out, size_t max)
{
    struct nesp_juke_pal *pal = juke->pal;
    size_t made = 0;
    while (made < max) {
        float value;
        if (nesp_resample_take(&pal->resample, &value)) {
            float place = value / pal->loudest * (float)(NESP_DAC_STEPS - 1) + 0.5f;
            if (place < 0.0f) {
                place = 0.0f;
            } else if (place > (float)(NESP_DAC_STEPS - 1)) {
                place = (float)(NESP_DAC_STEPS - 1);
            }
            out[made++] = sample_byte(pal->level[(int)place]);
            continue;
        }
        if (pal->in_at == pal->in_len) {
            if (made != 0) {
                break;                  /* what there is, now */
            }
            size_t got = 0;
            if (*at < juke->sound_end) {
                size_t want = juke->sound_end - *at;
                got = track_read(juke, juke->index, *at, pal->in, want < PAL_IN ? want : PAL_IN);
            }
            if (got == 0) {
                if (pal->tail == 2 * pal->resample.reach) {
                    break;
                }
                pal->tail++;
                nesp_resample_put(&pal->resample, 0.0f);
                continue;
            }
            *at += (uint32_t)got;
            pal->in_at = 0;
            pal->in_len = (uint8_t)got;
        }
        nesp_resample_put(&pal->resample, nesp_dac_out(sample_level(pal->in[pal->in_at++])));
    }
    return made;
}

/* The run's first samples, from the file's place now, made ahead of it. */
static void resample_prime(nesp_juke_t *juke)
{
    struct nesp_juke_pal *pal = juke->pal;
    uint32_t at = juke->sound_at;
    resample_restart(pal);
    size_t made = 0;
    while (made < PAL_READY) {
        size_t got = resample_read(juke, &at, pal->ready + made, PAL_READY - made);
        if (got == 0) {
            break;
        }
        made += got;
    }
    pal->ready_len = (uint16_t)made;
    pal->primed = true;
    pal->primed_from = juke->sound_at;
    pal->primed_to = at;
}

/* A PAL console is about to be sent a sound from where it is: from what
 * was made ahead of the run if it is from here, or started afresh. */
static void resample_from_here(nesp_juke_t *juke)
{
    if (juke->song_on || juke->link->region != NESP_REGION_PAL || !resample_ready(juke)) {
        return;
    }
    struct nesp_juke_pal *pal = juke->pal;
    if (pal->primed && pal->primed_from == juke->sound_at) {
        juke->sound_at = pal->primed_to;
    } else {
        resample_restart(pal);
    }
    pal->primed = false;
}

/* Samples for the run: what was made ahead of it first. */
static size_t resample_send(nesp_juke_t *juke, uint8_t *out, size_t max)
{
    struct nesp_juke_pal *pal = juke->pal;
    if (pal->ready_at < pal->ready_len) {
        size_t left = (size_t)(pal->ready_len - pal->ready_at);
        size_t count = left < max ? left : max;
        memcpy(out, pal->ready + pal->ready_at, count);
        pal->ready_at = (uint16_t)(pal->ready_at + count);
        return count;
    }
    return resample_read(juke, &juke->sound_at, out, max);
}

/* The bytes of $FF a sound at this rate begins with: the console's routine
 * at the fastest rates tracks each byte's start bit from the one before,
 * and settles on them first. */
static uint8_t sound_lead(uint8_t period)
{
    return period <= NESP_SOUND_TRACKED ? NESP_SOUND_LEAD : 0;
}

/* Samples a second at the sound's rate: the nesp32 sends a byte as 11 bits. */
static uint32_t sound_hz(const nesp_juke_t *juke)
{
    return nesp_link_baud(juke->link, juke->sound_period) / NESP_TO_NES_BITS;
}

/* Samples of the file in so many sent: as many, unless they are being
 * resampled. */
static uint32_t file_samples(const nesp_juke_t *juke, uint32_t sent)
{
    if (!resampled(juke)) {
        return sent;
    }
    return (uint32_t)((uint64_t)sent * made_baud(juke->sound_period)
                      / nesp_link_baud(juke->link, juke->sound_period));
}

/* Where the sound ends. An MP3 file's end is not known until it has been
 * decoded. */
static uint32_t sound_end(const nesp_juke_t *juke)
{
    return juke->song_on ? nesp_song_end(juke->song) : juke->sound_end;
}

/* Samples of an MP3 file for the run. If there are none yet the DAC is held
 * where it is: a console at the fastest rates loses its place on a line
 * that rests. */
static size_t song_send(nesp_juke_t *juke, uint8_t *out, size_t max)
{
    nesp_song_t *song = juke->song;
    uint32_t end = nesp_song_end(song);     /* before the read: what is there after is new */
    size_t got = nesp_song_read(song, juke->sound_at, out, max);
    juke->sound_at += (uint32_t)got;
    if (got != 0) {
        juke->song_level = out[got - 1];
        for (size_t index = 0; index < got; index++) {
            out[index] = sample_byte(out[index]);
        }
    } else if (juke->sound_at != end) {
        song->dry++;
        memset(out, sample_byte(juke->song_level), max);
        got = max;
    }
    return got;
}

/* A file is already what goes on the wire, a byte a sample, to an NTSC
 * console; a PAL one's are resampled. A button on the nesp32 ends it
 * early, and so does a console that is heard, which is
 * then not listening; either way it ends with the byte that leaves the
 * console's DAC at 0. A sound that was paused begins again from the DAC's
 * rest, where the console left it. */
static size_t sound_read(void *ctx, uint8_t *out, size_t max)
{
    nesp_juke_t *juke = ctx;
    if (juke->sound != S_PLAYING) {
        juke->sound_from = juke->sound_at;
        juke->sound_fresh = true;
        resample_from_here(juke);
    }
    juke->sound = S_PLAYING;
    if (juke->sound_ended) {
        return 0;
    }
    if (juke->sound_spoke >= NESP_JUKE_HEARD) {
        juke->sound_hushed = true;
    }
    if (juke->sound_press == 0 && !juke->sound_hushed) {
        size_t got = 0;
        if (juke->song_on) {
            got = song_send(juke, out, max);
        } else if (resampled(juke)) {
            got = resample_send(juke, out, max);
        } else if (juke->sound_at < juke->sound_end) {
            size_t want = juke->sound_end - juke->sound_at;
            if (want > max) {
                want = max;
            }
            got = track_read(juke, juke->index, juke->sound_at, out, want);
            juke->sound_at += (uint32_t)got;
        }
        if (got != 0) {
            for (size_t index = 0; index < got && juke->sound_rise < juke->sound_ramp; index++) {
                out[index] = quieter(out[index], juke->sound_rise++, juke->sound_ramp);
            }
            return got;
        }
    }
    juke->sound_ended = true;
    out[0] = NESP_JUKE_SOUND_LAST;
    return 1;
}

/* The console sent something while the sound had the line. */
static void sound_heard(void *ctx, size_t len)
{
    nesp_juke_t *juke = ctx;
    if (juke->sound_spoke == 0) {
        juke->sound_spoke_ms = juke->now;
    }
    juke->sound_spoke += (uint32_t)len;
}

/* Where in its file a sound was when the console was first heard. What
 * has been read is further on by all that the UART had not yet sent, so
 * this goes by the clock: a byte a sample since the run's first. */
static uint32_t hushed_at(const nesp_juke_t *juke)
{
    uint32_t played = (uint32_t)((uint64_t)(juke->sound_spoke_ms - juke->sound_began)
                                 * sound_hz(juke) / 1000u);
    played = played > juke->run.lead ? played - juke->run.lead : 0;     /* not samples */
    played = file_samples(juke, played);
    uint32_t read = juke->sound_at - juke->sound_from;
    return juke->sound_from + (played < read ? played : read);
}

static void sound_done(void *ctx, bool sent)
{
    nesp_juke_t *juke = ctx;
    if (juke->sound != S_ARMED && juke->sound != S_PLAYING) {
        return;
    }
    uint8_t pressed = juke->sound_press;
    juke->sound_press = 0;
    juke->show = true;
    if (!sent) {
        /* The console asked for something else, so it is not waiting for
         * samples, and the sound is still due. */
        juke->sound = S_DUE;
        if (pressed != 0) {
            press(juke, pressed);
        }
        return;
    }
    juke->sound = S_NONE;
    if (pressed & (NESP_PRESS_NEXT | NESP_PRESS_PREVIOUS)) {
        press(juke, pressed);
    } else if (pressed & NESP_PRESS_PLAY) {
        stop(juke);             /* the nesp32's own button does not pause a sound: it stops it */
    } else if (juke->sound_hushed && hushed_at(juke) < sound_end(juke)) {
        /* The console left it, and holds no more of the stream than it
         * did: the sound is due again, from where it stopped listening. */
        juke->sound_at = hushed_at(juke);
        juke->sound_ramp = sound_hz(juke) / RAMPS_PER_SECOND;
        juke->sound_rise = 0;
        juke->sound = S_DUE;
        juke->state = NESP_PLAYER_PAUSED;
    } else {
        if (juke->song_on && juke->hal->watch != NULL) {
            char text[64];
            const nesp_song_t *song = juke->song;
            snprintf(text, sizeof(text), "mp3: over, %lu samples, dry %lu",
                     (unsigned long)juke->sound_at, (unsigned long)song->dry);
            juke->hal->watch(juke->hal->ctx, text);
        }
        /* The music after a sound starts from a full buffer, as a change
         * of track does. */
        new_epoch(juke);
        advance(juke);
    }
}

/* --- reading ahead --------------------------------------------------------------- */

/* An MP3 file is the track: its decoding begins, ahead of its run. */
static bool open_song(nesp_juke_t *juke, uint32_t at)
{
    if (juke->song == NULL) {
        juke->song = nesp_song_new(juke->hal);
        if (juke->song == NULL) {
            return false;
        }
    }
    juke->song_on = true;
    juke->song_at = at;
    nesp_song_begin(juke->song, juke->index, at,
                    nesp_link_baud(juke->link, periods[SONG_RATE]));
    return true;
}

static bool open_track(nesp_juke_t *juke)
{
    track_t track;
    juke->song_on = false;
    if (!look(juke, juke->index, &track)
        || (track.song && !open_song(juke, track.data_at))) {
        return false;
    }
    name_track(juke, &track);
    make_intro(juke, &track);
    juke->data_at = track.data_at;
    juke->data_end = track.data_end;
    juke->loop_at = track.loop_at;
    juke->passes_left = track.loop_at != 0 ? juke->loops : 1;
    juke->sound = S_NONE;
    juke->sound_ramp = juke->sound_rise = 0;
    if (track.sound) {
        juke->sound_rate = track.rate;
        juke->sound_period = periods[track.rate];
        juke->sound_at = track.data_at;
        juke->sound_end = track.data_end;
        juke->sound_ended = false;
        if (track.song) {
            juke->sound_at = 0;         /* a sample, not a byte of the file */
            juke->sound_ramp = sound_hz(juke) / RAMPS_PER_SECOND;
        }
        juke->data_end = juke->data_at;     /* none of it is the stream's */
        juke->phase = INTRO;
        return true;
    }
    juke->sound_period = 0;
    juke->phase = INTRO;
    return true;
}

/* More of the stream into pending. True if there is more to do yet. */
static bool fill(nesp_juke_t *juke)
{
    uint8_t reads = 0;
    while (reads < READS && juke->pending_len < FILL) {
        switch (juke->phase) {
        case OPEN: {
            /* A game's track is made first: its header is its first pass's. */
            uint8_t making = game_listed(juke) ? make_track(juke) : NESP_MAKE_READY;
            if (making == NESP_MAKE_BUSY) {
                return true;
            }
            reads++;
            if (making == NESP_MAKE_READY && open_track(juke)) {
                juke->failed = 0;
            } else if (++juke->failed >= juke->count) {
                if (game_listed(juke)) {
                    stop(juke);     /* the files may still play */
                    return false;
                }
                juke->state = NESP_PLAYER_NO_TRACKS;    /* not one of them can be read */
                juke->show = true;
                return false;
            } else {
                advance(juke);
            }
            break;
        }
        case INTRO: {
            uint8_t count = (uint8_t)(juke->intro_len - juke->intro_at);
            if (count > sizeof(juke->pending) - juke->pending_len) {
                count = (uint8_t)(sizeof(juke->pending) - juke->pending_len);
            }
            memcpy(juke->pending + juke->pending_len, juke->intro + juke->intro_at, count);
            juke->pending_len = (uint8_t)(juke->pending_len + count);
            juke->intro_at = (uint8_t)(juke->intro_at + count);
            if (juke->intro_at == juke->intro_len) {
                juke->phase = juke->sound_period != 0 ? RECORD : DATA;
            }
            break;
        }
        case RECORD:
            juke->pending[juke->pending_len++] = OP_CONTROL;
            juke->pending[juke->pending_len++] = CTRL_SOUND;
            juke->pending[juke->pending_len++] = juke->sound_rate;
            juke->sound = S_DUE;
            juke->phase = WAIT;
            juke->show = true;
            return false;
        case DATA: {
            size_t want = juke->data_end - juke->data_at;
            if (want > CHUNK) {
                want = CHUNK;
            }
            /* A track being made: what there is of it, and then more soon. */
            size_t ready = track_ready(juke, juke->index, juke->data_at, want);
            if (ready == 0) {
                return true;
            }
            want = ready;
            size_t got = track_read(juke, juke->index, juke->data_at,
                                    juke->pending + juke->pending_len, want);
            reads++;
            juke->pending_len = (uint8_t)(juke->pending_len + got);
            juke->data_at += (uint32_t)got;
            if (got < want) {
                juke->data_at = juke->data_end;     /* the file has gone: no more of it */
                juke->passes_left = 1;
            }
            if (juke->data_at == juke->data_end) {
                if (juke->passes_left > 1) {
                    juke->passes_left--;
                    juke->data_at = juke->loop_at;
                } else {
                    advance(juke);
                }
            }
            break;
        }
        default:
            return false;
        }
    }
    return juke->pending_len < FILL && juke->phase < WAIT;
}

/* The nesp32's screen: the track, which may take both lines. */
static void show(nesp_juke_t *juke, uint32_t now)
{
    if (!juke->show && now - juke->shown_at < SHOW_MS) {
        return;
    }
    juke->show = false;
    juke->shown_at = now;
    if (juke->hal->show == NULL) {
        return;
    }
    char text[96];
    if (juke->count == 0 || juke->named != juke->index) {
        text[0] = 0;
    } else {
        snprintf(text, sizeof(text), "%u/%u %s", (unsigned)juke->index + 1u,
                 (unsigned)juke->count, juke->name);
    }
    juke->hal->show(juke->hal->ctx, 0, text);
    juke->hal->show(juke->hal->ctx, 1, "");
}

/* --- the search, and a game opened ------------------------------------------------ */

/* Words for the screen, as Zophar's are: a line of it, padded. */
static void set_why(char *out, const char *why)
{
    snprintf(out, NESP_ZOPHAR_WHY, "%s", why);
}

/* The menu is another list: what was playing stops, and the menu is at
 * its first row, or where it was in the files. */
static void show_list(nesp_juke_t *juke, uint8_t list)
{
    if (juke->list == NESP_LIST_FILES && list != NESP_LIST_FILES) {
        juke->files_index = juke->index;
    }
    juke->list = list;
    juke->index = 0;
    if (list == NESP_LIST_FILES) {
        juke->index = juke->files_index;
    } else if (list == NESP_LIST_RESULTS) {
        juke->index = juke->find->results_index;
    }
    juke->count = track_count(juke);
    if (juke->index >= juke->count) {
        juke->index = 0;
    }
    juke->list_want = juke->list_index = NESP_JUKE_LIST_NONE;
    juke->named = NONE;
    juke->name[0] = 0;
    if (juke->sound == S_ARMED) {
        nesp_raw_drop(juke->raw);
    }
    stop(juke);
    if (list == NESP_LIST_FILES && juke->count == 0) {
        juke->state = NESP_PLAYER_NO_TRACKS;
    }
}

/* The game opened is let go of: the hal first, which may be reading it. */
static void drop_game(nesp_juke_t *juke)
{
    struct nesp_juke_find *find = juke->find;
    const nesp_hal_t *hal = juke->hal;
    if (find->making != NONE) {
        hal->make_stop(hal->ctx);
        find->making = NONE;
    }
    if (find->nsf != NULL) {
        hal->release(hal->ctx, find->nsf);
    }
    if (find->tracks != NULL) {
        hal->release(hal->ctx, find->tracks);
    }
    find->nsf = NULL;
    find->tracks = NULL;
    find->track_count = 0;
    find->game_search = NONE;
    find->head_of = NONE;
}

/* What zophar.c has done about the last SEARCH or OPEN. Results found are
 * the menu once a SEARCH asks, so that the console hears it in the same
 * reply. A game opened is taken in tick, which may wait for the hal to let
 * go of the last, and is the menu once an OPEN asks, likewise: a console
 * that gave the game up with B keeps the results, and A on it again has
 * the game with no fetch. True: something is under way, to be looked at
 * again soon. */
static bool follow(nesp_juke_t *juke, bool in_tick)
{
    struct nesp_juke_find *find = juke->find;
    if (find->doing == DOING_NONE) {
        return false;
    }
    if (find->doing == DOING_TAKEN) {
        if (!in_tick) {
            find->doing = DOING_NONE;
            find->open_state = NESP_FIND_DONE;
            show_list(juke, NESP_LIST_GAME);
        }
        return false;
    }
    nesp_zophar_tick(&find->zophar);
    char why[NESP_ZOPHAR_WHY];
    uint8_t state = nesp_zophar_state(&find->zophar, why);
    if (state == NESP_ZOPHAR_FAILED) {
        if (find->doing == DOING_SEARCH) {
            find->search_state = NESP_FIND_FAILED;
            set_why(find->search_why, why);
        } else {
            find->open_state = NESP_FIND_FAILED;
            set_why(find->open_why, why);
        }
        find->doing = DOING_NONE;
    } else if (find->doing == DOING_SEARCH && state == NESP_ZOPHAR_FOUND && !in_tick) {
        /* Only on the way to a SEARCH's reply: a console that gave the
         * search up, and asks no more, keeps the menu it is on. */
        find->doing = DOING_NONE;
        find->results = nesp_zophar_games(&find->zophar);
        if (find->results > NESP_JUKE_LIST_MAX) {
            find->results = NESP_JUKE_LIST_MAX;
        }
        if (find->results == 0) {
            find->search_state = NESP_FIND_FAILED;
            set_why(find->search_why, "NOTHING FOUND");
        } else {
            find->search_state = NESP_FIND_DONE;
            find->results_index = 0;
            show_list(juke, NESP_LIST_RESULTS);
        }
    } else if (find->doing == DOING_OPEN && state == NESP_ZOPHAR_OPENED && in_tick) {
        uint8_t *nsf;
        size_t nsf_len;
        nesp_nsf_track_t *tracks;
        uint16_t count;
        nesp_zophar_game_t game;
        if (!nesp_zophar_take(&find->zophar, &nsf, &nsf_len, &tracks, &count)) {
            find->doing = DOING_NONE;
            find->open_state = NESP_FIND_FAILED;
            set_why(find->open_why, "NOT ENOUGH MEMORY");
            return false;
        }
        drop_game(juke);
        find->nsf = nsf;
        find->nsf_len = nsf_len;
        find->tracks = tracks;
        find->track_count = count > NESP_JUKE_LIST_MAX ? NESP_JUKE_LIST_MAX : count;
        find->game[0] = 0;
        if (nesp_zophar_game(&find->zophar, find->open_index, &game)) {
            snprintf(find->game, sizeof(find->game), "%s", game.title);
        }
        find->game_result = find->open_index;
        find->game_search = find->searches;
        find->doing = DOING_TAKEN;
        return false;
    }
    /* Results waiting for the console's SEARCH need no more ticks. */
    return find->doing != DOING_NONE
           && !(find->doing == DOING_SEARCH && state == NESP_ZOPHAR_FOUND);
}

/* The room for a search, made at the first: false if there is none. */
static bool find_ready(nesp_juke_t *juke)
{
    const nesp_hal_t *hal = juke->hal;
    if (juke->find == NULL) {
        juke->find = hal->alloc(hal->ctx, sizeof(*juke->find));
        if (juke->find == NULL) {
            return false;
        }
        memset(juke->find, 0, sizeof(*juke->find));
        juke->find->making = NONE;
        juke->find->game_search = NONE;
        juke->find->head_of = NONE;
    }
    if (!juke->find->ready) {
        juke->find->ready = nesp_zophar_init(&juke->find->zophar, hal);
    }
    return juke->find->ready;
}

static void find_free(nesp_juke_t *juke)
{
    if (juke->find == NULL) {
        return;
    }
    drop_game(juke);
    if (juke->find->ready) {
        nesp_zophar_free(&juke->find->zophar);
    }
    juke->hal->release(juke->hal->ctx, juke->find);
    juke->find = NULL;
}

/* A reply to SEARCH or OPEN: how it stands, the id, and why if it failed. */
static void find_reply(nesp_reply_t *reply, uint8_t state, uint8_t id, const char *why)
{
    reply->data[0] = state;
    reply->data[1] = id;
    reply->len = 2;
    if (state == NESP_FIND_FAILED && reply->max >= 2 + NESP_JUKE_WHY) {
        size_t len = strlen(why);
        memset(reply->data + 2, ' ', NESP_JUKE_WHY);
        memcpy(reply->data + 2, why, len < NESP_JUKE_WHY ? len : NESP_JUKE_WHY);
        reply->len = 2 + NESP_JUKE_WHY;
    }
    reply->once = true;             /* the same request again is a new question */
}

/* SEARCH: Zophar's asked for the words, or how that is going. */
static void search(nesp_juke_t *juke, const nesp_request_t *request, nesp_reply_t *reply)
{
    if (request->len < 2 || request->len > 1 + NESP_JUKE_WORDS_MAX) {
        reply->status = NESP_ST_BAD_ARG;
        return;
    }
    uint8_t id = request->data[0];
    const char *words = (const char *)request->data + 1;
    uint8_t len = (uint8_t)(request->len - 1);
    if (!find_ready(juke)) {
        find_reply(reply, NESP_FIND_FAILED, id, "NOT ENOUGH MEMORY");
        return;
    }
    struct nesp_juke_find *find = juke->find;
    if (!find->searched || id != find->search_id || len != find->words_len
        || memcmp(words, find->words, len) != 0) {
        find->searched = true;
        find->search_id = id;
        find->words_len = len;
        memcpy(find->words, words, len);
        find->searches++;
        find->open_asked = false;
        find->search_state = NESP_FIND_BUSY;
        find->doing = DOING_SEARCH;
        nesp_zophar_search(&find->zophar, words, len);
    }
    follow(juke, false);
    find_reply(reply, find->search_state, id, find->search_why);
}

/* OPEN: a game of the results opened, or how that is going. The game
 * already open is opened again with no fetch. */
static void open_game(nesp_juke_t *juke, const nesp_request_t *request, nesp_reply_t *reply)
{
    if (request->len != 2) {
        reply->status = NESP_ST_BAD_ARG;
        return;
    }
    uint8_t id = request->data[0];
    uint8_t index = request->data[1];
    struct nesp_juke_find *find = juke->find;
    if (find == NULL || find->search_state != NESP_FIND_DONE || index >= find->results) {
        find_reply(reply, NESP_FIND_FAILED, id, "NO SUCH GAME");
        return;
    }
    if (!find->open_asked || id != find->open_id || index != find->open_index) {
        find->open_asked = true;
        find->open_id = id;
        find->open_index = index;
        find->results_index = index;
        if (find->nsf != NULL && find->game_search == find->searches
            && find->game_result == index) {
            find->open_state = NESP_FIND_DONE;
            find->doing = DOING_NONE;
            show_list(juke, NESP_LIST_GAME);
        } else {
            find->open_state = NESP_FIND_BUSY;
            find->doing = DOING_OPEN;
            nesp_zophar_open(&find->zophar, index);
        }
    }
    follow(juke, false);
    find_reply(reply, find->open_state, id, find->open_why);
}

/* BACK: the list before this one. A game's tracks go back to the results,
 * and the results to the files; the files stay. */
static void back(nesp_juke_t *juke, const nesp_request_t *request, nesp_reply_t *reply)
{
    if (request->len != 0) {
        reply->status = NESP_ST_BAD_ARG;
        return;
    }
    if (juke->list == NESP_LIST_GAME) {
        show_list(juke, juke->find != NULL && juke->find->search_state == NESP_FIND_DONE
                            ? NESP_LIST_RESULTS : NESP_LIST_FILES);
    } else if (juke->list == NESP_LIST_RESULTS) {
        show_list(juke, NESP_LIST_FILES);
    }
    reply->data[0] = juke->list;
    reply->len = 1;
}

/* The names of a row of a list held in memory: a result's game and its
 * year and maker, or a game's track. */
static void held_names(nesp_juke_t *juke, uint16_t index)
{
    struct nesp_juke_find *find = juke->find;
    char second[NESP_NSF_TITLE + NESP_ZOPHAR_MAKER];
    const char *first = "";
    nesp_zophar_game_t game;
    second[0] = 0;
    char numbered[NESP_ZOPHAR_NAME];
    if (juke->list == NESP_LIST_RESULTS) {
        if (nesp_zophar_game(&find->zophar, index, &game)) {
            first = game.title;
            /* Zophar's has some games twice under one name, with the same
             * year and maker (Metroid: the NES's and the Famicom Disk
             * System's): the second is "Metroid (2)", which still fits
             * the screen's line. */
            unsigned same = 0;
            nesp_zophar_game_t other;
            for (uint16_t at = 0; at < index; at++) {
                if (nesp_zophar_game(&find->zophar, at, &other)
                    && strcmp(other.title, game.title) == 0) {
                    same++;
                }
            }
            if (same != 0) {
                char suffix[8];
                int suffix_len = snprintf(suffix, sizeof(suffix), " (%u)", same + 1);
                int keep = NESP_JUKE_TITLE_MAX - suffix_len;
                snprintf(numbered, sizeof(numbered), "%.*s%s", keep, game.title, suffix);
                first = numbered;
            }
            snprintf(second, sizeof(second), game.year[0] != 0 && game.maker[0] != 0
                                                 ? "%s %s" : "%s%s", game.year, game.maker);
        }
    } else if (index < find->track_count) {
        first = find->game;
        if (find->tracks[index].title[0] != 0) {
            snprintf(second, sizeof(second), "%s", find->tracks[index].title);
        } else {
            snprintf(second, sizeof(second), "Track %u", (unsigned)find->tracks[index].song + 1u);
        }
    }
    juke->list_game_len = screen_name(juke->list_game, (const uint8_t *)first, strlen(first));
    juke->list_track_len = screen_name(juke->list_track, (const uint8_t *)second,
                                       strlen(second));
    juke->list_index = index;
}

/* The names of the track the console asked for, from its file. */
static void read_names(nesp_juke_t *juke)
{
    track_t track;
    uint16_t index = juke->list_want;
    juke->list_want = NESP_JUKE_LIST_NONE;
    juke->list_game_len = juke->list_track_len = 0;
    if (look(juke, index, &track)) {
        size_t cut = game_ends(track.title, track.title_len);
        if (cut == track.title_len) {
            juke->list_track_len = screen_name(juke->list_track, track.title, track.title_len);
        } else {
            juke->list_game_len = screen_name(juke->list_game, track.title, cut);
            juke->list_track_len = screen_name(juke->list_track, track.title + cut + 3,
                                               track.title_len - cut - 3);
        }
    }
    juke->list_index = index;       /* a file that is not a track has no names */
}

static bool tick(void *ctx, uint32_t now)
{
    nesp_juke_t *juke = ctx;
    bool soon = false;
    juke->now = now;
    if (juke->song_on) {
        soon = nesp_song_feed(juke->song);
    }
    if (juke->sound_period != 0 && !juke->song_on && juke->link->region == NESP_REGION_PAL
        && (juke->pal == NULL || juke->pal->period != juke->sound_period)) {
        resample_ready(juke);       /* before its run, which cannot wait for it */
    }
    if (juke->sound == S_ARMED && !juke->song_on && juke->link->region == NESP_REGION_PAL && juke->pal != NULL
        && juke->pal->period == juke->sound_period
        && !(juke->pal->primed && juke->pal->primed_from == juke->sound_at)) {
        resample_prime(juke);       /* and its first samples, likewise */
    }
    if (juke->sound_fresh) {
        juke->sound_fresh = false;
        juke->sound_began = now;    /* RAW's tick, which sent them, was this one */
    }
    if (juke->list_want != NESP_JUKE_LIST_NONE) {
        read_names(juke);
        soon = true;
    }
    if (juke->find != NULL) {
        soon = follow(juke, true) || soon;
    }
    if (juke->state == NESP_PLAYER_PLAYING) {
        soon = fill(juke) || soon;
    } else if (juke->state != NESP_PLAYER_NO_TRACKS && juke->list != NESP_LIST_RESULTS
               && juke->named != juke->index) {
        /* Stopped: the name of the track that Play will start. */
        track_t track;
        if (look(juke, juke->index, &track)) {
            name_track(juke, &track);
        } else {
            juke->name[0] = 0;
            juke->named = juke->index;
        }
    }
    show(juke, now);
    return soon;
}

/* --- the console's requests ------------------------------------------------------ */

/* The console's count of frames it had nothing to play, of which it sends
 * the low byte: here as a total since its hello. */
static void note_underruns(nesp_juke_t *juke, uint8_t seen)
{
    if (juke->underruns_known) {
        juke->underruns += (uint8_t)(seen - juke->underruns_seen);
    }
    juke->underruns_known = true;
    juke->underruns_seen = seen;
}

static void stream(nesp_juke_t *juke, const nesp_request_t *request, nesp_reply_t *reply)
{
    if (request->len != 4 || reply->max < 2) {
        reply->status = NESP_ST_BAD_ARG;
        return;
    }
    uint8_t room = request->data[2];
    note_underruns(juke, request->data[3]);
    if (request->data[0] == juke->epoch && juke->state != NESP_PLAYER_NO_TRACKS) {
        /* What the console now holds of the last reply's bytes is done
         * with. All of them, or none if it did not hear. */
        uint8_t taken = (uint8_t)(request->data[1] - juke->base);
        if (taken > juke->offered) {
            /* It holds what was never sent: one of the two was switched
             * off and on. Begin again where both know where they are. */
            rewind_track(juke);
            new_epoch(juke);
        } else {
            if (taken == 0 && juke->offered != 0) {
                juke->resent++;
            }
            memmove(juke->pending, juke->pending + taken,
                    (size_t)(juke->pending_len - taken));
            juke->pending_len = (uint8_t)(juke->pending_len - taken);
            juke->base = (uint8_t)(juke->base + taken);
        }
    }
    /* A console in another epoch holds nothing of this one, and is sent it
     * from its start. */
    uint8_t count = 0;
    uint8_t state = juke->state;
    if (state == NESP_PLAYER_PLAYING) {
        count = juke->pending_len;
        if (count > room) {
            count = room;
        }
        if (count > reply->max - 2) {
            count = (uint8_t)(reply->max - 2);
        }
        if (count == juke->pending_len && juke->phase >= WAIT) {
            state |= NESP_PLAYER_DRAIN;
        }
    }
    juke->offered = count;
    reply->data[0] = state;
    reply->data[1] = juke->epoch;
    memcpy(reply->data + 2, juke->pending, count);
    reply->len = (uint8_t)(2 + count);
    reply->once = true;             /* the same request again is answered anew */
}

/* An MP3 file can be heard from where it is. It is decoded for the console's
 * clock, NTSC or PAL, and begun again if that turned out to be the other. */
static bool song_ready(nesp_juke_t *juke)
{
    nesp_song_t *song = juke->song;
    if (juke->sound_at == 0 && song->baud != nesp_link_baud(juke->link, juke->sound_period)) {
        open_song(juke, juke->song_at);
        return false;
    }
    return nesp_song_ready(song, juke->sound_at);
}

/* The decoder's memory and its task go back. */
static void song_free(nesp_juke_t *juke)
{
    nesp_song_free(juke->song);
    juke->song = NULL;
    juke->song_on = false;
}

static void sound(nesp_juke_t *juke, const nesp_request_t *request, nesp_reply_t *reply)
{
    if (request->len != 2) {
        reply->status = NESP_ST_BAD_ARG;
        return;
    }
    uint8_t answer = NESP_SOUND_GONE;
    uint8_t epoch = request->data[0];
    if (epoch == juke->epoch && juke->sound != S_NONE
        && juke->state != NESP_PLAYER_NO_TRACKS) {
        if (juke->sound_press != 0) {
            /* A button on the nesp32 was waiting for the sound to begin,
             * and the console, asking again, is not deaf yet: do it now. */
            press(juke, juke->sound_press);
        }
        if (epoch != juke->epoch) {
            /* That was a jump: the sound went with the rest. */
        } else if (juke->state == NESP_PLAYER_PAUSED) {
            answer = NESP_SOUND_WAIT;
        } else if (juke->song_on && !song_ready(juke)) {
            answer = NESP_SOUND_WAIT;       /* its first samples are being decoded */
        } else {
            juke->run.ctx = juke;
            juke->run.read = sound_read;
            juke->run.done = sound_done;
            juke->run.heard = sound_heard;
            juke->run.lead = sound_lead(juke->sound_period);
            juke->sound_ended = juke->sound_hushed = false;
            juke->sound_spoke = 0;
            if (request->data[1] == juke->sound_rate
                && nesp_raw_arm(juke->raw, juke->sound_period, &juke->run)) {
                juke->sound = S_ARMED;
                answer = NESP_SOUND_GO;
            } else {
                /* The console cannot play it, or the nesp32 cannot send
                 * it: on with whatever is next. */
                nesp_raw_drop(juke->raw);
                juke->sound = S_NONE;
                new_epoch(juke);
                advance(juke);
            }
            juke->show = true;
        }
    }
    /* Otherwise it asks for a sound from before a jump, or one there is
     * not: the stream will put it right. */
    reply->data[0] = juke->state;
    reply->data[1] = answer;
    reply->len = 2;
    reply->once = true;             /* asked again, the wait for the run starts again */
}

/* How many tracks the console's menu has. */
static uint8_t listed(const nesp_juke_t *juke)
{
    if (juke->list == NESP_LIST_RESULTS) {
        return (uint8_t)juke->find->results;
    }
    if (juke->state == NESP_PLAYER_NO_TRACKS) {
        return 0;
    }
    return juke->count > NESP_JUKE_LIST_MAX ? NESP_JUKE_LIST_MAX : (uint8_t)juke->count;
}

/* LIST: how many tracks there are and the one play would start, and the
 * names of the one asked for if tick has read them: at once for a list
 * held in memory. Its state says which list it is. */
static void name(nesp_juke_t *juke, const nesp_request_t *request, nesp_reply_t *reply)
{
    if (request->len != 1) {
        reply->status = NESP_ST_BAD_ARG;
        return;
    }
    uint8_t index = request->data[0];
    uint8_t count = listed(juke);
    uint16_t current = juke->list == NESP_LIST_RESULTS ? juke->find->results_index : juke->index;
    reply->data[0] = (uint8_t)(juke->state | juke->list);
    reply->data[1] = count;
    reply->data[2] = current < count ? (uint8_t)current : 0;
    reply->len = 3;
    reply->once = true;             /* asked again, the names may be there */
    if (index >= count) {
        return;
    }
    if (juke->list != NESP_LIST_FILES) {
        held_names(juke, index);
    } else if (juke->list_index != index) {
        juke->list_want = index;    /* for tick to read */
        return;
    }
    /* A console with little room for a reply has the names cut to it. */
    size_t room = reply->max > 5 ? reply->max - 5 : 0;
    uint8_t game = juke->list_game_len < room ? juke->list_game_len : (uint8_t)room;
    uint8_t track = juke->list_track_len < room - game ? juke->list_track_len
                                                       : (uint8_t)(room - game);
    uint8_t *out = reply->data + 3;
    if (reply->max < 5) {
        return;
    }
    *out++ = index;
    *out++ = game;
    memcpy(out, juke->list_game, game);
    out += game;
    memcpy(out, juke->list_track, track);
    out += track;
    reply->len = (uint8_t)(out - reply->data);
}

/* CHOOSE: play a track of the menu's, from its beginning. */
static void choose(nesp_juke_t *juke, const nesp_request_t *request, nesp_reply_t *reply)
{
    if (request->len != 1) {
        reply->status = NESP_ST_BAD_ARG;
        return;
    }
    if (request->data[0] < listed(juke) && pressing(juke)) {
        juke->index = request->data[0];
        start(juke);
    }
    reply->data[0] = juke->state;
    reply->len = 1;
}

static void handle(void *ctx, const nesp_request_t *request, nesp_reply_t *reply)
{
    nesp_juke_t *juke = ctx;
    switch (request->op) {
    case NESP_JUKE_STREAM:
        stream(juke, request, reply);
        break;
    case NESP_JUKE_BUTTON:
        if (request->len != 1) {
            reply->status = NESP_ST_BAD_ARG;
            break;
        }
        press(juke, request->data[0]);
        reply->data[0] = juke->state;
        reply->len = 1;
        break;
    case NESP_JUKE_SOUND:
        sound(juke, request, reply);
        break;
    case NESP_JUKE_LIST:
        name(juke, request, reply);
        break;
    case NESP_JUKE_CHOOSE:
        choose(juke, request, reply);
        break;
    case NESP_JUKE_SEARCH:
        search(juke, request, reply);
        break;
    case NESP_JUKE_OPEN:
        open_game(juke, request, reply);
        break;
    case NESP_JUKE_BACK:
        back(juke, request, reply);
        break;
    default:
        reply->status = NESP_ST_NO_OP;
        break;
    }
}

/* The nesp32's own buttons do what the console's do: A is play or pause, B
 * the previous track and the power button the next. While the line is a
 * sound's they wait for its end, which they bring on. */
static bool event(void *ctx, uint8_t code, uint8_t arg)
{
    nesp_juke_t *juke = ctx;
    uint8_t buttons;
    (void)arg;
    switch (code) {
    case NESP_EVENT_BUTTON_A: buttons = NESP_PRESS_PLAY; break;
    case NESP_EVENT_BUTTON_B: buttons = NESP_PRESS_PREVIOUS; break;
    case NESP_EVENT_BUTTON_POWER: buttons = NESP_PRESS_NEXT; break;
    default: return false;
    }
    if (juke->sound == S_ARMED || juke->sound == S_PLAYING) {
        juke->sound_press = buttons;
    } else {
        press(juke, buttons);
    }
    return true;
}

/* A hello has asked for the service. Nothing plays until a button says so;
 * the track is the one it was at, if the nesp32 still has it. */
static void activate(void *ctx)
{
    nesp_juke_t *juke = ctx;
    find_free(juke);                /* nothing found or opened is kept */
    song_free(juke);
    if (juke->list != NESP_LIST_FILES) {
        juke->index = juke->files_index;
    }
    juke->list = NESP_LIST_FILES;
    juke->count = juke->hal->tracks(juke->hal->ctx);
    if (juke->index >= juke->count) {
        juke->index = 0;
    }
    juke->state = juke->count != 0 ? NESP_PLAYER_STOPPED : NESP_PLAYER_NO_TRACKS;
    rewind_track(juke);
    new_epoch(juke);
    juke->named = juke->count;
    juke->name[0] = 0;
    juke->resent = juke->underruns = 0;
    juke->underruns_known = false;
    juke->list_want = juke->list_index = NESP_JUKE_LIST_NONE;    /* the files may be others */
    juke->show = true;
}

static void deactivate(void *ctx)
{
    nesp_juke_t *juke = ctx;
    juke->state = NESP_PLAYER_STOPPED;
    rewind_track(juke);
    find_free(juke);
    song_free(juke);
    if (juke->pal != NULL) {
        juke->hal->release(juke->hal->ctx, juke->pal);
        juke->pal = NULL;
    }
    if (juke->hal->show != NULL) {
        juke->hal->show(juke->hal->ctx, 0, "");
        juke->hal->show(juke->hal->ctx, 1, "");
    }
}

void nesp_juke_service(nesp_service_t *service, nesp_juke_t *juke, nesp_link_t *link,
                       nesp_raw_t *raw, const nesp_hal_t *hal)
{
    memset(juke, 0, sizeof(*juke));
    juke->link = link;
    juke->hal = hal;
    juke->raw = raw;
    juke->loops = 2;
    juke->repeat = true;
    juke->list_want = juke->list_index = NESP_JUKE_LIST_NONE;
    memset(service, 0, sizeof(*service));
    service->id = NESP_SVC_JUKE;
    service->name = "JUKE";
    service->activate = activate;
    service->deactivate = deactivate;
    service->handle = handle;
    service->tick = tick;
    service->event = event;
    service->ctx = juke;
}
