/* A Stick on a computer: the firmware's own link and services, with a
 * stand-in for the hardware that the caller sets up and looks into.
 *
 * Built as a shared library (make host) and loaded by host/nesp.py. The
 * tests run the console's ROMs against it; with a serial cable on
 * controller port 2 it can stand in for a Stick on a real console.
 *
 * Nothing here decides anything over time. A scan that is started stays
 * RUNNING until the caller says it is done, and a join stays JOINING until
 * the caller says how it went, so a test says exactly when.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "nesp_services.h"

#define HOST_TRACKS_MAX 64
#define HOST_SHOWN_MAX 96
#define HOST_WATCH_LOG 8           /* lines for the log kept, the last of them first */
#define HOST_CONN_MAX 256
#define HOST_TCP_MAX 4096
#define HOST_TYPED_MAX 256
#define HOST_FILES_MAX 32

typedef struct {
    nesp_stick_t stick;
    nesp_hal_t hal;
    nesp_wifi_t wifi;
    uint8_t battery;
    uint8_t drive;                  /* NESP_DRIVE_*: set by the caller, as a computer would */
    uint32_t drive_stops;           /* times it was told to stop: a nesp32 restarts */
    uint8_t screen;                 /* NESP_SCREEN_*: NONE for a firmware that cannot turn it */
    bool time_known;
    uint32_t seconds;
    uint8_t scan_state;
    uint8_t scan_count;
    nesp_network_t networks[NESP_SCAN_MAX];
    uint32_t scans;                 /* scans started */
    uint32_t joins;                 /* joins asked for */
    uint32_t forgets;
    char password[NESP_PASSWORD_MAX];   /* of the last join */
    uint8_t password_len;
    char app[NESP_APP_ID];
    uint8_t app_version;
    uint32_t hellos;
    /* The last fetch asked for, and where its reply goes. */
    char url[512];
    char agent[128];
    uint32_t fetch_id;
    const nesp_sink_t *sink;
    bool fetching;
    bool fetch_refused;             /* set by the caller: the next fetch cannot start */
    uint32_t fetches;
    uint32_t fetch_stops;
    /* The airport kept over power-off, and how often one was written. */
    bool have_airport;
    char airport[4];
    int32_t airport_place[2];       /* latitude and longitude, in millionths of a degree */
    uint32_t airport_keeps;
    /* WEATHER's place kept likewise. */
    bool have_place;
    nesp_weather_place_t place;
    uint32_t place_keeps;
    /* TERM's settings kept likewise. */
    bool have_term_settings;
    nesp_term_settings_t term_settings;
    uint32_t term_settings_keeps;
    /* BSKY's favorites kept likewise. */
    bool have_favorites;
    nesp_bsky_favorites_t favorites;
    uint32_t favorites_keeps;
    /* The last DUMP kept likewise, with its RAM. */
    bool have_dump;
    nesp_dump_head_t dump_head;
    uint8_t dump_ram[NESP_PEER_DUMP_BYTES];
    uint32_t dump_keeps;
    size_t alloc_most;              /* set by the caller: no more than this at once; 0 for any */
    uint32_t allocated;             /* blocks handed out and not given back */
    int locked;
    /* The line with framing off: the caller's, if it gave one. */
    void (*line_rate)(uint8_t period);
    size_t (*line_write)(const uint8_t *data, size_t len);
    bool (*line_idle)(void);
    /* The nesp32's files, and how often they were read. */
    uint16_t track_count;
    struct {
        uint8_t *data;
        size_t len;
        nesp_nsf_maker_t *maker;    /* a track of an NSF's, made as it plays; NULL a file */
        char name[256];             /* the file's; empty, not known */
    } tracks[HOST_TRACKS_MAX];
    uint32_t track_reads;
    /* The work_* task: its steps are done after each tick, as many as there
     * are to do, and none while it is held. */
    bool (*work_step)(void *arg);
    void *work_arg;
    bool work_held;
    /* The making of NSFs' tracks, which on a nesp32 is another task's: as
     * many frames of it at each track_ready (0, as many as there is room
     * for), and none at all while it is held. */
    uint32_t make_frames;
    bool make_held;
    uint32_t made_frames;
    /* The hal's one track of an NSF's made as it plays (make_*), the
     * jukebox's from Zophar's: its first pass done when it is first looked
     * at, unless the making is held, and then its frames as above. */
    nesp_nsf_maker_t *maker;
    uint8_t make_state;
    const uint8_t *make_file;
    size_t make_len;
    uint8_t make_song;
    uint32_t make_length, make_fade;
    char make_title[256];
    uint32_t make_begins;
    uint32_t make_stops;
    /* Zophar's, as the jukebox will have it; begun by host_zophar_init. */
    nesp_zophar_t zophar;
    bool answering;                 /* in a feed: a file read now would hold up the reply */
    char shown[2][HOST_SHOWN_MAX];  /* the application's lines of the screen */
    char watched[256];              /* the last line for the log (the hal's watch) */
    char watch_log[HOST_WATCH_LOG][256];    /* and the ones before it, the latest first */
    uint32_t watch_count;           /* lines said, in all */
    /* The connection to another nesp32. The caller is the network: it says
     * when a call is answered, takes what was sent and gives what comes. */
    uint8_t conn;                   /* NESP_CONN_* */
    uint16_t conn_port;
    uint8_t conn_target[4];
    bool conn_refused;              /* set by the caller: it cannot listen or call */
    size_t conn_room;               /* set by the caller: the most taken at one send; 0 for any */
    uint8_t conn_out[HOST_CONN_MAX];
    size_t conn_out_len;
    uint8_t conn_in[HOST_CONN_MAX];
    size_t conn_in_len;
    uint32_t conn_rtt;              /* set by the caller: microseconds, 0 not known */
    /* The TCP connection to a server. The caller is the server and the
     * network: it says when the connection is up, takes what was sent and
     * gives what comes. */
    uint8_t tcp;                    /* NESP_TCP_* */
    char tcp_host[128];
    uint16_t tcp_port;
    uint32_t tcp_opens;
    uint8_t tcp_out[HOST_TCP_MAX];
    size_t tcp_out_len;
    uint8_t tcp_in[HOST_TCP_MAX];
    size_t tcp_in_len;
    /* SSH, as the hal has it: the caller is the session too. It sees the
     * login asked for, gives the server's key, and says how the login went
     * with the TCP state (NESP_TCP_OPEN, _KEY_CHANGED, _LOGIN_FAILED). The
     * bytes are the terminal's, in tcp_out and tcp_in. */
    uint32_t ssh_opens;
    nesp_term_login_t ssh_login;
    bool have_ssh_key;
    uint8_t ssh_key[NESP_TERM_KEY_SIZE];
    uint32_t ssh_resizes;
    uint8_t ssh_columns, ssh_rows;
    /* A prompt of the server's, set by the caller, for the terminal to ask
     * (taken once); and the answers given, a line each. */
    bool ssh_prompt_new;
    bool ssh_prompt_echo;
    char ssh_prompt[NESP_TERM_PROMPT_MAX];
    char ssh_answers[512];
    uint8_t note_out[NESP_ARQ_NOTE];    /* the service's latest for the other nesp32 */
    uint32_t notes;                 /* how many it has left */
    uint8_t note_in[NESP_ARQ_NOTE]; /* set by the caller: the other's */
    uint32_t spread[NESP_ARQ_NEEDS];    /* the caller's measurements of the network */
    uint32_t listens;
    uint32_t calls;
    uint32_t closes;
    /* A meeting across the Internet: the caller says what addresses the
     * socket has, and takes what the nesp32 was told of the other's. */
    uint32_t meets;
    uint32_t punches;
    nesp_peer_candidate_t candidates[NESP_PEER_CANDIDATES];    /* set by the caller */
    uint8_t candidate_count;
    bool punch_listen;
    uint32_t punch_session;
    nesp_peer_candidate_t punch_other[NESP_PEER_CANDIDATES];
    uint8_t punch_count;
    char rendezvous[256];
    bool have_last;
    uint8_t last[4];
    uint32_t keeps;
    /* The Bluetooth keyboard: the caller says how it stands, what a scan
     * found and what is typed, and looks at what the nesp32 was asked. */
    bool kbd_on;
    uint32_t kbd_enables;           /* times it was turned on */
    uint32_t kbd_disables;          /* and off */
    uint8_t kbd_state;              /* NESP_KEYBOARD_* */
    nesp_keyboard_t kbd_paired;
    nesp_keyboard_t kbd_found[NESP_KBD_FOUND_MAX];
    uint8_t kbd_found_count;
    uint32_t kbd_scans;
    uint32_t kbd_pairs;
    uint8_t kbd_pair_index;         /* of the last pairing asked for */
    uint32_t kbd_forgets;
    uint8_t kbd_typed[HOST_TYPED_MAX];
    size_t kbd_typed_len;
    /* The files a ROM keeps (TAPE), in the order they were first written,
     * as a FAT directory lists them; the caller may add some and look. */
    struct {
        char name[NESP_TAPE_FILE_NAME];
        uint8_t *data;
        size_t len;
    } files[HOST_FILES_MAX];
    uint16_t file_count;
    uint32_t file_writes;
    bool files_failing;             /* set by the caller: a write fails */
} host_t;

static uint8_t hal_board(void *ctx)
{
    (void)ctx;
    return NESP_BOARD_HOST;
}

static const char *hal_board_name(void *ctx)
{
    (void)ctx;
    return "Computer";
}

static uint8_t hal_battery(void *ctx)
{
    return ((host_t *)ctx)->battery;
}

static uint8_t hal_drive(void *ctx, uint8_t lend)
{
    host_t *host = ctx;
    if (host->drive == NESP_DRIVE_NONE) {
        return NESP_DRIVE_NONE;
    }
    if (lend == NESP_LEND_START && host->drive == NESP_DRIVE_OFF) {
        host->drive = NESP_DRIVE_WAITING;
    } else if (lend == NESP_LEND_STOP && host->drive != NESP_DRIVE_OFF) {
        host->drive = NESP_DRIVE_OFF;
        host->drive_stops++;
    }
    return host->drive;
}

static uint8_t hal_screen(void *ctx, uint8_t turn)
{
    host_t *host = ctx;
    if (host->screen != NESP_SCREEN_NONE && turn != NESP_TURN_ASK) {
        host->screen = turn == NESP_TURN_FLIPPED ? NESP_SCREEN_FLIPPED : NESP_SCREEN_UPRIGHT;
    }
    return host->screen;
}

static bool hal_time(void *ctx, uint32_t *seconds)
{
    host_t *host = ctx;
    *seconds = host->seconds;
    return host->time_known;
}

static void hal_wifi(void *ctx, nesp_wifi_t *out)
{
    *out = ((host_t *)ctx)->wifi;
}

static bool hal_scan_start(void *ctx)
{
    host_t *host = ctx;
    if (host->scan_state == NESP_SCAN_RUNNING) {
        return true;                /* already at it */
    }
    host->scan_state = NESP_SCAN_RUNNING;
    host->scans++;
    return true;
}

static uint8_t hal_scan_state(void *ctx, uint8_t *count)
{
    host_t *host = ctx;
    *count = host->scan_state == NESP_SCAN_DONE ? host->scan_count : 0;
    return host->scan_state;
}

static bool hal_scan_result(void *ctx, uint8_t index, nesp_network_t *out)
{
    host_t *host = ctx;
    if (host->scan_state != NESP_SCAN_DONE || index >= host->scan_count) {
        return false;
    }
    *out = host->networks[index];
    return true;
}

static bool hal_join(void *ctx, const char *name, uint8_t name_len,
                     const char *password, uint8_t password_len)
{
    host_t *host = ctx;
    memset(&host->wifi, 0, sizeof(host->wifi));
    host->wifi.state = NESP_WIFI_JOINING;
    host->wifi.name_len = name_len;
    memcpy(host->wifi.name, name, name_len);
    host->password_len = password_len;
    memcpy(host->password, password, password_len);
    host->joins++;
    return true;
}

static void hal_forget(void *ctx)
{
    host_t *host = ctx;
    memset(&host->wifi, 0, sizeof(host->wifi));
    host->wifi.state = NESP_WIFI_NONE;
    host->forgets++;
}

static void hal_app(void *ctx, const char *id, uint8_t version)
{
    host_t *host = ctx;
    memcpy(host->app, id, NESP_APP_ID);
    host->app_version = version;
    host->hellos++;
}

static bool hal_fetch(void *ctx, const char *url, const char *agent, uint32_t id,
                      const nesp_sink_t *sink)
{
    host_t *host = ctx;
    if (host->fetch_refused) {
        return false;
    }
    snprintf(host->url, sizeof(host->url), "%s", url);
    snprintf(host->agent, sizeof(host->agent), "%s", agent);
    host->fetch_id = id;
    host->sink = sink;
    host->fetching = true;
    host->fetches++;
    return true;
}

static void hal_fetch_stop(void *ctx)
{
    host_t *host = ctx;
    host->fetching = false;
    host->fetch_stops++;
}

static void *hal_alloc(void *ctx, size_t bytes)
{
    host_t *host = ctx;
    if (host->alloc_most != 0 && bytes > host->alloc_most) {
        return NULL;
    }
    host->allocated++;
    return malloc(bytes);
}

static void hal_release(void *ctx, void *memory)
{
    host_t *host = ctx;
    host->allocated--;
    free(memory);
}

/* One task here, so there is nothing to keep out; but a lock taken twice,
 * or left taken, would hang a Stick, and that is caught. */
static void hal_lock(void *ctx)
{
    host_t *host = ctx;
    if (host->locked != 0) {
        abort();
    }
    host->locked = 1;
}

static void hal_unlock(void *ctx)
{
    host_t *host = ctx;
    if (host->locked != 1) {
        abort();
    }
    host->locked = 0;
}

static void hal_line_rate(void *ctx, uint8_t period)
{
    host_t *host = ctx;
    nesp_link_line_period(&host->stick.link, period);     /* as firmware/main/link.c does */
    if (host->line_rate != NULL) {
        host->line_rate(period);
    }
}

static size_t hal_line_write(void *ctx, const uint8_t *data, size_t len)
{
    host_t *host = ctx;
    return host->line_write != NULL ? host->line_write(data, len) : len;
}

static bool hal_line_idle(void *ctx)
{
    host_t *host = ctx;
    return host->line_idle == NULL || host->line_idle();
}

static uint16_t hal_tracks(void *ctx)
{
    return ((host_t *)ctx)->track_count;
}

static uint32_t hal_track_size(void *ctx, uint16_t track)
{
    host_t *host = ctx;
    if (track >= host->track_count) {
        return 0;
    }
    if (host->tracks[track].maker != NULL) {
        return nesp_nsf_maker_size(host->tracks[track].maker);
    }
    return (uint32_t)host->tracks[track].len;
}

/* How much of a track there is: all of a file, and of an NSF's what has
 * been made, after making some more. */
static size_t hal_track_ready(void *ctx, uint16_t track, uint32_t offset, size_t len)
{
    host_t *host = ctx;
    if (host->answering) {
        abort();
    }
    if (track >= host->track_count || host->tracks[track].maker == NULL) {
        return len;
    }
    nesp_nsf_maker_t *maker = host->tracks[track].maker;
    size_t ready = nesp_nsf_maker_ready(maker, offset, len);
    for (uint32_t made = 0; !host->make_held && (host->make_frames == 0 || made < host->make_frames);
         made++) {
        if (!nesp_nsf_maker_make(maker)) {
            break;
        }
        host->made_frames++;
    }
    return ready != 0 ? ready : nesp_nsf_maker_ready(maker, offset, len);
}

static bool hal_track_name(void *ctx, uint16_t track, char *out, size_t max)
{
    host_t *host = ctx;
    if (track >= host->track_count || host->tracks[track].name[0] == 0) {
        return false;
    }
    snprintf(out, max, "%s", host->tracks[track].name);
    return true;
}

static bool hal_work_begin(void *ctx, bool (*step)(void *arg), void *arg)
{
    host_t *host = ctx;
    host->work_step = step;
    host->work_arg = arg;
    return true;
}

static void hal_work_wake(void *ctx)
{
    (void)ctx;
}

static void hal_work_end(void *ctx)
{
    ((host_t *)ctx)->work_step = NULL;
}

/* --- the one track of an NSF's made as it plays (make_*) ---------------------- */

static bool hal_make_begin(void *ctx, const uint8_t *file, size_t len, uint8_t song,
                           uint32_t length, uint32_t fade, const char *title)
{
    host_t *host = ctx;
    if (host->answering) {
        abort();                    /* tick's alone */
    }
    if (host->maker == NULL) {
        host->maker = calloc(1, sizeof(*host->maker));
        if (host->maker == NULL) {
            return false;
        }
    }
    host->make_file = file;
    host->make_len = len;
    host->make_song = song;
    host->make_length = length;
    host->make_fade = fade;
    snprintf(host->make_title, sizeof(host->make_title), "%s", title);
    host->make_state = NESP_MAKE_BUSY;
    host->make_begins++;
    return true;
}

static void hal_make_stop(void *ctx)
{
    host_t *host = ctx;
    host->make_state = NESP_MAKE_IDLE;      /* also from a hello, which lets the game go */
    host->make_file = NULL;
    host->make_stops++;
}

static uint8_t hal_make_state(void *ctx)
{
    host_t *host = ctx;
    if (host->make_state == NESP_MAKE_BUSY && !host->make_held) {
        host->make_state = nesp_nsf_maker_begin(host->maker, host->make_file, host->make_len,
                                                host->make_song, host->make_length,
                                                host->make_fade, host->make_title)
                               ? NESP_MAKE_READY : NESP_MAKE_FAILED;
    }
    return host->make_state;
}

static uint32_t hal_make_size(void *ctx)
{
    host_t *host = ctx;
    return host->make_state == NESP_MAKE_READY ? nesp_nsf_maker_size(host->maker) : 0;
}

static size_t hal_make_ready(void *ctx, uint32_t offset, size_t len)
{
    host_t *host = ctx;
    if (host->answering) {
        abort();
    }
    if (host->make_state != NESP_MAKE_READY) {
        return 0;
    }
    size_t ready = nesp_nsf_maker_ready(host->maker, offset, len);
    for (uint32_t made = 0; !host->make_held && (host->make_frames == 0 || made < host->make_frames);
         made++) {
        if (!nesp_nsf_maker_make(host->maker)) {
            break;
        }
        host->made_frames++;
    }
    return ready != 0 ? ready : nesp_nsf_maker_ready(host->maker, offset, len);
}

static size_t hal_make_read(void *ctx, uint32_t offset, uint8_t *out, size_t len)
{
    host_t *host = ctx;
    if (host->answering) {
        abort();
    }
    host->track_reads++;
    if (host->make_state != NESP_MAKE_READY) {
        return 0;
    }
    return nesp_nsf_maker_read(host->maker, offset, out, len);
}

uint32_t host_make_begins(const host_t *host) { return host->make_begins; }
uint32_t host_make_stops(const host_t *host) { return host->make_stops; }
uint8_t host_make_state(const host_t *host) { return host->make_state; }

/* A nesp32 reads its flash here, which takes a while: a service that did so
 * on the way to a reply would be late with it, and that is caught. */
static size_t hal_track_read(void *ctx, uint16_t track, uint32_t offset, uint8_t *out,
                             size_t len)
{
    host_t *host = ctx;
    if (host->answering) {
        abort();
    }
    host->track_reads++;
    if (track < host->track_count && host->tracks[track].maker != NULL) {
        return nesp_nsf_maker_read(host->tracks[track].maker, offset, out, len);
    }
    if (track >= host->track_count || offset >= host->tracks[track].len) {
        return 0;
    }
    if (len > host->tracks[track].len - offset) {
        len = host->tracks[track].len - offset;
    }
    memcpy(out, host->tracks[track].data + offset, len);
    return len;
}

static void hal_show(void *ctx, uint8_t row, const char *text)
{
    host_t *host = ctx;
    if (row < 2) {
        snprintf(host->shown[row], sizeof(host->shown[row]), "%s", text);
    }
}

static uint32_t hal_now_us(void *ctx)
{
    (void)ctx;
    struct timespec now;
    timespec_get(&now, TIME_UTC);
    return (uint32_t)((uint64_t)now.tv_sec * 1000000u + (uint64_t)now.tv_nsec / 1000u);
}

static void hal_watch(void *ctx, const char *text)
{
    host_t *host = ctx;
    snprintf(host->watched, sizeof(host->watched), "%s", text);
    memmove(host->watch_log[1], host->watch_log[0],
            sizeof(host->watch_log) - sizeof(host->watch_log[0]));
    snprintf(host->watch_log[0], sizeof(host->watch_log[0]), "%s", text);
    host->watch_count++;
}

static uint8_t hal_peer_state(void *ctx)
{
    return ((host_t *)ctx)->conn;
}

static uint8_t hal_tcp_state(void *ctx)
{
    return ((host_t *)ctx)->tcp;
}

static bool hal_tcp_open(void *ctx, const char *name, uint16_t port)
{
    host_t *host = ctx;
    if (strlen(name) == 0 || strlen(name) >= sizeof(host->tcp_host) || port == 0) {
        return false;
    }
    snprintf(host->tcp_host, sizeof(host->tcp_host), "%s", name);
    host->tcp_port = port;
    host->tcp_opens++;
    host->tcp = NESP_TCP_CONNECTING;
    host->tcp_out_len = host->tcp_in_len = 0;
    return true;
}

static void hal_tcp_close(void *ctx)
{
    host_t *host = ctx;
    host->tcp = NESP_TCP_NONE;
    host->tcp_out_len = host->tcp_in_len = 0;
}

static size_t hal_tcp_send(void *ctx, const uint8_t *data, size_t len)
{
    host_t *host = ctx;
    if (host->tcp != NESP_TCP_OPEN) {
        return 0;
    }
    if (len > HOST_TCP_MAX - host->tcp_out_len) {
        len = HOST_TCP_MAX - host->tcp_out_len;
    }
    memcpy(host->tcp_out + host->tcp_out_len, data, len);
    host->tcp_out_len += len;
    return len;
}

static size_t hal_tcp_recv(void *ctx, uint8_t *out, size_t max)
{
    host_t *host = ctx;
    if (max > host->tcp_in_len) {
        max = host->tcp_in_len;
    }
    memcpy(out, host->tcp_in, max);
    host->tcp_in_len -= max;
    memmove(host->tcp_in, host->tcp_in + max, host->tcp_in_len);
    return max;
}

static bool hal_ssh_open(void *ctx, const char *name, uint16_t port,
                         const nesp_term_login_t *login)
{
    host_t *host = ctx;
    if (!hal_tcp_open(ctx, name, port)) {
        return false;
    }
    host->ssh_opens++;
    host->ssh_login = *login;
    host->have_ssh_key = false;
    host->ssh_prompt_new = false;
    host->ssh_answers[0] = '\0';
    return true;
}

static bool hal_ssh_key(void *ctx, uint8_t *key)
{
    host_t *host = ctx;
    if (host->have_ssh_key) {
        memcpy(key, host->ssh_key, sizeof(host->ssh_key));
    }
    return host->have_ssh_key;
}

static bool hal_ssh_prompt(void *ctx, char *out, size_t max, bool *echo)
{
    host_t *host = ctx;
    if (!host->ssh_prompt_new) {
        return false;
    }
    host->ssh_prompt_new = false;
    snprintf(out, max, "%s", host->ssh_prompt);
    *echo = host->ssh_prompt_echo;
    return true;
}

static void hal_ssh_answer(void *ctx, const char *answer)
{
    host_t *host = ctx;
    size_t len = strlen(host->ssh_answers);
    snprintf(host->ssh_answers + len, sizeof(host->ssh_answers) - len, "%s\n", answer);
}

static void hal_ssh_resize(void *ctx, uint8_t columns, uint8_t rows)
{
    host_t *host = ctx;
    host->ssh_resizes++;
    host->ssh_columns = columns;
    host->ssh_rows = rows;
}

static bool conn_begin(host_t *host, uint8_t state, uint16_t port)
{
    if (host->conn_refused) {
        return false;
    }
    host->conn = state;
    host->conn_port = port;
    host->conn_out_len = host->conn_in_len = 0;
    return true;
}

static bool hal_peer_listen(void *ctx, uint16_t port)
{
    host_t *host = ctx;
    host->listens++;
    return conn_begin(host, NESP_CONN_LISTENING, port);
}

static bool hal_peer_call(void *ctx, const uint8_t *address, uint16_t port)
{
    host_t *host = ctx;
    host->calls++;
    memcpy(host->conn_target, address, 4);
    return conn_begin(host, NESP_CONN_CALLING, port);
}

static void hal_peer_close(void *ctx)
{
    host_t *host = ctx;
    host->closes++;
    host->conn = NESP_CONN_NONE;
    host->conn_out_len = host->conn_in_len = 0;
}

static size_t hal_peer_send(void *ctx, const uint8_t *data, size_t len)
{
    host_t *host = ctx;
    if (host->conn != NESP_CONN_ANSWERED && host->conn != NESP_CONN_CALLED) {
        return 0;
    }
    if (host->conn_room != 0 && len > host->conn_room) {
        len = host->conn_room;
    }
    if (len > HOST_CONN_MAX - host->conn_out_len) {
        len = HOST_CONN_MAX - host->conn_out_len;
    }
    memcpy(host->conn_out + host->conn_out_len, data, len);
    host->conn_out_len += len;
    return len;
}

static size_t hal_peer_recv(void *ctx, uint8_t *out, size_t max)
{
    host_t *host = ctx;
    if (max > host->conn_in_len) {
        max = host->conn_in_len;
    }
    memcpy(out, host->conn_in, max);
    host->conn_in_len -= max;
    memmove(host->conn_in, host->conn_in + max, host->conn_in_len);
    return max;
}

static uint32_t hal_peer_rtt(void *ctx)
{
    return ((host_t *)ctx)->conn_rtt;
}

static void hal_peer_note(void *ctx, const uint8_t *note)
{
    host_t *host = ctx;
    memcpy(host->note_out, note, NESP_ARQ_NOTE);
    host->notes++;
}

static void hal_peer_noted(void *ctx, uint8_t *note)
{
    memcpy(note, ((host_t *)ctx)->note_in, NESP_ARQ_NOTE);
}

static void hal_peer_spread(void *ctx, uint32_t *counts)
{
    memcpy(counts, ((host_t *)ctx)->spread, sizeof(((host_t *)ctx)->spread));
}

static bool hal_peer_meet(void *ctx, uint16_t port)
{
    host_t *host = ctx;
    host->meets++;
    host->punch_count = 0;
    return conn_begin(host, NESP_CONN_MEETING, port);
}

static uint8_t hal_peer_candidates(void *ctx, nesp_peer_candidate_t *out)
{
    host_t *host = ctx;
    memcpy(out, host->candidates, sizeof(host->candidates[0]) * host->candidate_count);
    return host->candidate_count;
}

static bool hal_peer_punch(void *ctx, bool listen, uint32_t session,
                           const nesp_peer_candidate_t *other, uint8_t count)
{
    host_t *host = ctx;
    if (host->conn != NESP_CONN_MEETING && host->conn != NESP_CONN_MET) {
        return false;
    }
    host->punches++;
    host->punch_listen = listen;
    host->punch_session = session;
    host->punch_count = count < NESP_PEER_CANDIDATES ? count : NESP_PEER_CANDIDATES;
    memcpy(host->punch_other, other, sizeof(other[0]) * host->punch_count);
    host->conn = listen ? NESP_CONN_LISTENING : NESP_CONN_CALLING;
    return true;
}

static void hal_kbd_enable(void *ctx, bool on)
{
    host_t *host = ctx;
    if (on && !host->kbd_on) {
        host->kbd_typed_len = 0;    /* typed while nothing listened */
    }
    host->kbd_on = on;
    if (on) {
        host->kbd_enables++;
    } else {
        host->kbd_disables++;
    }
}

static uint8_t hal_kbd_state(void *ctx, nesp_keyboard_t *paired, uint8_t *found)
{
    host_t *host = ctx;
    *paired = host->kbd_paired;
    *found = host->kbd_state == NESP_KEYBOARD_SCANNED ? host->kbd_found_count : 0;
    return host->kbd_state;
}

static bool hal_kbd_scan(void *ctx)
{
    host_t *host = ctx;
    if (host->kbd_state == NESP_KEYBOARD_PAIRING) {
        return false;
    }
    if (host->kbd_state != NESP_KEYBOARD_SCANNING) {
        host->kbd_state = NESP_KEYBOARD_SCANNING;
        host->kbd_scans++;
    }
    return true;
}

static bool hal_kbd_found(void *ctx, uint8_t index, nesp_keyboard_t *out)
{
    host_t *host = ctx;
    if (host->kbd_state != NESP_KEYBOARD_SCANNED || index >= host->kbd_found_count) {
        return false;
    }
    *out = host->kbd_found[index];
    return true;
}

static bool hal_kbd_pair(void *ctx, uint8_t index)
{
    host_t *host = ctx;
    if (host->kbd_state != NESP_KEYBOARD_SCANNED || index >= host->kbd_found_count) {
        return false;
    }
    host->kbd_state = NESP_KEYBOARD_PAIRING;
    host->kbd_pair_index = index;
    host->kbd_pairs++;
    return true;
}

static void hal_kbd_forget(void *ctx)
{
    host_t *host = ctx;
    memset(&host->kbd_paired, 0, sizeof(host->kbd_paired));
    host->kbd_state = NESP_KEYBOARD_UNPAIRED;
    host->kbd_forgets++;
}

static size_t hal_kbd_read(void *ctx, uint8_t *out, size_t max)
{
    host_t *host = ctx;
    size_t count = host->kbd_typed_len < max ? host->kbd_typed_len : max;
    memcpy(out, host->kbd_typed, count);
    memmove(host->kbd_typed, host->kbd_typed + count, host->kbd_typed_len - count);
    host->kbd_typed_len -= count;
    return count;
}

static int find_file(const host_t *host, const char *name)
{
    for (uint16_t index = 0; index < host->file_count; index++) {
        if (strcmp(host->files[index].name, name) == 0) {
            return index;
        }
    }
    return -1;
}

/* Flash, as with the tracks: never on the way to a reply. */
static size_t hal_file_read(void *ctx, const char *name, uint32_t offset, uint8_t *out,
                            size_t len)
{
    host_t *host = ctx;
    if (host->answering) {
        abort();
    }
    int index = find_file(host, name);
    if (index < 0 || offset >= host->files[index].len) {
        return 0;
    }
    if (len > host->files[index].len - offset) {
        len = host->files[index].len - offset;
    }
    memcpy(out, host->files[index].data + offset, len);
    return len;
}

static bool put_file(host_t *host, const char *name, const uint8_t *data, size_t len,
                     bool append)
{
    if (strlen(name) >= NESP_TAPE_FILE_NAME) {
        return false;
    }
    int index = find_file(host, name);
    if (index < 0) {
        if (host->file_count == HOST_FILES_MAX) {
            return false;
        }
        index = host->file_count++;
        memset(&host->files[index], 0, sizeof(host->files[index]));
        strcpy(host->files[index].name, name);
    }
    size_t kept = append ? host->files[index].len : 0;
    uint8_t *grown = realloc(host->files[index].data, kept + len + 1);
    if (grown == NULL) {
        return false;
    }
    memcpy(grown + kept, data, len);
    host->files[index].data = grown;
    host->files[index].len = kept + len;
    return true;
}

static bool hal_file_write(void *ctx, const char *name, const uint8_t *data, size_t len,
                           bool append)
{
    host_t *host = ctx;
    if (host->answering) {
        abort();
    }
    host->file_writes++;
    return !host->files_failing && put_file(host, name, data, len, append);
}

static bool hal_file_name(void *ctx, uint16_t index, char *out, size_t max)
{
    host_t *host = ctx;
    if (host->answering) {
        abort();
    }
    if (index >= host->file_count || strlen(host->files[index].name) >= max) {
        return false;
    }
    strcpy(out, host->files[index].name);
    return true;
}

static bool hal_airport_last(void *ctx, char *code, int32_t *latitude, int32_t *longitude)
{
    host_t *host = ctx;
    if (host->have_airport) {
        memcpy(code, host->airport, 4);
        *latitude = host->airport_place[0];
        *longitude = host->airport_place[1];
    }
    return host->have_airport;
}

static void hal_airport_keep(void *ctx, const char *code, int32_t latitude, int32_t longitude)
{
    host_t *host = ctx;
    host->have_airport = true;
    memcpy(host->airport, code, 4);
    host->airport_place[0] = latitude;
    host->airport_place[1] = longitude;
    host->airport_keeps++;
}

static bool hal_place_last(void *ctx, nesp_weather_place_t *out)
{
    host_t *host = ctx;
    if (host->have_place) {
        *out = host->place;
    }
    return host->have_place;
}

static bool hal_favorites_last(void *ctx, nesp_bsky_favorites_t *out)
{
    host_t *host = ctx;
    if (host->have_favorites) {
        *out = host->favorites;
    }
    return host->have_favorites;
}

static bool hal_term_settings_last(void *ctx, nesp_term_settings_t *out)
{
    host_t *host = ctx;
    if (host->have_term_settings) {
        *out = host->term_settings;
    }
    return host->have_term_settings;
}

static void hal_term_settings_keep(void *ctx, const nesp_term_settings_t *settings)
{
    host_t *host = ctx;
    host->have_term_settings = true;
    host->term_settings = *settings;
    host->term_settings_keeps++;
}

static void hal_favorites_keep(void *ctx, const nesp_bsky_favorites_t *favorites)
{
    host_t *host = ctx;
    host->have_favorites = true;
    host->favorites = *favorites;
    host->favorites_keeps++;
}

static bool hal_dump_last(void *ctx, nesp_dump_head_t *head, uint8_t *ram)
{
    host_t *host = ctx;
    if (host->have_dump) {
        *head = host->dump_head;
        memcpy(ram, host->dump_ram, sizeof(host->dump_ram));
    }
    return host->have_dump;
}

static void hal_dump_keep(void *ctx, const nesp_dump_head_t *head, const uint8_t *ram)
{
    host_t *host = ctx;
    host->have_dump = true;
    host->dump_head = *head;
    memcpy(host->dump_ram, ram, sizeof(host->dump_ram));
    host->dump_keeps++;
}

static void hal_place_keep(void *ctx, const nesp_weather_place_t *place)
{
    host_t *host = ctx;
    host->have_place = true;
    host->place = *place;
    host->place_keeps++;
}

static bool hal_peer_last(void *ctx, uint8_t *address)
{
    host_t *host = ctx;
    if (host->have_last) {
        memcpy(address, host->last, 4);
    }
    return host->have_last;
}

static void hal_peer_keep(void *ctx, const uint8_t *address)
{
    host_t *host = ctx;
    host->have_last = true;
    memcpy(host->last, address, 4);
    host->keeps++;
}

host_t *host_new(void)
{
    host_t *host = calloc(1, sizeof(*host));
    if (host == NULL) {
        return NULL;
    }
    host->hal.ctx = host;
    host->hal.board = hal_board;
    host->hal.board_name = hal_board_name;
    host->hal.battery = hal_battery;
    host->hal.drive = hal_drive;
    host->hal.screen = hal_screen;
    host->hal.time = hal_time;
    host->hal.wifi = hal_wifi;
    host->hal.scan_start = hal_scan_start;
    host->hal.scan_state = hal_scan_state;
    host->hal.scan_result = hal_scan_result;
    host->hal.join = hal_join;
    host->hal.forget = hal_forget;
    host->hal.app = hal_app;
    host->hal.fetch = hal_fetch;
    host->hal.fetch_stop = hal_fetch_stop;
    host->hal.alloc = hal_alloc;
    host->hal.release = hal_release;
    host->hal.lock = hal_lock;
    host->hal.unlock = hal_unlock;
    host->hal.line_rate = hal_line_rate;
    host->hal.line_write = hal_line_write;
    host->hal.line_idle = hal_line_idle;
    host->hal.tracks = hal_tracks;
    host->hal.track_size = hal_track_size;
    host->hal.track_read = hal_track_read;
    host->hal.track_ready = hal_track_ready;
    host->hal.track_name = hal_track_name;
    host->hal.work_begin = hal_work_begin;
    host->hal.work_wake = hal_work_wake;
    host->hal.work_end = hal_work_end;
    host->hal.make_begin = hal_make_begin;
    host->hal.make_stop = hal_make_stop;
    host->hal.make_state = hal_make_state;
    host->hal.make_size = hal_make_size;
    host->hal.make_ready = hal_make_ready;
    host->hal.make_read = hal_make_read;
    host->hal.show = hal_show;
    host->hal.watch = hal_watch;
    host->hal.now_us = hal_now_us;
    host->hal.peer_state = hal_peer_state;
    host->hal.peer_listen = hal_peer_listen;
    host->hal.peer_call = hal_peer_call;
    host->hal.peer_close = hal_peer_close;
    host->hal.peer_send = hal_peer_send;
    host->hal.peer_recv = hal_peer_recv;
    host->hal.peer_last = hal_peer_last;
    host->hal.peer_keep = hal_peer_keep;
    host->hal.airport_last = hal_airport_last;
    host->hal.airport_keep = hal_airport_keep;
    host->hal.place_last = hal_place_last;
    host->hal.place_keep = hal_place_keep;
    host->hal.favorites_last = hal_favorites_last;
    host->hal.favorites_keep = hal_favorites_keep;
    host->hal.term_settings_last = hal_term_settings_last;
    host->hal.term_settings_keep = hal_term_settings_keep;
    host->hal.dump_last = hal_dump_last;
    host->hal.dump_keep = hal_dump_keep;
    host->hal.peer_rtt = hal_peer_rtt;
    host->hal.peer_note = hal_peer_note;
    host->hal.peer_noted = hal_peer_noted;
    host->hal.peer_spread = hal_peer_spread;
    host->hal.peer_meet = hal_peer_meet;
    host->hal.peer_candidates = hal_peer_candidates;
    host->hal.peer_punch = hal_peer_punch;
    host->hal.tcp_state = hal_tcp_state;
    host->hal.tcp_open = hal_tcp_open;
    host->hal.tcp_close = hal_tcp_close;
    host->hal.tcp_send = hal_tcp_send;
    host->hal.tcp_recv = hal_tcp_recv;
    host->hal.ssh_open = hal_ssh_open;
    host->hal.ssh_key = hal_ssh_key;
    host->hal.ssh_resize = hal_ssh_resize;
    host->hal.ssh_prompt = hal_ssh_prompt;
    host->hal.ssh_answer = hal_ssh_answer;
    host->hal.kbd_enable = hal_kbd_enable;
    host->hal.kbd_state = hal_kbd_state;
    host->hal.kbd_scan = hal_kbd_scan;
    host->hal.kbd_found = hal_kbd_found;
    host->hal.kbd_pair = hal_kbd_pair;
    host->hal.kbd_forget = hal_kbd_forget;
    host->hal.kbd_read = hal_kbd_read;
    host->hal.file_read = hal_file_read;
    host->hal.file_write = hal_file_write;
    host->hal.file_name = hal_file_name;
    host->battery = 0xFF;
    host->drive = NESP_DRIVE_OFF;
    host->screen = NESP_SCREEN_FLIPPED;     /* as the firmware is built */
    host->kbd_state = NESP_KEYBOARD_UNPAIRED;
    nesp_stick_init(&host->stick, &host->hal);
    return host;
}

void host_free(host_t *host)
{
    /* As a Stick switched off: whatever its services hold goes with it. */
    uint8_t none[1] = {0};
    nesp_link_hello(&host->stick.link, none, 0, NESP_REPLY_MIN, none);
    for (uint16_t index = 0; index < host->track_count; index++) {
        free(host->tracks[index].data);
        free(host->tracks[index].maker);
    }
    nesp_zophar_free(&host->zophar);
    free(host->maker);
    for (uint16_t index = 0; index < host->file_count; index++) {
        free(host->files[index].data);
    }
    free(host);
}

/* out must hold NESP_FRAME_MAX bytes. */
size_t host_feed(host_t *host, const uint8_t *data, size_t len, uint8_t *out)
{
    host->answering = true;
    size_t sent = nesp_stick_feed(&host->stick, data, len, out);
    host->answering = false;
    return sent;
}

/* The line went quiet for NESP_LINK_GAP_US before what is fed next. True
 * if the console's clock was changed for the other there. */
bool host_gap(host_t *host)
{
    return nesp_link_gap(&host->stick.link);
}

/* The console's clock (NESP_REGION_*), and whether a request has been good
 * at it; and the one to start at, as the firmware's kept one is. */
uint8_t host_region(const host_t *host)
{
    return host->stick.link.region;
}

bool host_settled(const host_t *host)
{
    return host->stick.link.settled;
}

void host_set_region(host_t *host, uint8_t region)
{
    nesp_link_set_region(&host->stick.link, region);
}

/* The clock, in milliseconds: what the services do between requests. */
bool host_tick(host_t *host, uint32_t now_ms)
{
    bool soon = nesp_stick_tick(&host->stick, now_ms);
    while (host->work_step != NULL && !host->work_held && host->work_step(host->work_arg)) {
    }
    return soon;
}

/* The other task does nothing for a while, or goes on. */
void host_work_hold(host_t *host, bool held) { host->work_held = held; }

/* What the last track's file is called. */
void host_track_name(host_t *host, const char *name)
{
    snprintf(host->tracks[host->track_count - 1].name, sizeof(host->tracks[0].name), "%s", name);
}

void host_event(host_t *host, uint8_t code, uint8_t arg)
{
    nesp_stick_event(&host->stick, code, arg);
}

void host_note_turnaround(host_t *host, uint32_t microseconds)
{
    nesp_link_note_turnaround(&host->stick.link, microseconds);
}

/* --- what the stand-in hardware says --------------------------------------- */

void host_set_wifi(host_t *host, uint8_t state, uint8_t why, int8_t rssi,
                   const uint8_t *address)
{
    host->wifi.state = state;
    host->wifi.why = why;
    host->wifi.rssi = rssi;
    memcpy(host->wifi.address, address, 4);
}

void host_set_saved(host_t *host, const char *name, uint8_t name_len)
{
    host->wifi.name_len = name_len;
    memcpy(host->wifi.name, name, name_len);
}

void host_set_battery(host_t *host, uint8_t percent)
{
    host->battery = percent;
}

void host_set_drive(host_t *host, uint8_t state)
{
    host->drive = state;
}

uint8_t host_drive(const host_t *host) { return host->drive; }
uint32_t host_drive_stops(const host_t *host) { return host->drive_stops; }

void host_set_screen(host_t *host, uint8_t state)
{
    host->screen = state;
}

uint8_t host_screen(const host_t *host) { return host->screen; }

void host_set_time(host_t *host, bool known, uint32_t seconds)
{
    host->time_known = known;
    host->seconds = seconds;
}

void host_scan_clear(host_t *host)
{
    host->scan_count = 0;
}

bool host_scan_add(host_t *host, const char *name, uint8_t name_len, int8_t rssi,
                   uint8_t auth, uint8_t channel)
{
    if (host->scan_count == NESP_SCAN_MAX || name_len > NESP_NAME_MAX) {
        return false;
    }
    nesp_network_t *network = &host->networks[host->scan_count++];
    memset(network, 0, sizeof(*network));
    network->rssi = rssi;
    network->auth = auth;
    network->channel = channel;
    network->name_len = name_len;
    memcpy(network->name, name, name_len);
    return true;
}

void host_scan_finish(host_t *host, uint8_t state)
{
    host->scan_state = state;
}

/* The keyboard, as the caller would have it. */

/* A board with no Bluetooth: KBD's hooks are not there. */
void host_kbd_absent(host_t *host)
{
    host->hal.kbd_enable = NULL;
    host->hal.kbd_state = NULL;
    host->hal.kbd_scan = NULL;
    host->hal.kbd_found = NULL;
    host->hal.kbd_pair = NULL;
    host->hal.kbd_forget = NULL;
    host->hal.kbd_read = NULL;
}

void host_kbd_set_state(host_t *host, uint8_t state)
{
    host->kbd_state = state;
}

uint8_t host_kbd_state(const host_t *host) { return host->kbd_state; }

bool host_kbd_set_paired(host_t *host, const char *name, uint8_t name_len)
{
    if (name_len > NESP_KBD_NAME_MAX) {
        return false;
    }
    memset(&host->kbd_paired, 0, sizeof(host->kbd_paired));
    host->kbd_paired.name_len = name_len;
    memcpy(host->kbd_paired.name, name, name_len);
    return true;
}

void host_kbd_found_clear(host_t *host)
{
    host->kbd_found_count = 0;
}

bool host_kbd_found_add(host_t *host, const char *name, uint8_t name_len, int8_t rssi)
{
    if (host->kbd_found_count == NESP_KBD_FOUND_MAX || name_len > NESP_KBD_NAME_MAX) {
        return false;
    }
    nesp_keyboard_t *keyboard = &host->kbd_found[host->kbd_found_count++];
    memset(keyboard, 0, sizeof(*keyboard));
    keyboard->rssi = rssi;
    keyboard->name_len = name_len;
    memcpy(keyboard->name, name, name_len);
    return true;
}

/* Keys typed on it, after any not yet read. False: no room for them. */
bool host_kbd_type(host_t *host, const uint8_t *keys, size_t len)
{
    if (host->kbd_typed_len + len > HOST_TYPED_MAX) {
        return false;
    }
    memcpy(host->kbd_typed + host->kbd_typed_len, keys, len);
    host->kbd_typed_len += len;
    return true;
}

bool host_kbd_on(const host_t *host) { return host->kbd_on; }
uint32_t host_kbd_enables(const host_t *host) { return host->kbd_enables; }
uint32_t host_kbd_disables(const host_t *host) { return host->kbd_disables; }
uint32_t host_kbd_scans(const host_t *host) { return host->kbd_scans; }
uint32_t host_kbd_pairs(const host_t *host) { return host->kbd_pairs; }
uint8_t host_kbd_pair_index(const host_t *host) { return host->kbd_pair_index; }
uint32_t host_kbd_forgets(const host_t *host) { return host->kbd_forgets; }
size_t host_kbd_unread(const host_t *host) { return host->kbd_typed_len; }

/* TERM: characters for the terminal, as a connection would bring them, and
 * the rate its demo types at from the next hello (0: none). */
size_t host_term_feed(host_t *host, const uint8_t *data, size_t len)
{
    return nesp_term_feed(&host->stick.term, data, len);
}

void host_term_emulation(host_t *host, uint8_t emulation)
{
    host->stick.term.emulation = emulation;
    if (host->stick.term.screen != NULL) {
        host->stick.term.screen->emulation = emulation;
    }
}

/* The terminal's screen: its 25 lines of cells, and the cursor's row and
 * column, the character set (1 lower case) and whether reversed. False: no
 * screen yet. */
bool host_term_screen(host_t *host, uint8_t *cells, uint8_t *state)
{
    const nesp_term_screen_t *screen = host->stick.term.screen;
    if (screen == NULL) {
        return false;
    }
    for (unsigned row = 0; row < NESP_TERM_ROWS; row++) {
        memcpy(cells + row * NESP_TERM_COLUMNS,
               screen->cells[(screen->top + row) % NESP_TERM_LINES], NESP_TERM_COLUMNS);
    }
    state[0] = screen->row;
    state[1] = screen->column;
    state[2] = screen->lower;
    state[3] = screen->reversed;
    return true;
}

bool host_term_connect(host_t *host, const char *name, uint16_t port, uint8_t protocol)
{
    return nesp_term_connect(&host->stick.term, name, port, protocol);
}

bool host_term_connect_ssh(host_t *host, const char *name, uint16_t port, const char *user,
                           const uint8_t *key)
{
    return nesp_term_connect_ssh(&host->stick.term, name, port, user, key);
}

/* SSH on this board or not (a board without: the hal's ssh_* NULL). */
void host_ssh_able(host_t *host, bool able)
{
    host->hal.ssh_open = able ? hal_ssh_open : NULL;
    host->hal.ssh_key = able ? hal_ssh_key : NULL;
    host->hal.ssh_resize = able ? hal_ssh_resize : NULL;
    host->hal.ssh_prompt = able ? hal_ssh_prompt : NULL;
    host->hal.ssh_answer = able ? hal_ssh_answer : NULL;
}

/* A prompt of the server's, as the session would have it asked. */
void host_ssh_ask(host_t *host, const char *prompt, bool echo)
{
    snprintf(host->ssh_prompt, sizeof(host->ssh_prompt), "%s", prompt);
    host->ssh_prompt_echo = echo;
    host->ssh_prompt_new = true;
}

/* The answers given since the open, a line each. */
size_t host_ssh_answers(const host_t *host, char *out, size_t max)
{
    snprintf(out, max, "%s", host->ssh_answers);
    return strlen(out);
}

uint32_t host_ssh_opens(const host_t *host) { return host->ssh_opens; }

/* The last login asked for, as its bytes (nesp_term_login_t: all bytes,
 * no padding). */
size_t host_ssh_login(const host_t *host, uint8_t *out, size_t max)
{
    size_t size = sizeof(host->ssh_login);
    if (max < size) {
        return 0;
    }
    memcpy(out, &host->ssh_login, size);
    return size;
}

/* The server's key, as the session has it (NULL: none yet). */
void host_ssh_set_key(host_t *host, const uint8_t *key)
{
    host->have_ssh_key = key != NULL;
    if (key != NULL) {
        memcpy(host->ssh_key, key, sizeof(host->ssh_key));
    }
}

/* Resizes asked for, and the last one's size. */
uint32_t host_ssh_resizes(const host_t *host, uint8_t *columns, uint8_t *rows)
{
    *columns = host->ssh_columns;
    *rows = host->ssh_rows;
    return host->ssh_resizes;
}

void host_term_hang_up(host_t *host)
{
    nesp_term_hang_up(&host->stick.term);
}

uint8_t host_term_link(const host_t *host)
{
    return host->stick.term.link;
}

/* The terminal's screen's colours: each cell's, a C64's 0 to 15, its 25
 * lines of 40. False: no screen yet. */
/* TERM's slowest of each part of its work since the last call, in
 * microseconds of this computer's (term.c's TIME_*), up to `most` of them,
 * and those cleared: how many there are. */
size_t host_term_slowest(host_t *host, uint32_t *out, size_t most)
{
    size_t count = NESP_TERM_TIMES < most ? NESP_TERM_TIMES : most;
    memcpy(out, host->stick.term.slowest, count * sizeof(*out));
    memset(host->stick.term.slowest, 0, sizeof(host->stick.term.slowest));
    return count;
}

bool host_term_colours(host_t *host, uint8_t *colours)
{
    const nesp_term_screen_t *screen = host->stick.term.screen;
    if (screen == NULL) {
        return false;
    }
    for (unsigned row = 0; row < NESP_TERM_ROWS; row++) {
        memcpy(colours + row * NESP_TERM_COLUMNS,
               screen->colours[(screen->top + row) % NESP_TERM_LINES], NESP_TERM_COLUMNS);
    }
    return true;
}

/* The terminal's 25 lines at their full width (NESP_TERM_WIDTH_MAX): cells
 * and colours, each 25 rows of 80; and the cursor's row and column, and
 * whether a character waits in the last column for the next to wrap. */
bool host_term_wide(host_t *host, uint8_t *cells, uint8_t *colours, uint8_t *state)
{
    const nesp_term_screen_t *screen = host->stick.term.screen;
    if (screen == NULL) {
        return false;
    }
    for (unsigned row = 0; row < NESP_TERM_ROWS; row++) {
        unsigned line = (screen->top + row) % NESP_TERM_LINES;
        memcpy(cells + row * NESP_TERM_WIDTH_MAX, screen->cells[line], NESP_TERM_WIDTH_MAX);
        memcpy(colours + row * NESP_TERM_WIDTH_MAX, screen->colours[line], NESP_TERM_WIDTH_MAX);
    }
    state[0] = screen->row;
    state[1] = screen->column;
    state[2] = screen->wrap_waits;
    return true;
}

uint8_t host_term_petscii_key(uint8_t key, bool ctrl, bool alt)
{
    return nesp_term_petscii_key(key, ctrl, alt);
}

void host_term_demo(host_t *host, uint16_t rate)
{
    host->stick.term.demo_first = rate;
    host->stick.term.demo_rate = rate;
    host->stick.term.demo_started = false;
}

/* A firmware from before a service: it is not there to be asked for. */
void host_drop_service(host_t *host, uint8_t id)
{
    nesp_link_t *link = &host->stick.link;
    for (uint8_t index = 0; index < link->count; index++) {
        if (link->slots[index].service->id == id) {
            memmove(&link->slots[index], &link->slots[index + 1],
                    (link->count - index - 1u) * sizeof(link->slots[0]));
            link->count--;
            return;
        }
    }
}

void host_files_absent(host_t *host)
{
    host->hal.file_read = NULL;
    host->hal.file_write = NULL;
    host->hal.file_name = NULL;
}

bool host_file_put(host_t *host, const char *name, const uint8_t *data, size_t len)
{
    return put_file(host, name, data, len, false);
}

/* A file's length, or -1 if there is none of that name. */
long host_file_size(const host_t *host, const char *name)
{
    int index = find_file(host, name);
    return index < 0 ? -1 : (long)host->files[index].len;
}

size_t host_file_get(const host_t *host, const char *name, uint8_t *out, size_t max)
{
    int index = find_file(host, name);
    if (index < 0) {
        return 0;
    }
    size_t len = host->files[index].len < max ? host->files[index].len : max;
    memcpy(out, host->files[index].data, len);
    return len;
}

uint16_t host_file_count(const host_t *host) { return host->file_count; }

/* The index-th file's name into out, NESP_TAPE_FILE_NAME bytes. */
void host_file_name(const host_t *host, uint16_t index, char *out)
{
    out[0] = 0;
    if (index < host->file_count) {
        strcpy(out, host->files[index].name);
    }
}

uint32_t host_file_writes(const host_t *host) { return host->file_writes; }
void host_files_fail(host_t *host, bool failing) { host->files_failing = failing; }

void host_set_line(host_t *host, void (*rate)(uint8_t), size_t (*write)(const uint8_t *, size_t),
                   bool (*idle)(void))
{
    host->line_rate = rate;
    host->line_write = write;
    host->line_idle = idle;
}

/* A file on the nesp32, after the ones already there. Asked for by a
 * service only at its next hello. */
bool host_track_add(host_t *host, const uint8_t *data, size_t len)
{
    if (host->track_count == HOST_TRACKS_MAX) {
        return false;
    }
    uint8_t *copy = malloc(len != 0 ? len : 1);
    memcpy(copy, data, len);
    host->tracks[host->track_count].data = copy;
    host->tracks[host->track_count].len = len;
    host->track_count++;
    return true;
}

/* A track of an NSF's, after those already there: a song of the file, of
 * this length and fade in frames, made as it plays. False if it cannot be
 * played (the reason in why) or there is no room for it. */
bool host_track_add_nsf(host_t *host, const uint8_t *data, size_t len, uint8_t song,
                        uint32_t length, uint32_t fade, const char *title, uint8_t *why)
{
    *why = NESP_NSF_OK;
    if (host->track_count == HOST_TRACKS_MAX) {
        return false;
    }
    uint8_t *copy = malloc(len != 0 ? len : 1);
    nesp_nsf_maker_t *maker = calloc(1, sizeof(*maker));
    if (copy == NULL || maker == NULL) {
        free(copy);
        free(maker);
        return false;
    }
    memcpy(copy, data, len);
    if (!nesp_nsf_maker_begin(maker, copy, len, song, length, fade, title)) {
        *why = maker->nsf.why;
        free(copy);
        free(maker);
        return false;
    }
    host->tracks[host->track_count].data = copy;
    host->tracks[host->track_count].len = len;
    host->tracks[host->track_count].maker = maker;
    host->track_count++;
    return true;
}

/* How the tracks of NSFs are made: `frames` at each look (0, as many as
 * there is room for), or, held, none. Returns the frames made so far. */
uint32_t host_make_frames(host_t *host, uint32_t frames, bool held)
{
    host->make_frames = frames;
    host->make_held = held;
    return host->made_frames;
}

/* A file that has gone bad since it was listed: it reads as this much. */
void host_track_cut(host_t *host, uint16_t track, size_t len)
{
    if (track < host->track_count && len < host->tracks[track].len) {
        host->tracks[track].len = len;
    }
}

/* What a nesp32 would have in a file of settings, if it had one. */
void host_juke_set(host_t *host, uint8_t loops, bool repeat)
{
    host->stick.juke.loops = loops;
    host->stick.juke.repeat = repeat;
}

/* --- the connection to another nesp32: the caller is the network -------------- */

uint8_t host_conn(const host_t *host) { return host->conn; }
uint16_t host_conn_port(const host_t *host) { return host->conn_port; }
void host_conn_target(const host_t *host, uint8_t *out) { memcpy(out, host->conn_target, 4); }
void host_conn_set(host_t *host, uint8_t state) { host->conn = state; }
void host_conn_refuse(host_t *host, bool refused) { host->conn_refused = refused; }
void host_conn_room(host_t *host, size_t bytes) { host->conn_room = bytes; }
uint32_t host_listens(const host_t *host) { return host->listens; }
uint32_t host_calls(const host_t *host) { return host->calls; }
uint32_t host_closes(const host_t *host) { return host->closes; }
uint32_t host_keeps(const host_t *host) { return host->keeps; }
uint32_t host_meets(const host_t *host) { return host->meets; }
uint32_t host_punches(const host_t *host) { return host->punches; }

/* The socket's addresses, as 6 bytes each: the address, and the port high
 * byte first. */
void host_set_candidates(host_t *host, const uint8_t *data, uint8_t count)
{
    host->candidate_count = count < NESP_PEER_CANDIDATES ? count : NESP_PEER_CANDIDATES;
    for (uint8_t index = 0; index < host->candidate_count; index++) {
        memcpy(host->candidates[index].address, data + 6 * index, 4);
        host->candidates[index].port = (uint16_t)(data[6 * index + 4] << 8 | data[6 * index + 5]);
    }
}

/* What the nesp32 was told of the other, likewise; how many addresses. */
uint8_t host_punch(const host_t *host, uint8_t *out, bool *listen, uint32_t *session)
{
    for (uint8_t index = 0; index < host->punch_count; index++) {
        memcpy(out + 6 * index, host->punch_other[index].address, 4);
        out[6 * index + 4] = (uint8_t)(host->punch_other[index].port >> 8);
        out[6 * index + 5] = (uint8_t)host->punch_other[index].port;
    }
    *listen = host->punch_listen;
    *session = host->punch_session;
    return host->punch_count;
}

/* Where PEER asks for rooms, in place of the real rendezvous. */
void host_set_rendezvous(host_t *host, const char *url)
{
    snprintf(host->rendezvous, sizeof(host->rendezvous), "%s", url);
    host->stick.peer.rendezvous = host->rendezvous;
}

/* What the nesp32 has sent to the other, and not yet been taken. */
size_t host_conn_take(host_t *host, uint8_t *out, size_t max)
{
    if (max > host->conn_out_len) {
        max = host->conn_out_len;
    }
    memcpy(out, host->conn_out, max);
    host->conn_out_len -= max;
    memmove(host->conn_out, host->conn_out + max, host->conn_out_len);
    return max;
}

/* The TCP connection: how it stands (NESP_TCP_*), set by the caller as
 * the network would; where the last open asked for, and how many opens. */
uint8_t host_tcp(const host_t *host) { return host->tcp; }
void host_tcp_set(host_t *host, uint8_t state) { host->tcp = state; }
uint16_t host_tcp_target(const host_t *host, char *name, size_t max)
{
    snprintf(name, max, "%s", host->tcp_host);
    return host->tcp_port;
}
uint32_t host_tcp_opens(const host_t *host) { return host->tcp_opens; }

/* What the nesp32 has sent to the server, and not yet been taken. */
size_t host_tcp_take(host_t *host, uint8_t *out, size_t max)
{
    if (max > host->tcp_out_len) {
        max = host->tcp_out_len;
    }
    memcpy(out, host->tcp_out, max);
    host->tcp_out_len -= max;
    memmove(host->tcp_out, host->tcp_out + max, host->tcp_out_len);
    return max;
}

/* Bytes from the server. Returns how many there was room for: the rest
 * waits at the server, as TCP's window holds it. */
size_t host_tcp_give(host_t *host, const uint8_t *data, size_t len)
{
    if (len > HOST_TCP_MAX - host->tcp_in_len) {
        len = HOST_TCP_MAX - host->tcp_in_len;
    }
    memcpy(host->tcp_in + host->tcp_in_len, data, len);
    host->tcp_in_len += len;
    return len;
}

/* Bytes from the other nesp32. Returns how many there was room for. */
size_t host_conn_give(host_t *host, const uint8_t *data, size_t len)
{
    if (len > HOST_CONN_MAX - host->conn_in_len) {
        len = HOST_CONN_MAX - host->conn_in_len;
    }
    memcpy(host->conn_in + host->conn_in_len, data, len);
    host->conn_in_len += len;
    return len;
}

/* The airport a nesp32 has kept from before it was switched on, if any. */
void host_set_airport(host_t *host, const char *code, int32_t latitude, int32_t longitude)
{
    host->have_airport = code != NULL;
    if (code != NULL) {
        memcpy(host->airport, code, 4);
        host->airport_place[0] = latitude;
        host->airport_place[1] = longitude;
    }
}

bool host_airport(const host_t *host, char *code, int32_t *place)
{
    memcpy(code, host->airport, 4);
    place[0] = host->airport_place[0];
    place[1] = host->airport_place[1];
    return host->have_airport;
}

uint32_t host_airport_keeps(const host_t *host) { return host->airport_keeps; }

/* The place a nesp32 has kept from before it was switched on, if any, as
 * WEATHER keeps one (nesp_weather_place_t, whole). */
void host_set_place(host_t *host, const nesp_weather_place_t *place)
{
    host->have_place = place != NULL;
    if (place != NULL) {
        host->place = *place;
    }
}

bool host_place(const host_t *host, nesp_weather_place_t *out)
{
    *out = host->place;
    return host->have_place;
}

size_t host_place_size(void) { return sizeof(nesp_weather_place_t); }

uint32_t host_place_keeps(const host_t *host) { return host->place_keeps; }

/* The last DUMP as the flash keeps it. False: none. */
bool host_kept_dump(const host_t *host, uint32_t *count, uint32_t *tick, char *app,
                    uint8_t *app_version, char *firmware, uint8_t *ram)
{
    if (!host->have_dump) {
        return false;
    }
    *count = host->dump_head.count;
    *tick = host->dump_head.tick;
    memcpy(app, host->dump_head.app, sizeof(host->dump_head.app));
    *app_version = host->dump_head.app_version;
    memcpy(firmware, host->dump_head.firmware, sizeof(host->dump_head.firmware));
    memcpy(ram, host->dump_ram, sizeof(host->dump_ram));
    return true;
}

/* One in the flash already, as from before a power-off: before the first tick. */
void host_set_kept_dump(host_t *host, uint32_t count, uint32_t tick, const char *app,
                        uint8_t app_version, const char *firmware, const uint8_t *ram)
{
    memset(&host->dump_head, 0, sizeof(host->dump_head));
    host->dump_head.count = count;
    host->dump_head.tick = tick;
    memcpy(host->dump_head.app, app, sizeof(host->dump_head.app));
    host->dump_head.app_version = app_version;
    snprintf(host->dump_head.firmware, sizeof(host->dump_head.firmware), "%s", firmware);
    memcpy(host->dump_ram, ram, sizeof(host->dump_ram));
    host->have_dump = true;
}

uint32_t host_dump_keeps(const host_t *host) { return host->dump_keeps; }

/* BSKY's favorites, as a nesp32 has kept them from before it was switched
 * on: count handles of NESP_BSKY_HANDLE_MAX bytes each, or NULL for none. */
void host_set_favorites(host_t *host, const char *handles, uint8_t count)
{
    host->have_favorites = handles != NULL;
    memset(&host->favorites, 0, sizeof(host->favorites));
    if (handles != NULL) {
        host->favorites.count = count;
        memcpy(host->favorites.handles, handles, (size_t)count * NESP_BSKY_HANDLE_MAX);
    }
}

/* The ones kept now, likewise; the count, or -1 for none. */
int host_favorites(const host_t *host, char *handles)
{
    if (!host->have_favorites) {
        return -1;
    }
    memcpy(handles, host->favorites.handles, sizeof(host->favorites.handles));
    return host->favorites.count;
}

uint32_t host_favorites_keeps(const host_t *host) { return host->favorites_keeps; }

/* TERM's settings: how many times kept; and a copy of those kept put in
 * the place of another nesp32's, as if this one had been switched off and
 * on with them (false: none kept). */
uint32_t host_term_settings_keeps(const host_t *host) { return host->term_settings_keeps; }

/* The settings kept, as their bytes (the firmware's struct): how many, or
 * -1 if none are kept. And their place taken by bytes kept before; any
 * other length, none. */
int host_term_settings_get(const host_t *host, uint8_t *out, size_t max)
{
    if (!host->have_term_settings || max < sizeof(host->term_settings)) {
        return -1;
    }
    memcpy(out, &host->term_settings, sizeof(host->term_settings));
    return (int)sizeof(host->term_settings);
}

void host_term_settings_set(host_t *host, const uint8_t *data, size_t len)
{
    host->have_term_settings = len == sizeof(host->term_settings);
    if (host->have_term_settings) {
        memcpy(&host->term_settings, data, len);
    }
}
bool host_term_settings_copy(const host_t *from, host_t *to)
{
    if (!from->have_term_settings) {
        return false;
    }
    to->have_term_settings = true;
    to->term_settings = from->term_settings;
    return true;
}

/* Whether TERM's settings screen opens at a hello (as it does on a board),
 * and whether it shows. */
void host_term_settings_first(host_t *host, bool first) { host->stick.term.menu_first = first; }
bool host_term_menu_on(const host_t *host)
{
    return host->stick.term.screen != NULL && host->stick.term.screen->menu_on;
}

/* The address a nesp32 has kept from before it was switched on, if any. */
void host_set_last(host_t *host, const uint8_t *address)
{
    host->have_last = address != NULL;
    if (address != NULL) {
        memcpy(host->last, address, 4);
    }
}

bool host_last(const host_t *host, uint8_t *out)
{
    memcpy(out, host->last, 4);
    return host->have_last;
}

void host_conn_rtt(host_t *host, uint32_t microseconds) { host->conn_rtt = microseconds; }
/* A measurement of the network's time, there and back, `times` over. */
void host_conn_took(host_t *host, uint32_t microseconds, uint32_t times)
{
    uint32_t ticks = nesp_arq_ticks(microseconds);
    host->spread[(ticks > NESP_ARQ_NEEDS ? NESP_ARQ_NEEDS : ticks) - 1] += times;
}
uint32_t host_notes(const host_t *host) { return host->notes; }
void host_note_take(const host_t *host, uint8_t *out) { memcpy(out, host->note_out, NESP_ARQ_NOTE); }
void host_note_give(host_t *host, const uint8_t *note) { memcpy(host->note_in, note, NESP_ARQ_NOTE); }

/* --- the stream over datagrams, on its own (arq.c) ------------------------------ */

nesp_arq_t *host_arq_new(uint32_t session)
{
    nesp_arq_t *arq = malloc(sizeof(*arq));
    if (arq != NULL) {
        nesp_arq_open(arq, session);
    }
    return arq;
}

void host_arq_free(nesp_arq_t *arq) { free(arq); }
size_t host_arq_write(nesp_arq_t *arq, const uint8_t *data, size_t len)
{
    return nesp_arq_write(arq, data, len);
}
size_t host_arq_read(nesp_arq_t *arq, uint8_t *out, size_t max)
{
    return nesp_arq_read(arq, out, max);
}
bool host_arq_due(const nesp_arq_t *arq, uint32_t now) { return nesp_arq_due(arq, now); }
size_t host_arq_packet(nesp_arq_t *arq, uint8_t kind, uint32_t now, uint8_t *out)
{
    return nesp_arq_packet(arq, kind, now, out);
}
int host_arq_take(nesp_arq_t *arq, uint32_t now, const uint8_t *data, size_t len)
{
    return nesp_arq_take(arq, now, data, len);
}
uint32_t host_arq_rtt(const nesp_arq_t *arq) { return arq->rtt; }
uint32_t host_arq_rtt_last(const nesp_arq_t *arq) { return arq->rtt_last; }
uint32_t host_arq_rtt_least(const nesp_arq_t *arq) { return arq->rtt_least; }
uint16_t host_arq_unsaid(const nesp_arq_t *arq) { return arq->out_len; }
uint32_t host_arq_last_at(const nesp_arq_t *arq) { return arq->last_at; }
uint32_t host_arq_rtt_count(const nesp_arq_t *arq) { return arq->rtt_count; }
void host_arq_note(nesp_arq_t *arq, const uint8_t *note) { memcpy(arq->note_out, note, NESP_ARQ_NOTE); }
void host_arq_noted(const nesp_arq_t *arq, uint8_t *out) { memcpy(out, arq->note_in, NESP_ARQ_NOTE); }

uint32_t host_peer_requests(const host_t *host) { return host->stick.peer.requests; }
/* The console's RAM as the last DUMP left it. */
void host_peer_dump(const host_t *host, uint8_t *out)
{
    memcpy(out, host->stick.peer.dump, sizeof(host->stick.peer.dump));
}
uint32_t host_peer_repeats(const host_t *host) { return host->stick.peer.repeats; }
uint8_t host_peer_lobby(const host_t *host) { return host->stick.peer.lobby; }

/* --- what happened ---------------------------------------------------------- */

uint32_t host_track_reads(const host_t *host) { return host->track_reads; }
const char *host_shown(const host_t *host, uint8_t row) { return host->shown[row & 1]; }
uint16_t host_juke_index(const host_t *host) { return host->stick.juke.index; }
uint32_t host_juke_resent(const host_t *host) { return host->stick.juke.resent; }
uint32_t host_juke_underruns(const host_t *host) { return host->stick.juke.underruns; }
uint8_t host_raw_state(const host_t *host) { return host->stick.raw.state; }
uint32_t host_tuner_held(const host_t *host) { return host->stick.tuner.held; }
uint32_t host_tuner_dropped(const host_t *host) { return host->stick.tuner.dropped; }
uint32_t host_tuner_dry(const host_t *host) { return host->stick.tuner.dry; }
const char *host_watched(const host_t *host) { return host->watched; }
uint32_t host_watch_count(const host_t *host) { return host->watch_count; }
/* The line said `back` lines before the last (0: the last); "" if none. */
const char *host_watched_back(const host_t *host, uint32_t back)
{
    return back < HOST_WATCH_LOG && back < host->watch_count ? host->watch_log[back] : "";
}
uint32_t host_tuner_page(const host_t *host) { return host->stick.tuner.page_title; }

/* A page that is waiting may go now, where a station waits a couple of
 * seconds from the last: for a test with a console that takes a minute to
 * play a second. */
void host_tuner_turn(host_t *host)
{
    host->stick.tuner.chan_turn = host->stick.tuner.chan_sent;
}

uint8_t host_scan_state(const host_t *host) { return host->scan_state; }
uint32_t host_scans(const host_t *host) { return host->scans; }
uint32_t host_joins(const host_t *host) { return host->joins; }
uint32_t host_forgets(const host_t *host) { return host->forgets; }
uint32_t host_hellos(const host_t *host) { return host->hellos; }
uint8_t host_wifi_state(const host_t *host) { return host->wifi.state; }
uint8_t host_app_version(const host_t *host) { return host->app_version; }

uint8_t host_joined_name(const host_t *host, char *out)
{
    memcpy(out, host->wifi.name, host->wifi.name_len);
    return host->wifi.name_len;
}

uint8_t host_joined_password(const host_t *host, char *out)
{
    memcpy(out, host->password, host->password_len);
    return host->password_len;
}

void host_app(const host_t *host, char *out)
{
    memcpy(out, host->app, NESP_APP_ID);
}

bool host_active(const host_t *host, uint8_t service)
{
    return nesp_link_active(&host->stick.link, service);
}

/* 0 requests, 1 repeats, 2 dropped, 3 noise, 4 hunts. */
uint32_t host_counter(const host_t *host, int which)
{
    const nesp_counters_t *counters = &host->stick.link.counters;
    switch (which) {
    case 0: return counters->requests;
    case 1: return counters->repeats;
    case 2: return counters->dropped;
    case 3: return counters->noise;
    case 4: return counters->hunts;
    default: return 0;
    }
}

void host_checks(const uint8_t *data, size_t len, uint8_t *out)
{
    nesp_checks(data, len, out, out + 1);
}

void host_pattern(uint16_t seed, uint8_t *out, size_t count)
{
    nesp_pattern(seed, out, count);
}

/* --- fetches: the caller is the Internet ------------------------------------- */

uint32_t host_fetches(const host_t *host) { return host->fetches; }
uint32_t host_fetch_stops(const host_t *host) { return host->fetch_stops; }
uint32_t host_fetch_id(const host_t *host) { return host->fetch_id; }
bool host_fetching(const host_t *host) { return host->fetching; }
const char *host_fetch_url(const host_t *host) { return host->url; }
const char *host_fetch_agent(const host_t *host) { return host->agent; }
uint32_t host_allocated(const host_t *host) { return host->allocated; }
void host_set_fetch_refused(host_t *host, bool refused) { host->fetch_refused = refused; }
void host_set_alloc_most(host_t *host, size_t bytes) { host->alloc_most = bytes; }

/* More of the reply to the fetch with this id, which need not be the last
 * one asked for: a fetch that was replaced may still have bytes on their
 * way. Returns what the sink said: whether it wants more. */
bool host_fetch_body(host_t *host, uint32_t id, const uint8_t *data, size_t len)
{
    return host->sink != NULL && host->sink->body(host->sink->ctx, id, data, len);
}

/* Whether the last fetch's sink wants a stream's titles, and its reply's
 * icy-metaint, before any of its body. */
bool host_fetch_wants_icy(const host_t *host)
{
    return host->sink != NULL && host->sink->icy != NULL;
}

void host_fetch_icy(host_t *host, uint32_t id, uint32_t metaint)
{
    if (host->sink != NULL && host->sink->icy != NULL) {
        host->sink->icy(host->sink->ctx, id, metaint);
    }
}

/* Whether the last fetch's sink hears every status, and its reply's
 * status and headers, before any of its body. */
bool host_fetch_wants_head(const host_t *host)
{
    return host->sink != NULL && host->sink->head != NULL;
}

void host_fetch_head(host_t *host, uint32_t id, uint16_t status, const char *type,
                     uint32_t length)
{
    if (host->sink != NULL && host->sink->head != NULL) {
        host->sink->head(host->sink->ctx, id, status, type, length);
    }
}

void host_fetch_done(host_t *host, uint32_t id, bool ok, const char *why)
{
    if (host->sink != NULL) {
        host->sink->done(host->sink->ctx, id, ok, why);
    }
    if (id == host->fetch_id) {
        host->fetching = false;
    }
}

/* --- the text code, without a Stick round it ---------------------------------- */

int host_to_ascii(uint32_t code, char *out)
{
    return nesp_to_ascii(code, out);
}

size_t host_wiki_url(const uint8_t *query, size_t len, char *out, size_t max)
{
    return nesp_wiki_url(query, len, out, max);
}

/* A wrapper, and the lines it has laid out: each the width, padded with
 * spaces, a heading's characters with NESP_HEADING set. */
typedef struct {
    nesp_wrap_t wrap;
    uint8_t width;
    size_t count;
    size_t room;
    uint8_t *lines;
} host_wrap_t;

static bool wrap_add(void *ctx, const uint8_t *text, size_t len, uint8_t flags)
{
    host_wrap_t *out = ctx;
    if (out->count == out->room) {
        out->room = out->room != 0 ? 2 * out->room : 64;
        out->lines = realloc(out->lines, out->room * out->width);
    }
    uint8_t *line = out->lines + out->count * out->width;
    for (size_t index = 0; index < out->width; index++) {
        line[index] = index < len ? (uint8_t)(text[index] | flags) : ' ';
    }
    out->count++;
    return true;
}

host_wrap_t *host_wrap_new(uint8_t width)
{
    host_wrap_t *out = calloc(1, sizeof(*out));
    out->width = width;
    nesp_wrap_init(&out->wrap, width, wrap_add, out);
    return out;
}

void host_wrap_free(host_wrap_t *out)
{
    free(out->lines);
    free(out);
}

void host_wrap_title(host_wrap_t *out, const uint8_t *text, size_t len)
{
    nesp_wrap_title(&out->wrap, text, len);
}

void host_wrap_put(host_wrap_t *out, const uint8_t *data, size_t len)
{
    nesp_wrap_put(&out->wrap, data, len);
}

void host_wrap_close(host_wrap_t *out)
{
    nesp_wrap_close(&out->wrap);
}

size_t host_wrap_count(const host_wrap_t *out) { return out->count; }
size_t host_wrap_held(const host_wrap_t *out) { return out->wrap.len; }
const uint8_t *host_wrap_lines(const host_wrap_t *out) { return out->lines; }

/* An extractor, and what it has found. */
typedef struct {
    nesp_extract_t extract;
    int titles;
    size_t title_len;
    uint8_t title[NESP_TITLE_MAX];
    size_t text_len;
    size_t text_room;
    uint8_t *text;
} host_extract_t;

static void extract_title(void *ctx, const uint8_t *text, size_t len)
{
    host_extract_t *out = ctx;
    out->titles++;
    out->title_len = len;
    memcpy(out->title, text, len);
}

static void extract_text(void *ctx, const uint8_t *data, size_t len)
{
    host_extract_t *out = ctx;
    if (out->text_len + len > out->text_room) {
        out->text_room = 2 * (out->text_len + len) + 256;
        out->text = realloc(out->text, out->text_room);
    }
    memcpy(out->text + out->text_len, data, len);
    out->text_len += len;
}

host_extract_t *host_extract_new(void)
{
    host_extract_t *out = calloc(1, sizeof(*out));
    nesp_extract_init(&out->extract, extract_title, extract_text, out);
    return out;
}

void host_extract_free(host_extract_t *out)
{
    free(out->text);
    free(out);
}

void host_extract_feed(host_extract_t *out, const uint8_t *data, size_t len)
{
    nesp_extract_feed(&out->extract, data, len);
}

int host_extract_titles(const host_extract_t *out) { return out->titles; }
size_t host_extract_title(const host_extract_t *out, uint8_t *to)
{
    memcpy(to, out->title, out->title_len);
    return out->title_len;
}
size_t host_extract_text_len(const host_extract_t *out) { return out->text_len; }
const uint8_t *host_extract_text(const host_extract_t *out) { return out->text; }
bool host_extract_found(const host_extract_t *out) { return out->extract.found; }
bool host_extract_done(const host_extract_t *out) { return out->extract.done; }

/* --- the converter of rips (vgm.c) ------------------------------------------- */

/* The .jbs file of an uncompressed .vgm, into out. Returns its length; 0 if
 * the rip cannot be played or does not fit. */
size_t host_vgm_to_jbs(const uint8_t *vgm, size_t len, const char *name, uint8_t *out, size_t max)
{
    nesp_vgm_t *work = malloc(sizeof(*work));
    size_t made = 0;
    if (work == NULL || !nesp_vgm_to_jbs(work, vgm, len, name, out, max, &made)) {
        made = 0;
    }
    free(work);
    return made;
}

/* --- the NSF's player (nsf.c) ------------------------------------------------ */

/* The writes of a song's first `frames` frames, into out: for each frame
 * how many, in two bytes, low first, then the register and value of each.
 * Returns the bytes; 0, with why, if the song cannot be played. */
size_t host_nsf_frames(const uint8_t *file, size_t len, uint8_t song, uint32_t frames,
                       uint8_t *out, size_t max, uint8_t *why)
{
    nesp_nsf_t *nsf = malloc(sizeof(*nsf));
    size_t made = 0;
    *why = NESP_NSF_OK;
    if (nsf == NULL) {
        return 0;
    }
    bool ok = nesp_nsf_open(nsf, file, len) && nesp_nsf_begin(nsf, song);
    for (uint32_t frame = 0; ok && frame < frames; frame++) {
        ok = nesp_nsf_frame(nsf);
        if (ok && made + 2u + 2u * nsf->frame_count <= max) {
            out[made++] = (uint8_t)nsf->frame_count;
            out[made++] = (uint8_t)(nsf->frame_count >> 8);
            memcpy(out + made, nsf->frame, 2u * nsf->frame_count);
            made += 2u * nsf->frame_count;
        } else {
            ok = false;
        }
    }
    *why = nsf->why;
    free(nsf);
    return ok ? made : 0;
}

/* The .jbs file of a track of a song, `length` frames and a fade of `fade`,
 * into out. Returns its length; 0, with why, if it cannot be played (why
 * NESP_NSF_OK: it did not fit). */
size_t host_nsf_to_jbs(const uint8_t *file, size_t len, uint8_t song, uint32_t length,
                       uint32_t fade, const char *title, uint8_t *out, size_t max,
                       uint8_t *why)
{
    nesp_nsf_t *nsf = malloc(sizeof(*nsf));
    nesp_vgm_t *work = malloc(sizeof(*work));
    size_t made = 0;
    *why = NESP_NSF_OK;
    if (nsf != NULL && work != NULL) {
        if (!nesp_nsf_open(nsf, file, len)
            || !nesp_nsf_to_jbs(nsf, work, song, length, fade, title, out, max, &made)) {
            made = 0;
        }
        *why = nsf->why;
    }
    free(work);
    free(nsf);
    return made;
}

/* How many frames a track of a song has; 0xFFFFFFFF, with why, if it
 * cannot be played. */
uint32_t host_nsf_track_end(const uint8_t *file, size_t len, uint8_t song, uint32_t length,
                            uint32_t fade, uint8_t *why)
{
    nesp_nsf_t *nsf = malloc(sizeof(*nsf));
    uint32_t end = 0xFFFFFFFFu;
    *why = NESP_NSF_OK;
    if (nsf == NULL) {
        return end;
    }
    if (!nesp_nsf_open(nsf, file, len) || !nesp_nsf_track_end(nsf, song, length, fade, &end)) {
        end = 0xFFFFFFFFu;
    }
    *why = nsf->why;
    free(nsf);
    return end;
}

uint32_t host_nsf_frames_of(int64_t ms) { return nesp_nsf_frames_of(ms); }

/* A track's file as a maker makes it, read as JUKE reads one: its head,
 * then `chunk` bytes at a time, made as they are wanted. With `again` not
 * 0, the reading goes back to the stream's start once it is that far in,
 * as a track played again does, and the file is read from there. Returns
 * its length; 0, with why, if it could not be made. Its header's stream
 * length is the one known at the end, or with `raw` the maker's own. */
size_t host_nsf_made(const uint8_t *file, size_t len, uint8_t song, uint32_t length,
                     uint32_t fade, const char *title, size_t chunk, uint32_t again,
                     uint8_t *out, size_t max, uint8_t *why, bool raw)
{
    nesp_nsf_maker_t *maker = calloc(1, sizeof(*maker));
    size_t made = 0;
    *why = NESP_NSF_OK;
    if (maker == NULL) {
        return 0;
    }
    if (nesp_nsf_maker_begin(maker, file, len, song, length, fade, title)) {
        bool gone_back = again == 0;
        made = nesp_nsf_maker_read(maker, 0, out, max);
        while (made < max) {
            if (!gone_back && made - maker->head_len >= again) {
                gone_back = true;
                made = maker->head_len;
            }
            size_t ready = nesp_nsf_maker_ready(maker, (uint32_t)made, chunk);
            if (ready == 0) {
                if (!nesp_nsf_maker_make(maker) && maker->failed) {
                    made = 0;
                    break;
                }
                continue;
            }
            size_t got = nesp_nsf_maker_read(maker, (uint32_t)made, out + made,
                                             ready < max - made ? ready : max - made);
            if (got == 0) {
                break;                  /* its end, as a file's */
            }
            made += got;
        }
        if (!raw && made >= maker->head_len) {
            /* The maker's header gives the length as unknown, which it is
             * until the end; with it, the file is nesp_nsf_to_jbs's. */
            uint32_t stream = (uint32_t)(made - maker->head_len);
            for (int at = 0; at < 4; at++) {
                out[20 + at] = (uint8_t)(stream >> (8 * at));
            }
        }
    }
    *why = maker->nsf.why;
    free(maker);
    return made;
}

/* A playlist's tracks (m3u 0) or an NSFe's (1), into tracks. Returns how
 * many there are. */
size_t host_nsf_tracks(int nsfe, const uint8_t *data, size_t len, nesp_nsf_track_t *tracks,
                       size_t max)
{
    return nsfe ? nesp_nsfe_tracks(data, len, tracks, max)
                : nesp_m3u_tracks(data, len, tracks, max);
}

size_t host_nsf_track_size(void) { return sizeof(nesp_nsf_track_t); }

/* --- deflate and zips (zip.c) ------------------------------------------------- */

/* Deflated data unpacked into out. Returns how much; SIZE_MAX if it could
 * not be. */
size_t host_inflate(const uint8_t *in, size_t len, uint8_t *out, size_t max)
{
    size_t made = 0;
    return nesp_inflate(in, len, out, max, &made) ? made : SIZE_MAX;
}

/* How many entries a zip has (that it says it has and could be read). */
size_t host_zip_count(const uint8_t *zip, size_t len)
{
    return nesp_zip_entries(zip, len, NULL, 0);
}

/* An entry of a zip: its name, method and lengths, and whether its data
 * was found. False past the last. */
bool host_zip_entry(const uint8_t *zip, size_t len, size_t index, char *name, size_t name_max,
                    uint16_t *method, uint32_t *packed, uint32_t *size, bool *found)
{
    nesp_zip_entry_t entries[64];
    size_t count = nesp_zip_entries(zip, len, entries, 64);
    if (index >= count || index >= 64) {
        return false;
    }
    const nesp_zip_entry_t *entry = &entries[index];
    size_t copy = entry->name_len < name_max - 1 ? entry->name_len : name_max - 1;
    memcpy(name, entry->name, copy);
    name[copy] = 0;
    *method = entry->method;
    *packed = entry->packed_len;
    *size = entry->len;
    *found = entry->data != NULL;
    return true;
}

bool host_zip_unpack(const uint8_t *zip, size_t len, size_t index, uint8_t *out, size_t max)
{
    nesp_zip_entry_t entries[64];
    size_t count = nesp_zip_entries(zip, len, entries, 64);
    return index < count && index < 64 && nesp_zip_unpack(&entries[index], out, max);
}

/* --- Zophar's (zophar.c) ------------------------------------------------------ */

typedef struct {
    char *out;
    size_t max;
    size_t len;
} found_t;

static void found_put(found_t *found, const char *text)
{
    size_t len = strlen(text);
    if (found->len + len < found->max) {
        memcpy(found->out + found->len, text, len);
        found->len += len;
        found->out[found->len] = 0;
    }
}

static void found_game(void *ctx, const nesp_zophar_game_t *game)
{
    char line[512];
    snprintf(line, sizeof(line), "G\t%s\t%s\t%s\t%s\n", game->slug, game->title, game->year,
             game->maker);
    found_put(ctx, line);
}

static void found_track(void *ctx, const char *name)
{
    char line[128];
    snprintf(line, sizeof(line), "T\t%s\n", name);
    found_put(ctx, line);
}

/* What a page of Zophar's is read as, fed `chunk` bytes at a time: a line
 * each, "G" and a game's slug, title, year and maker, "T" and a track's
 * name, and last "Z" and the link to its zip if it has one; tabs between. */
size_t host_zophar_page(const uint8_t *html, size_t len, size_t chunk, char *out, size_t max)
{
    nesp_zophar_page_t *page = malloc(sizeof(*page));
    found_t found = {out, max, 0};
    if (page == NULL || max == 0 || chunk == 0) {
        free(page);
        return 0;
    }
    out[0] = 0;
    nesp_zophar_page_init(page, &found, found_game, found_track);
    for (size_t at = 0; at < len; at += chunk) {
        nesp_zophar_page_feed(page, html + at, len - at < chunk ? len - at : chunk);
    }
    if (page->zip[0] != 0) {
        char line[NESP_ZOPHAR_URL + 4];
        snprintf(line, sizeof(line), "Z\t%s\n", page->zip);
        found_put(&found, line);
    }
    free(page);
    return found.len;
}

size_t host_zophar_search_url(const char *words, size_t len, char *out, size_t max)
{
    return nesp_zophar_search_url(words, len, out, max);
}

size_t host_zophar_page_url(const char *slug, char *out, size_t max)
{
    return nesp_zophar_page_url(slug, out, max);
}

bool host_zophar_init(host_t *host)
{
    return nesp_zophar_init(&host->zophar, &host->hal);
}

bool host_zophar_search(host_t *host, const char *words, size_t len)
{
    return nesp_zophar_search(&host->zophar, words, len);
}

bool host_zophar_open(host_t *host, uint16_t index)
{
    return nesp_zophar_open(&host->zophar, index);
}

void host_zophar_tick(host_t *host)
{
    nesp_zophar_tick(&host->zophar);
}

uint8_t host_zophar_state(host_t *host, char *why)
{
    return nesp_zophar_state(&host->zophar, why);
}

uint16_t host_zophar_games(host_t *host)
{
    return nesp_zophar_games(&host->zophar);
}

bool host_zophar_game(host_t *host, uint16_t index, nesp_zophar_game_t *game)
{
    return nesp_zophar_game(&host->zophar, index, game);
}

size_t host_zophar_game_size(void) { return sizeof(nesp_zophar_game_t); }

/* An opened game's NSF into nsf (its length returned, 0 if there is none
 * to take), and its tracks into tracks. What was taken is released. */
size_t host_zophar_take(host_t *host, uint8_t *nsf, size_t nsf_max, nesp_nsf_track_t *tracks,
                        size_t tracks_max, uint16_t *track_count)
{
    uint8_t *data;
    size_t len;
    nesp_nsf_track_t *list;
    uint16_t count;
    if (!nesp_zophar_take(&host->zophar, &data, &len, &list, &count)) {
        return 0;
    }
    memcpy(nsf, data, len < nsf_max ? len : nsf_max);
    memcpy(tracks, list, (count < tracks_max ? count : tracks_max) * sizeof(*list));
    *track_count = count;
    host->hal.release(host->hal.ctx, data);
    host->hal.release(host->hal.ctx, list);
    return len;
}
