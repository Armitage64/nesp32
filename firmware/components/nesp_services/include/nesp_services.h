/* The Stick's services, and what they ask of the hardware.
 *
 * A service answers the console from what it holds. Anything slow (joining
 * a network, a scan) is started through nesp_hal_t and asked after later;
 * none of these calls may wait. On the Stick the hal is the firmware's
 * (firmware/main); under the tests it is a stand-in (host/nesp_host.c).
 */
#ifndef NESP_SERVICES_H
#define NESP_SERVICES_H

#include "nesp_core.h"
#include "nesp_text.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint8_t state;                  /* NESP_WIFI_* */
    uint8_t why;                    /* NESP_WHY_*, when the state is FAILED */
    int8_t rssi;                    /* dBm; 0 when not joined */
    uint8_t address[4];             /* IPv4; zeros when not joined */
    uint8_t name_len;
    char name[NESP_NAME_MAX];       /* the saved network's name */
} nesp_wifi_t;

typedef struct {
    int8_t rssi;
    uint8_t auth;                   /* NESP_AUTH_* */
    uint8_t channel;
    uint8_t name_len;
    char name[NESP_NAME_MAX];
} nesp_network_t;

/* A Bluetooth keyboard: one a scan found, or the one paired. */
typedef struct {
    int8_t rssi;                    /* dBm; 0 for the one paired */
    uint8_t name_len;
    char name[NESP_KBD_NAME_MAX];
} nesp_keyboard_t;

/* An address another nesp32 may reach this one at, or the other at. */
typedef struct {
    uint8_t address[4];
    uint16_t port;
} nesp_peer_candidate_t;

/* Where a fetch's reply goes. Both are called from the task that does the
 * fetching, never from the link's. */
/* BSKY's favorites, as they are kept: handles, each with zeros after it
 * where it is shorter than NESP_BSKY_HANDLE_MAX. */
typedef struct {
    uint8_t count;
    char handles[NESP_BSKY_FAVORITES][NESP_BSKY_HANDLE_MAX];
} nesp_bsky_favorites_t;

/* A place WEATHER has found, as a board keeps it over power-off: what was
 * asked, as typed, and what came of it. */
#define NESP_WEATHER_PLACE_US 0x01          /* asked as a zip code: in the United States */
#define NESP_WEATHER_PLACE_IMPERIAL 0x02    /* its weather in degrees F and miles an hour */
typedef struct {
    int32_t latitude;                       /* millionths of a degree */
    int32_t longitude;
    char query[NESP_WEATHER_QUERY_MAX];     /* as typed, with zeros after it */
    uint8_t query_len;
    uint8_t flags;                          /* NESP_WEATHER_PLACE_* */
    uint8_t spare[2];                       /* zeros: no padding, for keeping it whole */
    char name[NESP_WEATHER_PLACE_MAX];      /* for the report's first row, spaces after it */
} nesp_weather_place_t;

/* The last DUMP as the hal keeps it over power-off, with its RAM (kept.c). */
typedef struct {
    uint32_t count;                 /* dumps this nesp32 has kept, this one the count'th */
    uint32_t tick;                  /* the tick whose digests differed, or 0 */
    char app[NESP_APP_ID];          /* the ROM that sent it, as its hello named it */
    uint8_t app_version;
    uint8_t spare[3];               /* zeros: no padding, for keeping it whole */
    char firmware[32];              /* the firmware that kept it (NESP_FIRMWARE_TEXT), zeros after */
} nesp_dump_head_t;

typedef struct {
    void *ctx;
    /* More of the reply's body. False: no more of it is wanted. */
    bool (*body)(void *ctx, uint32_t id, const uint8_t *data, size_t len);
    /* The fetch is over. ok: the whole reply came (or body said to stop).
     * Otherwise why is a few words for the console's screen. */
    void (*done)(void *ctx, uint32_t id, bool ok, const char *why);
    /* May be NULL. Set: the fetch asks a stream for its titles (ICY), and
     * says, before any of the body, how many bytes of it come between two
     * of them: the reply's icy-metaint, or 0 for a reply with none. */
    void (*icy)(void *ctx, uint32_t id, uint32_t metaint);
    /* May be NULL. Set: the sink hears the reply whatever its status, not
     * only a 200, and is told before any of the body its status, its
     * Content-Type ("" if it has none) and its Content-Length
     * (NESP_HTTP_LENGTH_UNKNOWN if it has none). Without it, a status but
     * 200 is a failed fetch, as done's why says. */
    void (*head)(void *ctx, uint32_t id, uint16_t status, const char *type, uint32_t length);
} nesp_sink_t;

/* How the hal's making of a track of an NSF stands (make_state). */
enum {
    NESP_MAKE_IDLE,                 /* none begun, or stopped */
    NESP_MAKE_BUSY,                 /* its first pass */
    NESP_MAKE_READY,                /* its bytes can be read */
    NESP_MAKE_FAILED,               /* it cannot be played */
};

/* How the terminal reaches a BBS (nesp_term_connect). */
#define NESP_TERM_TELNET 0
#define NESP_TERM_RAW 1             /* TCP with nothing on it, for BBSes telnet confuses */
#define NESP_TERM_SSH 2             /* on a board whose hal has ssh_open */
#define NESP_TERM_PROTOCOLS 3
#define NESP_TERM_HOST_MAX 64       /* a host's name, with its 0 */
#define NESP_TERM_USER_MAX 32       /* an SSH user's name, with its 0 */
#define NESP_TERM_PASSWORD_MAX 64   /* an answer to a login's prompt, with its 0: never kept */
#define NESP_TERM_PROMPT_MAX 128    /* a login's prompt, the server's, with its 0 */
#define NESP_TERM_KEY_SIZE 32       /* an SSH server's key's SHA-256 (its fingerprint) */
#define NESP_TERM_TYPE_MAX 16       /* a terminal's type, with its 0 */

/* The settings screen's: a connection's settings, as the phone book keeps
 * them. */
#define NESP_TERM_BOOK 6            /* entries in the phone book */

typedef struct {
    char host[NESP_TERM_HOST_MAX];
    uint16_t port;
    uint8_t protocol;               /* NESP_TERM_TELNET, _RAW or _SSH */
    uint8_t emulation;              /* NESP_TERM_PETSCII, _ASCII, _ASCII80 or _ANSI80 */
    /* SSH's: the server's key once trusted (the first connection's; all
     * zero, none yet). */
    bool known;
    uint8_t key[NESP_TERM_KEY_SIZE];
} nesp_term_entry_t;

/* All of them, kept over power-off (a file of the nesp32's). */
typedef struct {
    nesp_term_entry_t now;          /* as on the settings screen */
    uint8_t speed;                  /* 0: as fast as the console draws; else a modem's */
    bool echo;                      /* what is typed shown at once, for servers that do not */
    bool crlf;                      /* ASCII: Enter sends CR and LF, not CR */
    uint8_t count;                  /* entries in the book */
    nesp_term_entry_t book[NESP_TERM_BOOK];
} nesp_term_settings_t;

/* An SSH session's login (nesp_hal_t's ssh_open). */
typedef struct {
    char user[NESP_TERM_USER_MAX];
    char term[NESP_TERM_TYPE_MAX];  /* the terminal's type, for the server: "ansi" */
    uint8_t columns, rows;
    bool known;                     /* a key is trusted: only it is taken */
    uint8_t key[NESP_TERM_KEY_SIZE];
} nesp_term_login_t;

typedef struct {
    void *ctx;
    uint8_t (*board)(void *ctx);                    /* NESP_BOARD_* */
    const char *(*board_name)(void *ctx);
    uint8_t (*battery)(void *ctx);                  /* percent; 0xFF if unknown */
    bool (*time)(void *ctx, uint32_t *seconds);     /* since 1970; false if not known */
    void (*wifi)(void *ctx, nesp_wifi_t *out);
    bool (*scan_start)(void *ctx);                  /* false: cannot scan now */
    uint8_t (*scan_state)(void *ctx, uint8_t *count);   /* NESP_SCAN_* */
    bool (*scan_result)(void *ctx, uint8_t index, nesp_network_t *out);
    /* Save the network and start joining it. The password is not kept by
     * the caller. */
    bool (*join)(void *ctx, const char *name, uint8_t name_len,
                 const char *password, uint8_t password_len);
    void (*forget)(void *ctx);
    /* May be NULL: a board that cannot. The nesp32's files as a USB drive
     * for a computer: asked for, or started, or stopped (NESP_LEND_*).
     * Returns how it stands (NESP_DRIVE_*). The doing of it is another
     * task's. */
    uint8_t (*drive)(void *ctx, uint8_t lend);
    /* May be NULL: a firmware that cannot. Which way up the nesp32's
     * screen is: asked, or turned (NESP_TURN_*), and kept over power-off.
     * Returns which way up it is (NESP_SCREEN_*). The turning of it is the
     * screen's own task's. */
    uint8_t (*screen)(void *ctx, uint8_t turn);
    /* Shown on the Stick's screen: the application now on the console. */
    void (*app)(void *ctx, const char *id, uint8_t version);
    /* Fetch an https address, in place of any fetch under way. The reply
     * goes to the sink with this id, from another task; a sink is told
     * nothing more of a fetch that was replaced or stopped. False: it
     * could not even be started. */
    bool (*fetch)(void *ctx, const char *url, const char *agent, uint32_t id,
                  const nesp_sink_t *sink);
    void (*fetch_stop)(void *ctx);
    /* Memory for something big (an article), from wherever there is most.
     * NULL if there is not that much. */
    void *(*alloc)(void *ctx, size_t bytes);
    void (*release)(void *ctx, void *memory);
    /* Round what a service's handler and a sink both touch. Held for a
     * few instructions, never across a call that could wait. */
    void (*lock)(void *ctx);
    void (*unlock)(void *ctx);
    /* The line itself, with framing off (RAW). These three and the three
     * after them are called from a service's tick only, never on the way
     * to a reply.
     *
     * The UART's rate, both ways, in CPU cycles a bit; NESP_PERIOD is the
     * link's own. Whatever its receiver held is dropped. */
    void (*line_rate)(void *ctx, uint8_t period);
    /* Bytes for the console as they are. Returns how many were taken,
     * which is fewer when the UART has no room for more. Never waits. */
    size_t (*line_write)(void *ctx, const uint8_t *data, size_t len);
    /* True once everything written has left the UART. */
    bool (*line_idle)(void *ctx);
    /* May be NULL. A run from the console is about to come (true), or is
     * over (false). Its bytes are 8N1 with nothing between them, and a UART
     * set for the two stop bits the nesp32 sends with may want both of
     * what it hears too: the StickS3's lost a quarter of such a run. */
    void (*line_hear)(void *ctx, bool hearing);
    /* The nesp32's own files: the jukebox's tracks, in the order of their
     * names. Flash is slow, and a read may take a millisecond or two. */
    uint16_t (*tracks)(void *ctx);
    uint32_t (*track_size)(void *ctx, uint16_t track);
    /* Bytes of a track's file from an offset. Returns how many came: fewer
     * at its end, none past it or if it cannot be read. */
    size_t (*track_read)(void *ctx, uint16_t track, uint32_t offset, uint8_t *out,
                         size_t len);
    /* May be NULL: every track's bytes are there to be read. How many of
     * the bytes from an offset are there now, as many as len: fewer than a
     * file has are being made, as a track of an NSF's is (nsf.c), and the
     * rest will be. */
    size_t (*track_ready)(void *ctx, uint16_t track, uint32_t offset, size_t len);
    /* May be NULL: a firmware that cannot. A track of an NSF made as it
     * plays (nsf.c's maker), the jukebox's from Zophar's: by another task,
     * so that its 6502 never lengthens a reply. There is one. begin starts
     * on a track in place of any other, and the file must stay where it is
     * until stop has returned, which may wait a frame of the 6502's for the
     * other task to let go of it. state says how it is going (NESP_MAKE_*):
     * the first pass, which gives the header, takes a while. Once READY,
     * size, ready and read are the track's as track_size, track_ready and
     * track_read are a file's. From the link's task's tick only, but for
     * stop, which a hello also calls. */
    bool (*make_begin)(void *ctx, const uint8_t *file, size_t len, uint8_t song,
                       uint32_t length, uint32_t fade, const char *title);
    void (*make_stop)(void *ctx);
    uint8_t (*make_state)(void *ctx);
    uint32_t (*make_size)(void *ctx);
    size_t (*make_ready)(void *ctx, uint32_t offset, size_t len);
    size_t (*make_read)(void *ctx, uint32_t offset, uint8_t *out, size_t len);
    /* May be NULL. A track's file's name, without its directory. False: it
     * is not known. */
    bool (*track_name)(void *ctx, uint16_t track, char *out, size_t max);
    /* May be NULL: a firmware that cannot. Work too long for the link's
     * task, done by another, on the other core: an MP3 file's decoding
     * (song.c). There is one. begin has step called there, again at once
     * for as long as it returns true, and otherwise after a wake or a
     * while. A step takes milliseconds, and reads no file. Once end has
     * returned it is not being called, and will not be: it may wait a step
     * for that. False: there is no memory for the task. */
    bool (*work_begin)(void *ctx, bool (*step)(void *arg), void *arg);
    void (*work_wake)(void *ctx);
    void (*work_end)(void *ctx);
    /* A line of the nesp32's screen that is the application's to fill:
     * row 0 or 1. An empty text gives it back. */
    void (*show)(void *ctx, uint8_t row, const char *text);
    /* May be NULL. A line for whoever is watching the nesp32's log: the
     * figures a service keeps of how it is going, which its screen has no
     * room for. */
    void (*watch)(void *ctx, const char *text);
    /* May be NULL. A clock in microseconds, for the watch's figures of how
     * long a service's work takes. */
    uint32_t (*now_us)(void *ctx);
    /* One connection to another nesp32, a stream of bytes each way (PEER).
     * None of these waits: the listening, the calling and the sending
     * itself are another task's.
     *
     * How it stands: NESP_CONN_*. */
    uint8_t (*peer_state)(void *ctx);
    /* Wait for another nesp32 to call this port, or call the one at an
     * address, in place of whatever connection there was. False: it could
     * not even be begun. */
    bool (*peer_listen)(void *ctx, uint16_t port);
    bool (*peer_call)(void *ctx, const uint8_t *address, uint16_t port);
    void (*peer_close)(void *ctx);
    /* Bytes for the other nesp32. Returns how many were taken: none unless
     * the connection is up, and fewer when there is no room for more. */
    size_t (*peer_send)(void *ctx, const uint8_t *data, size_t len);
    /* Bytes from it, as many as have come and fit. What came before a
     * connection was lost can still be read after. */
    size_t (*peer_recv)(void *ctx, uint8_t *out, size_t max);
    /* An address kept over power-off: the last one a call to which came to
     * anything. False: none has been kept. */
    bool (*peer_last)(void *ctx, uint8_t *address);
    void (*peer_keep)(void *ctx, const uint8_t *address);
    /* Either may be NULL: a board that keeps nothing. An airport kept over
     * power-off, the last that RADAR found: its four letters, and where it
     * is in millionths of a degree. False: none has been kept. Keeping one
     * never waits: the writing of it is another task's. */
    bool (*airport_last)(void *ctx, char *code, int32_t *latitude, int32_t *longitude);
    void (*airport_keep)(void *ctx, const char *code, int32_t latitude, int32_t longitude);
    /* Either may be NULL, likewise. A place kept over power-off, the last
     * that WEATHER found (nesp_weather_place_t). False: none has been kept. */
    bool (*place_last)(void *ctx, nesp_weather_place_t *out);
    void (*place_keep)(void *ctx, const nesp_weather_place_t *place);
    /* Either may be NULL, likewise. BSKY's favorites, kept over power-off:
     * the last list written, whole. False: none has been kept. */
    bool (*favorites_last)(void *ctx, nesp_bsky_favorites_t *out);
    void (*favorites_keep)(void *ctx, const nesp_bsky_favorites_t *favorites);
    /* Either may be NULL, likewise. The last whole DUMP a console sent, kept
     * over power-off: its head and its NESP_PEER_DUMP_BYTES of RAM, written
     * once a dump. False: none has been kept. */
    bool (*dump_last)(void *ctx, nesp_dump_head_t *head, uint8_t *ram);
    void (*dump_keep)(void *ctx, const nesp_dump_head_t *head, const uint8_t *ram);
    /* How long the network takes to the other nesp32 and back, in
     * microseconds, smoothed. 0: not known. */
    uint32_t (*peer_rtt)(void *ctx);
    /* A note of NESP_ARQ_NOTE bytes that goes with everything sent from
     * now on, in place of the last; and the latest that has come from the
     * other nesp32, zeros until one has. Unlike the stream's bytes a note
     * may never arrive: a later one takes its place. */
    void (*peer_note)(void *ctx, const uint8_t *note);
    void (*peer_noted)(void *ctx, uint8_t *note);
    /* Every measurement of the network's time since the connection came
     * up, counted by the delay it would take to cover it: NESP_ARQ_NEEDS
     * counts, for 1 tick, 2, and so on, the last for all beyond. */
    void (*peer_spread)(void *ctx, uint32_t *counts);
    /* All three may be NULL: a board that cannot meet across the Internet.
     * Open the socket a game will be played on, at this port, and find the
     * addresses it may be reached at (NESP_CONN_MEETING, and NESP_CONN_MET
     * once they are found, or as many as could be), in place of whatever
     * connection there was. False: it could not even be begun. */
    bool (*peer_meet)(void *ctx, uint16_t port);
    /* Those addresses, as they are now: its own on its network first.
     * Returns how many, NESP_PEER_CANDIDATES at the most. */
    uint8_t (*peer_candidates)(void *ctx, nesp_peer_candidate_t *out);
    /* From the socket peer_meet opened: wait for the other nesp32's call,
     * or call it, at each of the other's addresses at once, the connection
     * named by the session. The one that waits sends to them too, which
     * opens its own router to them, and answers only that session's call.
     * NESP_CONN_LISTENING or _CALLING, and then as peer_listen's and
     * peer_call's are, the wait failing too if nothing comes. False: there
     * is no socket that met. */
    bool (*peer_punch)(void *ctx, bool listen, uint32_t session,
                       const nesp_peer_candidate_t *other, uint8_t count);
    /* All may be NULL: a board with no Bluetooth. A Bluetooth keyboard
     * (KBD). None of these waits: the scanning, pairing and connecting are
     * another task's.
     *
     * Bluetooth on while a ROM uses a keyboard, and off when none does. On,
     * the keyboard paired is connected whenever it is heard from, and what
     * was typed before is dropped. */
    void (*kbd_enable)(void *ctx, bool on);
    /* How it stands (NESP_KEYBOARD_*), with the keyboard paired, if any
     * (name_len 0 if none), and once a scan is over, how many it found. */
    uint8_t (*kbd_state)(void *ctx, nesp_keyboard_t *paired, uint8_t *found);
    /* Look for keyboards in their pairing mode. False: it cannot now. */
    bool (*kbd_scan)(void *ctx);
    /* One the last scan found, strongest first. False: none there. */
    bool (*kbd_found)(void *ctx, uint8_t index, nesp_keyboard_t *out);
    /* Pair with one the last scan found, in place of the one paired.
     * False: none there, or it cannot now. */
    bool (*kbd_pair)(void *ctx, uint8_t index);
    void (*kbd_forget)(void *ctx);
    /* What has been typed, oldest first: printable ASCII and NESP_KEY_*.
     * Returns how many, up to max; they are gone from the nesp32 then. */
    size_t (*kbd_read)(void *ctx, uint8_t *out, size_t max);
    /* All may be NULL: a board that keeps no files for a ROM. The files a
     * ROM keeps on the nesp32 (TAPE), in a directory of their own, by
     * name: a name is a file's whole name, with no directory. Flash is
     * slow: these are called from a service's tick only, never on the way
     * to a reply.
     *
     * Bytes of a file from an offset. Returns how many came: fewer at its
     * end, none past it or if there is no such file. */
    size_t (*file_read)(void *ctx, const char *name, uint32_t offset, uint8_t *out, size_t len);
    /* Write a file, in place of any of that name, or onto its end. False:
     * it could not be written. */
    bool (*file_write)(void *ctx, const char *name, const uint8_t *data, size_t len,
                       bool append);
    /* The name of the index-th file, in the order the files are listed,
     * into out (max bytes, with its 0). False: there are not that many. */
    bool (*file_name)(void *ctx, uint16_t index, char *out, size_t max);
    /* All may be NULL: a board that cannot. One TCP connection to a server
     * by name or address (TERM's, to a BBS). None of these waits: looking
     * the name up and connecting are another task's.
     *
     * How it stands: NESP_TCP_*. */
    uint8_t (*tcp_state)(void *ctx);
    /* Connect, in place of whatever connection there was. False: it could
     * not even be begun. */
    bool (*tcp_open)(void *ctx, const char *host, uint16_t port);
    void (*tcp_close)(void *ctx);
    /* Bytes for the server. Returns how many were taken: none unless the
     * connection is open, and fewer when there is no room for more. */
    size_t (*tcp_send)(void *ctx, const uint8_t *data, size_t len);
    /* Bytes from it, as many as have come and fit. The server's bytes are
     * read from the network only as fast as they are taken here, so a
     * server faster than that is held back. What came before the
     * connection ended can still be read after. */
    size_t (*tcp_recv)(void *ctx, uint8_t *out, size_t max);
    /* Either may be NULL: a board that keeps nothing. TERM's settings and
     * phone book, kept over power-off: the last written, whole. False: none
     * has been kept. Keeping never waits: the writing is another task's. */
    bool (*term_settings_last)(void *ctx, nesp_term_settings_t *out);
    void (*term_settings_keep)(void *ctx, const nesp_term_settings_t *settings);
    /* All NULL: a board without SSH. Like tcp_open, but the connection is an
     * SSH session, and tcp_state, _send, _recv and _close are its terminal's:
     * NESP_TCP_OPEN once logged in, the bytes the terminal's. The login is
     * copied. */
    bool (*ssh_open)(void *ctx, const char *host, uint16_t port, const nesp_term_login_t *login);
    /* While it connects, a prompt of the server's waiting for its answer
     * (the password's, or keyboard-interactive's own): into out (max
     * bytes, with its 0), and whether what is typed may be shown. True once
     * for each prompt, when it is new. The login waits until ssh_answer. */
    bool (*ssh_prompt)(void *ctx, char *out, size_t max, bool *echo);
    /* The answer to the prompt, as typed; copied, and wiped once sent. */
    void (*ssh_answer)(void *ctx, const char *answer);
    /* The server's key's SHA-256, once the session has had it (and its
     * signature was good): from the login on, or with NESP_TCP_KEY_CHANGED.
     * False before. */
    bool (*ssh_key)(void *ctx, uint8_t *key);
    /* The terminal's new size, for the server. */
    void (*ssh_resize)(void *ctx, uint8_t columns, uint8_t rows);
} nesp_hal_t;

/* A stream of bytes over datagrams (arq.c): what a port needs to carry
 * PEER's connection over a network that loses packets. */
#define NESP_ARQ_HEADER 24
#define NESP_ARQ_CARRY 32           /* bytes a datagram carries at most */
/* Bytes kept each way: a window of them in flight, for PEER's save, a
 * network's time there and back at a datagram a millisecond. A game's
 * few bytes a frame are never more than a datagram carries. */
#define NESP_ARQ_HELD 2048
#define NESP_ARQ_NOTE 4
#define NESP_ARQ_NEEDS (NESP_PEER_DELAY_MAX + 1)
#define NESP_ARQ_PACKET (NESP_ARQ_HEADER + NESP_ARQ_CARRY)
enum { NESP_ARQ_CALL, NESP_ARQ_ANSWER, NESP_ARQ_DATA, NESP_ARQ_BYE, NESP_ARQ_PUNCH };

typedef struct {
    uint32_t session;
    uint8_t out[NESP_ARQ_HELD];     /* sent, and not yet said to have come */
    uint16_t out_base;              /* where in the stream out[0] is */
    uint16_t out_len;
    uint16_t out_sent;              /* how many of out have gone at least once */
    uint8_t dull;                   /* datagrams in a row that said nothing more of out had come */
    uint32_t back_at;               /* when a window last went again from the oldest */
    uint8_t in[NESP_ARQ_HELD];      /* come, and not yet read */
    uint16_t in_len;
    uint16_t in_next;               /* where in the other's stream this end has got to */
    bool sent;
    bool fresh;                     /* there is something new to say */
    uint32_t sent_at;
    bool heard;
    uint32_t heard_at;              /* when the newest of its clocks came */
    uint32_t last_at;               /* when anything of it last came */
    uint32_t their_clock;
    uint32_t rtt;                   /* there and back, in microseconds: smoothed */
    uint32_t rtt_last;
    uint32_t rtt_least;             /* the quickest it has been, in this connection */
    uint32_t rtt_count;
    uint32_t needs[NESP_ARQ_NEEDS]; /* the measurements, by the delay each would take */
    uint8_t note_out[NESP_ARQ_NOTE];
    uint8_t note_in[NESP_ARQ_NOTE];
} nesp_arq_t;

/* The delay, in ticks of a game, that covers a network taking this long
 * there and back: half of it, and 9 ms that the consoles and the nesp32s
 * take besides. Not less than 1; it may be more than NESP_PEER_DELAY_MAX. */
uint32_t nesp_arq_ticks(uint32_t rtt_us);
/* A new connection, named by its caller. */
void nesp_arq_open(nesp_arq_t *arq, uint32_t session);
/* Bytes for the other end, and bytes from it: how many were taken. */
size_t nesp_arq_write(nesp_arq_t *arq, const uint8_t *data, size_t len);
size_t nesp_arq_read(nesp_arq_t *arq, uint8_t *out, size_t max);
/* Is it time a datagram went? */
bool nesp_arq_due(const nesp_arq_t *arq, uint32_t now_us);
/* One of a kind, into out (NESP_ARQ_PACKET bytes). Returns its length. */
size_t nesp_arq_packet(nesp_arq_t *arq, uint8_t kind, uint32_t now_us, uint8_t *out);
/* One that came. Its kind, or -1 if it is not this connection's. */
int nesp_arq_take(nesp_arq_t *arq, uint32_t now_us, const uint8_t *data, size_t len);
/* A datagram that carries nothing and names no connection, sent to open
 * this end's router to the other's: NESP_ARQ_HEADER bytes, into out.
 * Every connection's nesp_arq_take passes it over. */
size_t nesp_arq_punch(uint8_t *out);

/* STUN (stun.c): what address and port a socket's datagrams come from, as
 * a server on the Internet sees them. */
#define NESP_STUN_ID 12             /* a request's id, of the asker's choosing */
#define NESP_STUN_REQUEST 20        /* a Binding Request's length, and a header's */
/* A Binding Request, into out (NESP_STUN_REQUEST bytes). Returns its length. */
size_t nesp_stun_request(const uint8_t *id, uint8_t *out);
/* A datagram that came: if it is the answer to the request with this id,
 * the IPv4 address and port it gives, and true. */
bool nesp_stun_mapped(const uint8_t *data, size_t len, const uint8_t *id, uint8_t *address,
                      uint16_t *port);

/* A TCP connection to a server (nesp_hal_t's tcp_*). */
enum {
    NESP_TCP_NONE,                  /* none asked for, or closed */
    NESP_TCP_CONNECTING,            /* the name looked up, and connecting */
    NESP_TCP_OPEN,
    NESP_TCP_NO_HOST,               /* no such name */
    NESP_TCP_FAILED,                /* not answered or refused; or dropped once open */
    NESP_TCP_CLOSED,                /* closed by the server */
    /* An SSH session's (ssh_open) */
    NESP_TCP_KEY_CHANGED,           /* the server's key is not the one trusted: not logged in */
    NESP_TCP_LOGIN_FAILED,          /* the user's name or the password refused */
    NESP_TCP_SSH_FAILED             /* no algorithms in common, or the protocol broken */
};

/* A connection to another nesp32, as the hardware has it. */
enum {
    NESP_CONN_NONE,                 /* none asked for, or closed */
    NESP_CONN_LISTENING,
    NESP_CONN_CALLING,
    NESP_CONN_ANSWERED,             /* up: the other nesp32 called this one */
    NESP_CONN_CALLED,               /* up: this one called */
    NESP_CONN_FAILED,               /* it could not listen, or its call was not answered */
    NESP_CONN_LOST,                 /* it was up, and is gone */
    NESP_CONN_MEETING,              /* a socket is open, and its addresses are being found */
    NESP_CONN_MET                   /* and they are found, as far as they can be */
};

typedef struct {
    nesp_link_t *link;
    const nesp_hal_t *hal;
    char app[NESP_APP_ID];
    uint8_t app_version;
    uint32_t hellos;                /* how many a ROM has said */
    uint8_t events[NESP_EVENT_QUEUE][2];
    uint8_t event_first;
    uint8_t event_count;
} nesp_sys_t;

typedef struct {
    const nesp_hal_t *hal;
    char name[NESP_NAME_MAX];
    uint8_t name_len;
    char password[NESP_PASSWORD_MAX];
    uint8_t password_len;
} nesp_net_t;

typedef struct {
    nesp_link_t *link;
} nesp_diag_t;

/* KBD: a Bluetooth keyboard, for a ROM's text (kbd.c). */
typedef struct {
    const nesp_hal_t *hal;
    bool chord;         /* KEYS has left out a WITH_*, and leaves out the key after it */
} nesp_kbd_t;

/* TAPE: Family BASIC's data recorder, as files on the nesp32 (tape.c). A
 * pair is a header block and the data block after it; a file is its pairs,
 * one after the other, as they were sent. */
#define NESP_TAPE_PAIR (NESP_TAPE_HEADER + NESP_TAPE_DATA_MAX)
#define NESP_TAPE_FILE_NAME 64      /* a file's name, with its 0 */

typedef struct {
    const nesp_hal_t *hal;
    /* The job last asked for: a SAVE or a FIND, by its id. */
    bool asked;
    uint8_t op;                     /* NESP_TAPE_SAVE or _FIND */
    uint8_t id;
    uint8_t state;                  /* NESP_DECK_* */
    bool due;                       /* tick has yet to do it */
    uint8_t type;
    uint8_t pair_index;
    bool named;                     /* FIND: the name below; otherwise the first of the type */
    uint8_t name[NESP_TAPE_NAME];
    uint16_t length;                /* of the pair, header and all */
    uint8_t pair[NESP_TAPE_PAIR];   /* the pair being sent, or the one found */
} nesp_tape_t;

/* TERM: NESterm's screen (term.c, apps/nesterm/PLAN.md). The terminal's
 * 40 by 25 characters, and a copy of what the console's screen holds,
 * which the batches the console asks for bring it nearer to. */
#define NESP_TERM_DEMO_TEXT_MAX 32
#define NESP_TERM_CODES 4           /* characters in a group */
#define NESP_TERM_LINES (2 * NESP_TERM_ROWS)    /* the terminal's lines kept */
#define NESP_TERM_WAITING 8192      /* bytes of text waiting for the terminal */
#define NESP_TERM_RATE_FRAMES 32    /* frames the line's speed is measured over */
#define NESP_TERM_TIMES 25          /* parts of its work timed for the watch */

/* What the terminal makes of the bytes that come (nesp_term_t's emulation). */
#define NESP_TERM_PETSCII 0         /* a C64's: its cells are screen codes */
#define NESP_TERM_ASCII 1           /* CR, LF, BS and FF, and printable ASCII */
#define NESP_TERM_ASCII80 2         /* the same at 80 columns, in the wide font */
#define NESP_TERM_ANSI80 3          /* ANSI as BBSes use it, CP437, at 80 columns */
#define NESP_TERM_EMULATIONS 4
/* The most columns a line of the terminal has: the wide font's. A
 * terminal of 40 uses the first 40 of each line. */
#define NESP_TERM_WIDTH_MAX NESP_TERM_COLUMNS_WIDE
#define NESP_TERM_ANSI_PARAMS 8     /* an ANSI sequence's numbers kept */
#define NESP_TERM_ANSWER_MAX 32     /* what the terminal answers the server, waiting to go */


/* The connection, as the terminal has it. */
enum {
    NESP_TERM_IDLE,                 /* none: the demo and the keys type on the screen */
    NESP_TERM_CONNECTING,
    NESP_TERM_ONLINE,
};

/* Telnet, as NESterm speaks it (telnet.c). */
#define NESP_TELNET_OPTIONS 32      /* those NESterm has are all below */

typedef struct {
    uint8_t state;
    uint8_t verb;
    bool after_cr;
    /* Options on at this end and the server's, and those this end has asked
     * for and not yet heard the answer to. */
    bool us[NESP_TELNET_OPTIONS];
    bool them[NESP_TELNET_OPTIONS];
    bool asked_us[NESP_TELNET_OPTIONS];
    bool asked_them[NESP_TELNET_OPTIONS];
    uint8_t sb[32];
    uint8_t sb_len;
    uint8_t columns;
    uint8_t rows;
    char type[16];                  /* the terminal's, for TTYPE */
    /* What is to be sent to the server: answers, and requests. */
    uint8_t reply[128];
    uint16_t reply_len;
} nesp_telnet_t;

/* A connection's start: the requests made at once go into reply. */
void nesp_telnet_begin(nesp_telnet_t *telnet, uint8_t columns, uint8_t rows, const char *type);
/* The window's new size, sent if the server took NAWS. */
void nesp_telnet_resize(nesp_telnet_t *telnet, uint8_t columns, uint8_t rows);
/* A byte from the server: the byte of data it is, or -1 for none. */
int nesp_telnet_in(nesp_telnet_t *telnet, uint8_t byte);
/* Data for the server, as telnet sends it, into out (max bytes): how many
 * of data went, and in *written how many bytes of out they took. */
size_t nesp_telnet_out(const nesp_telnet_t *telnet, const uint8_t *data, size_t len,
                       uint8_t *out, size_t max, size_t *written);

#define NESP_TERM_TILE_COLUMNS 30   /* a row of text's tiles: 240 pixels */

/* Where the console's screen stands, besides its tiles and names. */
typedef struct {
    uint8_t scroll;                 /* the ring's row at the top of the screen */
    uint8_t cursor_x;
    uint8_t cursor_y;
    uint16_t setup;                 /* bytes of the screen's fixed part sent so far */
    uint32_t shown;                 /* the line at the top of the console's screen */
    uint8_t font;                   /* the font it draws groups from (TERM_FONT_*) */
    /* Its colours: each background palette's three, C64 colours (16:
     * none, the background's), and each place's palette, by ring row (its
     * ExRAM byte's top bits). */
    uint8_t palettes[4][3];
    uint8_t place_palettes[NESP_TERM_RING][NESP_TERM_TILE_COLUMNS];
    /* The sprite palettes' three each, the same way: the first's third is
     * the cursor's white. */
    uint8_t sprite_palettes[4][3];
    bool settled;                   /* it has the whole screen; nothing changed since */
    uint32_t cleared;               /* the terminal's clears it has had (nesp_term_screen_t's) */
    uint32_t wiped;                 /* and its wipes */
    /* The frame the cursor's line was last drawn in a batch: taken back
     * with a batch that did not reach the console, as the rest is. */
    uint32_t typing_drawn;
    bool cursor_wide;               /* its cursor's tile is the wide font's, 3 pixels */
} nesp_term_place_t;

#define NESP_TERM_PLACES (NESP_TERM_RING * NESP_TERM_TILE_COLUMNS)   /* the text's, by ring row */

/* A tile of a page of CHR RAM, as the console has it. */
typedef struct {
    uint8_t picture[16];            /* plane 0's 8 rows, then plane 1's */
    uint16_t uses;                  /* the places and sprites that name it */
} nesp_term_tile_t;

/* The console's screen, as the batches sent leave it. */
typedef struct {
    nesp_term_tile_t tiles[NESP_TERM_PAGES][256];
    /* Each page's stamp, new each time any of its tiles changes: two copies
     * of the console with a page's stamp the same have that page the same,
     * so a copy takes only the pages whose stamps differ (term.c's
     * copy_console). Everything from here on is copied whole. */
    uint32_t page_stamps[NESP_TERM_PAGES];
    uint8_t names[NESP_TERM_RING][NESP_TERM_TILE_COLUMNS];  /* the text's, by ring row */
    /* Each ring row's: a key of what it was drawn from when it was last
     * whole (0: not whole), so that it is not looked at again until
     * something of it changes. */
    uint32_t done[NESP_TERM_RING];
    uint32_t sprites_done[NESP_TERM_RING];   /* the same, of each row's sprites */
    /* The colour sprites, slots TERM_SPRITE_FIRST on, as OAM has them: Y
     * ($FF: hidden), tile (of TERM_SPRITE_PAGE, held), attributes, X. */
    uint8_t sprites[NESP_TERM_SPRITES][4];
    nesp_term_place_t at;
} nesp_term_console_t;

/* A line's pixels counted: for each of its tiles, the left and right
 * character's colour and lit pixels; kept with what they were counted
 * from, and a stamp new each time they are counted. */
typedef struct {
    bool valid;
    bool menu;
    uint8_t font;
    uint32_t line;
    uint32_t stamp;
    uint8_t codes[NESP_TERM_WIDTH_MAX];
    uint8_t colours[NESP_TERM_WIDTH_MAX];
    uint8_t raw[NESP_TERM_WIDTH_MAX];   /* the terminal's colour bytes, as they were */
    uint8_t colour[NESP_TERM_TILE_COLUMNS][2];
    uint8_t count[NESP_TERM_TILE_COLUMNS][2];
} nesp_term_counted_t;

typedef struct {
    nesp_term_console_t console;
    nesp_term_console_t before;     /* as it was before the last batch: to make it again smaller */
    nesp_term_console_t unprepared; /* as it was before the batch made ahead, if there is one */
    /* The terminal. A line is a row of codes: a character, with
     * NESP_TERM_REVERSED for reversed. The lines on the screen are top to
     * top + 24, and the screen's worth before them is kept too, for a
     * console behind; line n in cells[n % NESP_TERM_LINES]. */
    uint8_t cells[NESP_TERM_LINES][NESP_TERM_WIDTH_MAX];
    /* Each cell's colour: PETSCII's a C64's, 0 to 15; ANSI's its
     * foreground (0 to 15, bold the bright eight) and background (0 to 7)
     * << 4 (term.c's ANSI_*). */
    uint8_t colours[NESP_TERM_LINES][NESP_TERM_WIDTH_MAX];
    uint32_t top;
    /* Clears of the screen so far, and the line at the top at the last: the
     * console's screen is cleared when it shows that line, before what
     * came after the clear is drawn. */
    uint32_t clears;
    uint32_t clear_top;
    /* Wipes: the settings screen opened or closed, the console's screen
     * blanked at once, as a clear's is, before the other is drawn. */
    uint32_t wipes;
    /* The page after a clear, held back (the clear itself shown) while its
     * text is still coming: its colours are chosen from all of it, not
     * from its first lines and then again, the drawn text changing colour. */
    bool holding;
    /* The frame (WRITES's count) now, and when the cursor's line was last
     * drawn; and whether it waits to be drawn again. */
    uint32_t frame;
    bool typing_waits;
    uint8_t row;                    /* the cursor */
    uint8_t column;
    uint8_t emulation;              /* NESP_TERM_*: what the cells' codes are */
    /* The settings screen, when it shows in place of the terminal's: its
     * cells, the font's codes as they are, and its cursor, if any. The
     * terminal takes nothing while it shows. */
    bool menu_on;
    bool menu_cursor;
    uint8_t menu_row;
    uint8_t menu_column;
    uint8_t menu_cells[NESP_TERM_ROWS][NESP_TERM_COLUMNS];
    /* PETSCII's: the character set (on a C64, the whole screen's), and
     * whether it may be changed; what comes is reversed; the colour of
     * what comes, 0 to 15, kept for when there is colour. */
    bool lower;
    bool locked;
    bool reversed;
    uint8_t colour;
    /* ANSI's: a sequence part way (term.c's ANSI_*), its numbers so far, and
     * its private mark ('?' and the like, 0 for none); what comes is drawn
     * in (ANSI's attributes: colours, bold, reversed); the cursor kept (ESC
     * 7, CSI s); a character put in the last column, the cursor waiting
     * there for the next to wrap. And what the terminal answers the server
     * (where its cursor is, what it is), for the connection to send. */
    uint8_t ansi_state;
    uint8_t ansi_count;
    uint8_t ansi_private;
    uint16_t ansi_params[NESP_TERM_ANSI_PARAMS];
    uint8_t ansi_attr;
    uint8_t ansi_last;              /* the last character drawn, for CSI b's repeat */
    uint8_t saved_row;
    uint8_t saved_column;
    uint8_t saved_attr;
    bool wrap_waits;
    uint8_t answer[NESP_TERM_ANSWER_MAX];
    uint8_t answer_len;
    /* Text that has come and not yet gone to the terminal: it goes only
     * as far as the lines kept for the console reach, so that the console
     * shows every line, however far behind. */
    uint8_t waiting[NESP_TERM_WAITING];
    uint16_t waiting_from;
    uint16_t waiting_count;
    /* The colours' working: each place's lit pixels by colour, and which
     * colours it has. */
    uint8_t tally[NESP_TERM_PLACES][16];
    uint16_t present[NESP_TERM_PLACES];
    /* The palettes' search: the places with anything lit, by number, and
     * the pixels each of the four palettes shows right in each. */
    uint16_t search_lit[NESP_TERM_PLACES];
    uint8_t search_shows[NESP_TERM_PLACES][4];
    /* The look-ahead: the page the console shows as the text waiting
     * (held back by the Speed setting) will leave it, as far as the next
     * clear, scroll or change of the character set; the background
     * palettes are chosen from it, so that what is drawn does not change
     * colour as the rest of the page comes. On (ahead_on) only when there
     * is text waiting and the console shows the terminal's screen. Made
     * again when what it was made from changes (ahead_key), or, if it took
     * all the text waiting (ahead_to_end), when more comes (fed). */
    uint8_t ahead_cells[NESP_TERM_ROWS][NESP_TERM_COLUMNS];
    uint8_t ahead_colours[NESP_TERM_ROWS][NESP_TERM_COLUMNS];
    bool ahead_on;
    bool ahead_made;
    bool ahead_to_end;
    uint32_t ahead_key;
    uint32_t ahead_view_key;        /* a key of the page it makes */
    uint32_t ahead_fed;
    uint32_t fed;                   /* bytes fed to the terminal, in all */
    /* The terminal's text, kept while the look-ahead plays the waiting
     * text over it. */
    uint8_t ahead_keep_cells[NESP_TERM_LINES][NESP_TERM_WIDTH_MAX];
    uint8_t ahead_keep_colours[NESP_TERM_LINES][NESP_TERM_WIDTH_MAX];
    /* The last colours chosen, and a key of what they were chosen from. */
    uint32_t colour_key;
    uint8_t colour_palettes[4][3];
    uint8_t colour_place_palettes[NESP_TERM_RING][NESP_TERM_TILE_COLUMNS];
    uint32_t tiles_short;           /* places that wanted a tile, and a page had none */
    /* The sprites' working: each shown tile's two characters' pixels its
     * place's palette lacks, by colour and count (0: none); the sprite
     * palettes chosen, and a key of what from; and the sprite each tile is
     * to have (its sprite palette + 1, 0 for none). */
    nesp_term_counted_t counted[NESP_TERM_RING];    /* by ring row */
    uint32_t stamps;
    uint8_t residue_colour[NESP_TERM_ROWS][NESP_TERM_TILE_COLUMNS][2];
    uint8_t residue_count[NESP_TERM_ROWS][NESP_TERM_TILE_COLUMNS][2];
    uint32_t sprite_key;
    uint8_t sprite_palettes[4][3];
    uint8_t sprite_want[NESP_TERM_ROWS][NESP_TERM_TILE_COLUMNS];
    uint16_t sprite_lit[NESP_TERM_ROWS * NESP_TERM_TILE_COLUMNS];   /* the choosing's lists */
    uint16_t sprite_base[NESP_TERM_ROWS * NESP_TERM_TILE_COLUMNS];
    /* Each tile on the list's two sides: its colour as a set (0: none),
     * and its count. */
    uint16_t sprite_side_set[NESP_TERM_ROWS * NESP_TERM_TILE_COLUMNS][2];
    uint8_t sprite_side_count[NESP_TERM_ROWS * NESP_TERM_TILE_COLUMNS][2];
    uint16_t sprite_picks[NESP_TERM_ROWS * NESP_TERM_TILE_COLUMNS][3];
} nesp_term_screen_t;

typedef struct {
    const nesp_hal_t *hal;
    nesp_term_screen_t *screen;     /* allocated at the first hello that asks for TERM */
    uint8_t sent;                   /* the last batch's number */
    uint8_t batch_len;
    uint8_t batch_work;             /* of the console's vblank it takes, in tiles */
    uint8_t batch[1 + NESP_TERM_ROOM_MAX];
    /* The next batch, made ahead in a tick (after a reply, the console asks
     * for no more until its next frame), for the room and work the last
     * WRITES asked for: so that WRITES has only to send it. */
    bool prepared;
    uint8_t prepared_len;
    uint8_t prepared_room;
    uint8_t prepared_work;          /* what it takes */
    uint8_t prepared_batch[NESP_TERM_ROOM_MAX];
    uint8_t asked_room;             /* the last WRITES's */
    uint8_t asked_work;
    /* Frames, counted by WRITES (the console asks once a frame): when text
     * last came, and when the last clear was put on the screen. */
    uint32_t frames;
    /* For the watch: since its last line, WRITES asked, the last batch sent
     * again, asked for again smaller, and a batch made when asked. */
    bool ticked;                    /* a tick since the last WRITES: a board's, batches made in them */
    uint32_t asks;
    uint32_t agains;
    uint32_t smallers;
    uint32_t made_asked;
    /* For the watch, on a board with a clock: since its last line, the
     * slowest of each part of TERM's work in microseconds (term.c's
     * TIME_*), and its ticks over TERM_TICK_LONG_US. */
    uint32_t slowest[NESP_TERM_TIMES];
    uint32_t ticks_long;
    uint32_t heard_frame;
    uint32_t held_from;
    uint32_t clears_seen;
    bool hold_on;
    /* Bytes of text that came in each of the last frames, by frame % this:
     * how fast the line is. */
    uint16_t came[NESP_TERM_RATE_FRAMES];
    /* Text that types itself, for trying the screen with nothing behind it:
     * so many characters a second, 0 for none. */
    uint16_t demo_rate;
    uint16_t demo_first;            /* the rate a hello starts it at */
    uint8_t emulation;              /* NESP_TERM_*, for the screen made at a hello */
    /* The connection to a BBS. What is to be sent waits in out until the
     * hal takes it. */
    uint8_t link;                   /* NESP_TERM_IDLE, _CONNECTING, _ONLINE */
    uint8_t protocol;               /* NESP_TERM_TELNET, _RAW or _SSH */
    char host[NESP_TERM_HOST_MAX];
    uint16_t port;
    /* What is typed at the terminal for an SSH login, before the session
     * is the terminal's: the user's name if the settings have none
     * (TERM_ANSWER_USER, at each login), or the answer to the server's prompt
     * (TERM_ANSWER_SERVER), shown or as *. Wiped once taken or given up. */
    uint8_t answering;
    bool answer_echo;
    char answer[NESP_TERM_PASSWORD_MAX];
    nesp_telnet_t telnet;
    uint8_t out[256];
    uint16_t out_len;
    /* The settings screen (term.c, "the settings screen"). */
    nesp_term_settings_t settings;
    bool settings_read;             /* from the nesp32's file, at the first tick */
    bool settings_changed;          /* since they were last written */
    bool menu_first;                /* the settings screen opens at a hello */
    uint8_t menu_item;              /* the line chosen */
    char menu_said[NESP_TERM_COLUMNS + 1];      /* a line of news at its foot */
    uint8_t pad;                    /* controller 1's buttons, from WRITES */
    uint8_t pad_seen;               /* as the last tick saw them */
    /* The display speed: characters the terminal may take now. */
    uint32_t allowance;
    uint32_t allowed_ms;
    uint32_t demo_at;               /* characters of the demo typed */
    uint32_t demo_ms;               /* when it last typed */
    bool demo_started;
    /* For the log. */
    uint32_t batches;
    uint32_t bytes;
    uint32_t watched_ms;
} nesp_term_t;

/* Characters for the terminal, as a connection would bring them: how many
 * it took, all of them unless more than nesp_term_room. */
size_t nesp_term_feed(nesp_term_t *term, const uint8_t *data, size_t len);

/* How many characters nesp_term_feed takes now: what a connection reads. */
size_t nesp_term_room(const nesp_term_t *term);

/* Connect to a BBS, in place of any connection: false if it cannot even
 * be begun (no screen yet, no network on this board, a name too long). The
 * demo stops. What happens is said on the screen. */
bool nesp_term_connect(nesp_term_t *term, const char *host, uint16_t port, uint8_t protocol);
/* The same by SSH, logging in as user, the server's prompts (its
 * password's) asked at the terminal; key is the server's key's SHA-256 if
 * one is trusted, else NULL (the first connection's is trusted, and kept
 * in the settings). */
bool nesp_term_connect_ssh(nesp_term_t *term, const char *host, uint16_t port,
                           const char *user, const uint8_t *key);
void nesp_term_hang_up(nesp_term_t *term);

/* A key from KBD (printable ASCII or NESP_KEY_*), with Ctrl or Alt, as a
 * C64's keyboard would send it in PETSCII: 0 for none. */
uint8_t nesp_term_petscii_key(uint8_t key, bool ctrl, bool alt);

/* WIKI: an article from Wikipedia, as lines the console asks for by number
 * (wiki.c). */
typedef struct {
    const nesp_hal_t *hal;
    nesp_sink_t sink;
    /* What the link's task and the fetch's both touch, under the hal's
     * lock: the article, and the search it is for. */
    uint8_t *lines;                 /* NESP_WIKI_COLUMNS bytes each */
    uint32_t capacity;              /* lines there is room for */
    uint32_t count;                 /* lines laid out */
    bool full;
    uint8_t state;                  /* NESP_ARTICLE_* */
    uint32_t generation;            /* which fetch the article is being filled by */
    /* The link's task alone. */
    bool searched;
    uint8_t search_id;
    uint8_t query_len;
    uint8_t query[NESP_WIKI_QUERY_MAX];
    uint8_t message[NESP_WIKI_COLUMNS];     /* with ERROR, for the console's screen */
    /* The fetch's task alone. */
    uint32_t parsing;               /* the fetch the two below are in the middle of */
    bool finished;
    nesp_extract_t extract;
    nesp_wrap_t wrap;
} nesp_wiki_t;

/* HTTP: any address's reply, as it came: its status, its type and length,
 * and the start of its body (http.c). */
typedef struct {
    const nesp_hal_t *hal;
    nesp_sink_t sink;
    /* What the link's task and the fetch's both touch, under the hal's
     * lock: the reply, and which fetch it is from. */
    uint32_t generation;
    uint8_t state;                  /* NESP_FETCH_* */
    uint16_t status;                /* the reply's, once it has come */
    uint32_t length;                /* its Content-Length, or NESP_HTTP_LENGTH_UNKNOWN */
    uint16_t held;                  /* bytes of body */
    char text[NESP_HTTP_TEXT_MAX + 1];  /* its Content-Type, or why it failed */
    uint8_t body[NESP_HTTP_KEEP];
    /* The link's task alone. */
    char url[NESP_HTTP_URL_MAX + 1];
    bool got;                       /* a GET has been asked for since the hello, */
    uint8_t get_id;                 /* with this id */
    uint32_t now;                   /* the clock, as tick last saw it */
    uint32_t began;                 /* when the GET was asked for */
    uint32_t took;                  /* ms it took, once it was over */
    bool timed;
} nesp_http_t;

/* RADAR: the aircraft round an airport, as NES Radar's scope shows them
 * (radar.c). */
#define NESP_RADAR_ITEM 2048        /* the longest aircraft in a reply that is read */
#define NESP_RADAR_KEY 12
#define NESP_RADAR_SPOT 48          /* the longest place an airport is at, as it is written */

typedef struct {
    double distance;                /* nautical miles from the airport */
    uint8_t motion[NESP_RADAR_MOTION_LEN];  /* its slot not yet in it */
    uint8_t names[NESP_RADAR_NAMES_LEN];    /* nor here */
} nesp_radar_target_t;

typedef struct {
    const nesp_hal_t *hal;
    nesp_sink_t sink;
    /* What the link's task and the fetch's both touch, under the hal's
     * lock: which fetch is wanted, and that it has ended. */
    uint32_t generation;
    uint8_t landed;                 /* 0, or how the fetch ended: 1 well, 2 badly */
    /* The link's task alone: the airport, the scene, and the clock. */
    bool chosen;
    uint8_t place;                  /* what is known of where it is */
    uint8_t airport_id;
    char code[4];
    int32_t latitude;               /* millionths of a degree */
    int32_t longitude;
    /* The last airport found, which is not asked after twice, and is
     * kept over power-off where the board can. */
    bool known;
    char known_code[4];
    int32_t known_latitude;
    int32_t known_longitude;
    bool held;                      /* there is a scene */
    uint8_t serial;                 /* which scene: never 0 */
    uint8_t names_serial;           /* which names: never 0 */
    uint8_t flags;                  /* NESP_SCENE_* */
    uint8_t count;
    uint8_t motion[NESP_RADAR_TARGETS_MAX][NESP_RADAR_MOTION_LEN];
    uint8_t names[NESP_RADAR_TARGETS_MAX][NESP_RADAR_NAMES_LEN];
    bool asked;                     /* the console has asked since the last tick */
    bool timed;                     /* the three below have been set */
    uint32_t asked_at;
    uint32_t fetch_at;              /* when the last fetch began */
    bool fetching;
    bool fetched;                   /* a fetch has begun for this airport */
    bool good;                      /* and one has ended well, at good_at */
    uint32_t good_at;
    /* The fetch's task alone, until it says the fetch has landed: the reply
     * being read, and the place or the nearest aircraft in it. */
    bool lookup;                    /* the fetch is of where the airport is */
    uint32_t parsing;               /* the fetch the rest is in the middle of */
    uint8_t matched;                /* characters of "Point(" that have come */
    bool spotted;                   /* the place has come whole */
    char spot[NESP_RADAR_SPOT];
    uint8_t spot_len;
    double here[2];                 /* the airport, in degrees */
    uint8_t depth;
    bool in_string;
    bool escaped;
    bool rooted;                    /* the reply is an object */
    bool listed;                    /* inside the list of aircraft */
    bool whole;                     /* the reply's last brace has come */
    bool taking;                    /* inside one aircraft */
    bool long_item;                 /* which is longer than is read */
    uint8_t item_depth;
    char word[NESP_RADAR_KEY];      /* the last string at the top */
    uint8_t word_len;
    char key[NESP_RADAR_KEY];
    uint8_t key_len;
    char item[NESP_RADAR_ITEM];
    uint16_t item_len;
    uint16_t total;                 /* aircraft within range */
    uint8_t near_count;
    nesp_radar_target_t near[NESP_RADAR_TARGETS_MAX];
} nesp_radar_t;

/* WEATHER: the weather at a place, laid out as rows for a console's
 * screen (weather.c). */
#define NESP_WEATHER_REPLY 4096     /* the longest reply from either site that is read */

typedef struct {
    const nesp_hal_t *hal;
    nesp_sink_t sink;
    /* What the link's task and the fetch's both touch, under the hal's
     * lock: which fetch is wanted, and that it has ended. */
    uint32_t generation;
    uint8_t landed;                 /* 0, or how the fetch ended (weather.c) */
    /* The link's task alone: the place, the report, and the clock. */
    bool chosen;
    uint8_t place;                  /* what is known of where it is */
    uint8_t choice_id;
    nesp_weather_place_t here;      /* the place chosen, and what is known of it */
    /* The last place found, which is not asked after twice, and is kept
     * over power-off where the board can. */
    bool known;
    nesp_weather_place_t kept;
    bool held;                      /* there is a report */
    uint8_t serial;                 /* which report: never 0 */
    uint8_t rows[NESP_WEATHER_ROWS][NESP_WEATHER_COLUMNS];
    bool failed;                    /* the last fetch of the weather did, and why */
    char why[NESP_WEATHER_COLUMNS];
    uint8_t why_len;
    bool asked;                     /* the console has asked since the last tick */
    bool timed;                     /* the two below have been set */
    uint32_t asked_at;
    uint32_t fetch_at;              /* when the last fetch of the weather began */
    bool fetching;
    bool fetched;                   /* a fetch has begun for this place */
    bool lookup;                    /* the fetch is of where the place is */
    /* The fetch's task alone, until it says the fetch has landed: the
     * reply, whole, and why there is none. */
    uint32_t parsing;               /* the fetch the rest is in the middle of */
    bool long_reply;                /* which is longer than is read */
    uint16_t reply_len;
    char reply[NESP_WEATHER_REPLY];
    char said[NESP_WEATHER_COLUMNS];    /* the fetch's own words for how it failed */
    uint8_t said_len;
} nesp_weather_t;

/* BSKY: a Bluesky account's posts, laid out as lines for a console's
 * screen, and the favorites they are chosen from (bsky.c). */
#define NESP_BSKY_DEPTH 12          /* containers deep in a reply that are followed */
#define NESP_BSKY_KEY 16            /* characters of a key that are kept */
#define NESP_BSKY_FIELD 64          /* of a handle in a reply */
#define NESP_BSKY_TEXT 640          /* of a post's text, as ASCII */

typedef struct {
    const nesp_hal_t *hal;
    nesp_sink_t sink;
    /* What the link's task and the fetch's both touch, under the hal's
     * lock: the posts, and the fetch they are from. */
    uint8_t *posts;                 /* NESP_BSKY_POSTS of NESP_BSKY_ROWS lines */
    uint8_t count;                  /* posts laid out */
    uint8_t used[NESP_BSKY_POSTS];  /* lines of text each has */
    uint8_t state;                  /* NESP_FEED_* */
    uint32_t generation;            /* which fetch the posts are being filled by */
    char why[NESP_BSKY_COLUMNS];    /* with FAILED, for the console's screen */
    uint32_t clock;                 /* the time when the fetch began, */
    bool clock_known;               /* if the nesp32 knew it */
    /* The link's task alone. */
    nesp_bsky_favorites_t favorites;
    bool chosen;
    uint8_t feed_id;
    uint8_t handle_len;
    char handle[NESP_BSKY_HANDLE_MAX];
    /* The fetch's task alone: where in the reply it has got to, and the
     * post being read. */
    uint32_t parsing;               /* the fetch the rest is in the middle of */
    uint8_t depth;                  /* containers open, the root being 1 */
    uint8_t deep;                   /* and past NESP_BSKY_DEPTH, not followed */
    uint16_t lists;                 /* bit n: the container at depth n is a list */
    bool listed;                    /* inside "feed" */
    bool whole;                     /* the reply's last brace has come */
    bool in_string;
    bool is_key;
    bool want_key;                  /* the next string in this object is a key */
    uint8_t field;                  /* what the value being read is (bsky.c) */
    uint8_t escape;                 /* 0, 1 after a backslash, 2 to 5 in \uXXXX */
    uint8_t need;                   /* bytes still to come of a UTF-8 character */
    bool unknown;                   /* the last character kept was a "?" */
    bool bad_hex;
    uint16_t unit;
    uint16_t high;                  /* the first half of a \u surrogate pair */
    uint32_t code;
    char keys[NESP_BSKY_DEPTH][NESP_BSKY_KEY];  /* the key being read or last read, by depth */
    uint8_t key_lens[NESP_BSKY_DEPTH];
    size_t handle_field_len;
    char handle_field[NESP_BSKY_FIELD];
    size_t text_len;
    char text[NESP_BSKY_TEXT];
    size_t when_len;
    char when[32];
    size_t reposter_len;
    char reposter[NESP_BSKY_FIELD];
    uint32_t replies;
    uint32_t reposts;
    uint32_t likes;
} nesp_bsky_t;

/* RAW: the line with framing off (raw.c). A run is a stretch of bytes at a
 * rate of its own, one way: the test pattern, or whatever another service
 * has to send. */
typedef struct {
    void *ctx;
    /* More of the run, up to max bytes. 0: that was all of it. From RAW's
     * tick, so it may read flash. */
    size_t (*read)(void *ctx, uint8_t *out, size_t max);
    /* The run is over. sent: its bytes have left, and the line is the
     * link's again. Otherwise it was called off before any did. */
    void (*done)(void *ctx, bool sent);
    /* May be NULL. The console sent this many bytes while the run was
     * being sent: it is not listening for it, whatever they were (they
     * came at the run's rate, and mean nothing). */
    void (*heard)(void *ctx, size_t len);
    /* Bytes of $FF the run begins with, before read's: for a console's
     * receiver that settles on them. */
    uint8_t lead;
} nesp_run_t;

#define NESP_RAW_HELD 128

typedef struct {
    nesp_link_t *link;
    const nesp_hal_t *hal;
    uint8_t state;                  /* NESP_RUN_*, as the console is told it */
    uint8_t phase;                  /* where a run has got to (raw.c) */
    bool from_console;              /* the run is the console's to send */
    bool patterned;                 /* it is the pattern, not another service's */
    uint8_t period;
    uint8_t lead;
    uint16_t seed;
    uint16_t length;                /* the pattern's, as asked for */
    uint32_t requests;              /* the link's count of them when it was agreed */
    bool stamp;                     /* agreed since the last tick: the clock starts there */
    uint32_t armed_at;
    uint32_t changed_at;            /* when the rate was changed */
    uint32_t heard_at;              /* when the console's last byte came */
    nesp_run_t run;
    bool ended;                     /* its read has said so */
    uint8_t held[NESP_RAW_HELD];    /* read, and not yet taken by the UART */
    uint8_t held_len;
    uint8_t held_at;
    uint32_t count;                 /* bytes sent, or received */
    uint32_t bad;                   /* of those received, how many were wrong */
    uint16_t rng;                   /* the pattern, where it has got to */
    uint32_t left;
    uint8_t lead_left;
} nesp_raw_t;

/* Sound from one rate to another (resample.c), for the sample channel. */
#define NESP_RESAMPLE_PHASES 64
#define NESP_RESAMPLE_TAPS 48
#define NESP_RESAMPLE_HISTORY 64    /* samples kept: a power of two, and TAPS at least */
#define NESP_RESAMPLE_ONE 65536u    /* a sample, where parts of one are counted */

typedef struct {
    uint32_t reach;                 /* samples each side of the middle that the kernel takes */
    uint32_t step;                  /* samples in for one out, in ONEths */
    int32_t lag;                    /* from the next sample out back to the newest in, likewise */
    uint32_t newest;                /* the count of samples in */
    float history[NESP_RESAMPLE_HISTORY];
    float kernel[NESP_RESAMPLE_PHASES][NESP_RESAMPLE_TAPS];
} nesp_resample_t;

/* Start afresh, with nothing before: ratio is the rate out over the rate
 * in, which the filter's cutoff is from, and step the samples in for each
 * out, in NESP_RESAMPLE_ONEths. Two figures for one thing, so that each
 * caller can work out both as exactly as its rates allow. */
void nesp_resample_init(nesp_resample_t *resample, float ratio, uint32_t step);
/* Start afresh as init does, with the filter it worked out: init takes a
 * few thousand sines, and this nothing. */
void nesp_resample_restart(nesp_resample_t *resample);
/* One sample in, and then every one it lets out, a take at a time until
 * there are none. */
void nesp_resample_put(nesp_resample_t *resample, float sample);
bool nesp_resample_take(nesp_resample_t *resample, float *out);

/* The sample channel's DAC: what a level (0-127) puts out, and for each of
 * NESP_DAC_STEPS places evenly from silence to the loudest, the level
 * nearest it, into level. */
#define NESP_DAC_LEVELS 128
#define NESP_DAC_STEPS 1024
float nesp_dac_out(uint8_t level);
void nesp_dac_levels(uint8_t *level);

/* Decoded sound, at whatever rate it has, into levels for the DAC at the
 * rate of a run (resample.c): mixed to one channel, resampled, and through
 * the DAC's curve. TUNER's stations and the jukebox's MP3 files. */
#define NESP_LEVELS_OUT 256
typedef void (*nesp_levels_out_t)(void *ctx, const uint8_t *levels, size_t count);

typedef struct {
    uint32_t baud;                  /* the run's: a sample is NESP_TO_NES_BITS */
    int hz;                         /* the sound's rate, which the filter is for; 0: none yet */
    bool curved;                    /* level[] has been worked out */
    nesp_levels_out_t give;
    void *ctx;
    nesp_resample_t resample;
    uint8_t level[NESP_DAC_STEPS];  /* the DAC's level for each place */
    uint8_t out[NESP_LEVELS_OUT];   /* on their way to give */
    size_t out_len;
} nesp_levels_t;

/* Start afresh. One that has been used before keeps its curve, so it has
 * to have been zeroed before the first time. */
void nesp_levels_init(nesp_levels_t *levels, uint32_t baud, nesp_levels_out_t give, void *ctx);
/* `count` samples of each channel, the channels' in turn, at `hz` a second.
 * The levels go to give NESP_LEVELS_OUT at a time, from here. */
void nesp_levels_put(nesp_levels_t *levels, const int16_t *pcm, size_t count, int channels,
                     int hz);
/* And those left over. */
void nesp_levels_flush(nesp_levels_t *levels);

/* JUKE: the jukebox's playlist as a stream of bytes (juke.c). */
struct nesp_juke_pal;
struct nesp_juke_find;
#define NESP_JUKE_PENDING 128
#define NESP_JUKE_INTRO (2 * (3 + NESP_JUKE_TITLE_MAX) + 2 + 5)
#define NESP_JUKE_NAME 64
#define NESP_JUKE_LIST_NONE 0xFFFF

typedef struct {
    nesp_link_t *link;
    const nesp_hal_t *hal;
    nesp_raw_t *raw;
    uint8_t loops;                  /* times through a looping track */
    bool repeat;                    /* start over after the last track */
    uint16_t count;                 /* tracks on the nesp32 */
    uint16_t index;                 /* the one being sent, or that Play starts */
    uint8_t state;                  /* NESP_PLAYER_* */
    /* The stream as the console has it. An epoch is a stretch of it with
     * no flush inside; base is the position of pending's first byte. */
    uint8_t epoch;
    uint8_t base;
    uint8_t offered;                /* bytes of pending in the last reply */
    uint8_t pending_len;
    uint8_t pending[NESP_JUKE_PENDING];
    /* Where the stream comes from. */
    uint8_t phase;
    uint16_t failed;                /* tracks in a row that could not be read */
    uint8_t intro_len;
    uint8_t intro_at;
    uint8_t intro[NESP_JUKE_INTRO];
    uint32_t data_at;               /* offsets in the track's file */
    uint32_t data_end;
    uint32_t loop_at;
    uint8_t passes_left;
    /* A track of sampled sound, and the run that sends it. */
    uint8_t sound;                  /* where it has got to (juke.c) */
    uint8_t sound_rate;
    uint8_t sound_period;
    uint8_t sound_press;            /* buttons pressed on the nesp32 while the line was its */
    bool sound_ended;
    uint32_t sound_at;
    uint32_t sound_end;
    uint32_t sound_from;            /* where this run of it began */
    uint32_t sound_began;           /* and when, in ms */
    bool sound_fresh;               /* its first bytes have gone, and tick has not noted when */
    uint32_t sound_spoke;           /* bytes heard from the console during the run */
    uint32_t sound_spoke_ms;        /* when the first of them came */
    bool sound_hushed;              /* enough of them: the console has left it */
    uint32_t sound_ramp;            /* samples a sound that was paused rises over, */
    uint32_t sound_rise;            /* and how many of them have gone */
    /* A sound that is an MP3 file, decoded as it plays (song.c): the
     * places above are then samples of it, not bytes of its file. */
    bool song_on;                   /* the track being sent is one */
    uint32_t song_at;               /* where its sound begins in the file */
    uint8_t song_level;             /* its last sample sent */
    void *song;                     /* nesp_song_t; NULL: none played yet */
    struct nesp_juke_pal *pal;      /* its resampler for a PAL console (juke.c); NULL: none yet */
    uint32_t now;                   /* tick's last */
    nesp_run_t run;
    /* A track's names for the console's menu (NAME): the one it asked for,
     * and the one these are of, which tick reads. NESP_JUKE_LIST_NONE if
     * none. */
    uint16_t list_want;
    uint16_t list_index;
    uint8_t list_game_len;
    uint8_t list_track_len;
    uint8_t list_game[NESP_JUKE_TITLE_MAX];
    uint8_t list_track[NESP_JUKE_TITLE_MAX];
    /* For the nesp32's screen. */
    uint16_t named;                 /* the track `name` is of, or count if none */
    char name[NESP_JUKE_NAME];
    bool show;
    uint32_t shown_at;
    uint32_t resent;                /* replies the console asked for again */
    uint32_t underruns;             /* frames the console had nothing to play */
    uint8_t underruns_seen;
    bool underruns_known;
    /* The console's menu is one of three lists (NESP_LIST_*): the files,
     * a search's results, an opened game's tracks. The search and the game
     * are in `find` (juke.c), made at the first search; NULL: none. */
    uint8_t list;
    uint16_t files_index;           /* the files' track, while another list is shown */
    struct nesp_juke_find *find;
} nesp_juke_t;

/* PEER: two consoles playing one game, each with a nesp32 (peer.c). What
 * two nesp32s say first, each to the other: who they are, the version of
 * what follows (with NESP_PEER_PAL for a PAL console), and the application
 * on their console with its version. */
#define NESP_PEER_GREETING (4 + 1 + NESP_APP_ID + 1)
#define NESP_PEER_HELD 64
#define NESP_PEER_PADS 10           /* changes in a console's buttons kept for a line of the log */
#define NESP_PEER_ANSWER 128        /* the longest line the rendezvous answers that is kept */

typedef struct {
    const nesp_hal_t *hal;
    const nesp_sys_t *sys;
    uint8_t lobby;                  /* NESP_LOBBY_*, as it is while on a network */
    uint8_t target[4];              /* the address called */
    /* The greetings, once the connection is up. */
    bool greeting;
    uint32_t greeting_at;
    uint8_t greeted;                /* bytes of this one's sent */
    uint8_t heard_len;
    uint8_t heard[NESP_PEER_GREETING];
    /* A session: the consoles' buttons, a byte a tick each way. */
    bool lost;                      /* the connection is gone, and all it brought is in `remote` */
    uint8_t local_next;             /* this console's next tick to take */
    uint8_t remote_base;            /* the tick of remote[0] */
    uint8_t remote_len;
    uint8_t remote[NESP_PEER_HELD]; /* the other's buttons, not yet taken */
    /* The delay: what this console says it keeps, what it is advised,
     * and what goes into the advice (peer.c). */
    uint32_t now;                   /* the clock, as the last tick had it */
    uint8_t delay;                  /* 0: it has not said */
    uint8_t want;                   /* 0: no advice yet */
    uint8_t up;                     /* reports in a row that called for longer */
    uint8_t down;                   /* and for shorter */
    uint8_t told;                   /* this console's reports passed on: the count is their name */
    uint32_t told_at;
    uint32_t spread[NESP_ARQ_NEEDS];    /* the network's times, as they stood at the last report */
    uint32_t since[NESP_ARQ_NEEDS];     /* and those the last report had come since the one before */
    uint32_t watched_at;
    /* For the log: this console's buttons each time they changed, since the
     * last line of it. */
    uint8_t pad;                    /* as they last were */
    uint8_t pads;                   /* how many changes are in pad_log */
    uint32_t pad_changes;           /* how many there have been in the session */
    uint8_t pad_log[NESP_PEER_PADS][2];     /* the tick's low byte, and the buttons */
    /* For the log's line when the session ends (peer.c, "The end"): the
     * ticks each way, the digests at each tick whose low byte is FF, and
     * the times of the last exchange, the other's last buttons and the
     * connection's loss. */
    uint32_t exchanged_at;          /* this console's last exchange */
    bool over;                      /* the line has been said */
    uint32_t sent_ticks;            /* this console's ticks, in all */
    uint32_t came_ticks;            /* the other's */
    uint32_t came_at;               /* when the last of the other's came */
    uint32_t lost_at;
    uint32_t alike;                 /* ticks whose two digests were alike */
    uint32_t ours_at;               /* the tick of this console's last digest: 0 for none */
    uint32_t theirs_at;             /* and of the other's */
    uint8_t ours;
    uint8_t theirs;
    uint32_t differed_at;           /* the first tick whose digests differed: 0 for none */
    uint8_t differed[2];            /* this console's digest there, and the other's */
    /* For the nesp32's screen. */
    uint32_t requests;
    uint32_t repeats;               /* requests that brought nothing new */
    uint32_t again;                 /* of those, ones that sent buttons already held:
                                       the console did not hear the reply before */
    bool show;
    uint32_t shown_at;
    /* A meeting at the rendezvous (peer.c), and the line its last answer
     * was. What the link's task and the fetch's both touch is under the
     * hal's lock: which fetch is wanted, its answer, and that it ended. */
    const char *rendezvous;         /* its address, with no "/" after it */
    nesp_sink_t sink;
    uint32_t generation;
    uint8_t landed;                 /* 0, or how the fetch ended: 1 well, 2 badly */
    uint8_t answer_len;
    char answer[NESP_PEER_ANSWER];
    /* The link's task alone. */
    uint8_t meet;                   /* how far the meeting has got (peer.c) */
    bool hosting_room;              /* this one opened the room */
    char code[NESP_PEER_CODE];
    uint32_t session;
    uint8_t reason;                 /* NESP_MEET_*, when the lobby is FAILED */
    bool asking;                    /* a fetch is out, and has not been taken */
    uint32_t asked_at;
    uint8_t fails;                  /* of the host's asks, in a row */
    /* A session's line at a rate of its own (RATE): the rate the console
     * asked for, to be set once the answer has gone; the rate it is at, 0
     * for the link's; and when a good frame was last heard at it. */
    uint8_t rate_wanted;
    uint8_t rate;
    /* WIDE: the session's short TICKS replies have two bytes of data, room
     * for two ticks of the other's, for a console that sometimes leaves an
     * exchange out and has to catch up. */
    bool wide;
    uint32_t rate_heard_at;
    /* A game's save, the host's copied to the other before the first tick
     * (SAVE). Each nesp32 sends its console's sum and length, and, if the
     * two differ, the host's sends its save and the other's says when its
     * console has it. Only then do the ticks cross. */
    bool save_on;                   /* this console asked SAVE: the stream begins with a save's */
    uint8_t save_head[4];           /* this console's sum and length, as they cross */
    uint8_t save_head_sent;
    uint8_t their_head[4];
    uint8_t their_head_len;
    uint16_t save_len;
    uint16_t save_put;              /* the host: bytes of its save sent on */
    uint16_t save_come;             /* the other: bytes of the host's that have come */
    bool save_done_sent;            /* the other: its console has the host's save */
    bool save_done_heard;           /* the host: and it has heard so */
    uint8_t save_data[NESP_PEER_SAVE_MAX];
    /* A console's RAM (DUMP), and its lines for the log still to go. Last,
     * and kept through peer.c's reset(): a console that has given its
     * session up may say hello again before they have all gone. */
    uint8_t dump_lines;             /* 0: none */
    uint32_t dump_at;               /* when the next may go */
    uint32_t dump_tick;             /* the tick whose digests differed, or 0 */
    uint8_t dump[NESP_PEER_DUMP_BYTES];
    struct nesp_kept *kept;         /* where a whole dump is kept, or NULL */
} nesp_peer_t;

/* The last DUMP kept over power-off and said to the log again (kept.c):
 * NESP_KEPT_FIRST_MS after the first tick, and every NESP_KEPT_AGAIN_MS
 * after, NESP_KEPT_TELLINGS times. A ROM's hello begins them again
 * NESP_KEPT_FIRST_MS after it, and a new dump a minute after the log has
 * had it (a hello then leaves that minute be). */
#define NESP_KEPT_FIRST_MS 1000
#define NESP_KEPT_AGAIN_MS 60000
#define NESP_KEPT_TELLINGS 5
typedef struct nesp_kept {
    const nesp_hal_t *hal;
    const nesp_sys_t *sys;          /* whose hellos begin the tellings again, or NULL */
    uint32_t hellos;                /* the count of them last seen */
    bool loaded;                    /* the hal has been asked for the one kept */
    bool have;
    nesp_dump_head_t head;
    uint8_t ram[NESP_PEER_DUMP_BYTES];
    uint8_t line;                   /* of a telling, the next: 0 the first */
    uint8_t rounds;                 /* tellings still to come */
    uint32_t at;                    /* when the next line, or telling, may go */
    uint32_t now;
} nesp_kept_t;

void nesp_kept_init(nesp_kept_t *kept, const nesp_hal_t *hal, const nesp_sys_t *sys);
/* A whole DUMP: kept, and handed to the hal to keep. */
void nesp_kept_dump(nesp_kept_t *kept, uint32_t tick, const char *app, uint8_t app_version,
                    const uint8_t *ram);
/* The clock: the kept dump's lines for the log, when it is time. */
bool nesp_kept_tick(nesp_kept_t *kept, uint32_t now);

/* TUNER: a radio station as sampled sound (tuner.c). */
/* A page for a console's screen of what a station is playing, from the
 * title in its stream (news.c). The title is made plain in place. */
typedef uint8_t nesp_page_t[NESP_TUNER_NEWS_ROWS][NESP_TUNER_NEWS_COLUMNS];
void nesp_news_title(nesp_page_t page, uint8_t *title, size_t len);

struct nesp_tuner_work;             /* the decoder's memory, which the fetch's task has */

typedef struct {
    const nesp_hal_t *hal;
    nesp_raw_t *raw;
    nesp_sink_t sink;
    uint8_t state;                  /* NESP_TUNER_* */
    char why[NESP_TUNER_TEXT_MAX + 1];  /* with FAILED */
    char url[NESP_TUNER_URL_MAX + 1];   /* the station the next PLAY tunes in, as URL set it */
    char tuned[NESP_TUNER_URL_MAX + 1]; /* and the one that is tuned in, or was last */
    /* What the link's task and the fetch's both touch, under the hal's
     * lock: which fetch is wanted, the ring of levels for the console's
     * DAC that it fills, and that it has ended. */
    uint32_t generation;
    uint8_t *ring;
    uint32_t ring_size;
    uint32_t head;                  /* where the oldest level held is */
    uint32_t held;
    uint32_t dropped;               /* levels lost from a ring that was full */
    uint8_t landed;                 /* not 0: the fetch has ended, and landed_why says how */
    char landed_why[NESP_TUNER_TEXT_MAX + 1];
    /* The fetch's task alone. */
    struct nesp_tuner_work *work;
    /* The run that sends the ring. */
    nesp_run_t run;
    uint8_t sound;                  /* where it has got to (tuner.c) */
    bool press;                     /* the nesp32's button, pressed while the line was its */
    bool ended;
    bool lost;                      /* the stream ended, and all of it has been played */
    bool hushed;                    /* the console left the sound: paused */
    /* What the station is playing, from the titles in its stream: the
     * fetch's task lays a page out, and under the hal's lock puts it here
     * and counts it; the run takes a copy of the latest to send. */
    nesp_page_t title_page;
    uint32_t titles;                /* pages laid out since the station was tuned in */
    nesp_page_t page;               /* the run's: the page on its way */
    uint32_t page_title;            /* which of `titles` it is; 0, none yet */
    uint8_t mode;                   /* NESP_TUNER_MODE_*, as PLAY chose */
    uint8_t period;                 /* and its rate, in CPU cycles a bit */
    /* Where the run's eighth bit has got to (tuner.c). */
    uint8_t chan;
    uint8_t chan_char;              /* what is left of the character being sent, */
    uint8_t chan_bits;              /* and how many bits that is */
    uint16_t chan_at;               /* characters of the page that have gone */
    uint32_t chan_sent;             /* bits, since the run began */
    uint32_t chan_turn;             /* the count at which the next page goes */
    bool chan_fresh;                /* no page has gone in this run */
    uint8_t chan_trail;
    bool holding;                   /* the ring ran dry: the DAC is held until more has come */
    uint8_t last;                   /* the level last sent */
    uint32_t rise;                  /* samples of the ramp from the DAC's rest so far */
    uint32_t fall;                  /* and of the one back to it */
    uint32_t sent;
    uint32_t spoke;                 /* bytes heard from the console during the run */
    uint32_t spoke_at;              /* the count sent when the first of them came */
    /* For the nesp32's screen. */
    uint32_t dry;                   /* times the ring ran dry */
    bool show;
    uint32_t shown_at;
} nesp_tuner_t;

/* A Stick: the link and every service this firmware has. */
typedef struct {
    nesp_link_t link;
    nesp_sys_t sys;
    nesp_net_t net;
    nesp_diag_t diag;
    nesp_wiki_t wiki;
    nesp_raw_t raw;
    nesp_juke_t juke;
    nesp_peer_t peer;
    nesp_radar_t radar;
    nesp_tuner_t tuner;
    nesp_weather_t weather;
    nesp_bsky_t bsky;
    nesp_kbd_t kbd;
    nesp_http_t http;
    nesp_tape_t tape;
    nesp_term_t term;
    nesp_kept_t kept;
    nesp_service_t services[15];
} nesp_stick_t;

void nesp_stick_init(nesp_stick_t *stick, const nesp_hal_t *hal);

/* What a port does with a nesp32, in place of the link's own calls.
 *
 * Bytes from the UART. Returns the length of the reply written to out, as
 * nesp_link_feed does; while a run has the line they are the run's, or
 * nothing, and there is no reply. */
size_t nesp_stick_feed(nesp_stick_t *stick, const uint8_t *data, size_t len, uint8_t *out);

/* Call it after every feed, once the reply has been handed to the UART,
 * and every few milliseconds besides. True: call again within two. */
bool nesp_stick_tick(nesp_stick_t *stick, uint32_t now_ms);

/* Something that happened on the nesp32 (NESP_EVENT_*): a button. A service
 * in use may take it; otherwise the console hears of it, unless the queue
 * is full. */
void nesp_stick_event(nesp_stick_t *stick, uint8_t code, uint8_t arg);

void nesp_sys_service(nesp_service_t *service, nesp_sys_t *sys, nesp_link_t *link,
                      const nesp_hal_t *hal);
void nesp_net_service(nesp_service_t *service, nesp_net_t *net, const nesp_hal_t *hal);
void nesp_diag_service(nesp_service_t *service, nesp_diag_t *diag, nesp_link_t *link);
void nesp_kbd_service(nesp_service_t *service, nesp_kbd_t *kbd, const nesp_hal_t *hal);
void nesp_tape_service(nesp_service_t *service, nesp_tape_t *tape, const nesp_hal_t *hal);
void nesp_term_service(nesp_service_t *service, nesp_term_t *term, const nesp_hal_t *hal);
void nesp_wiki_service(nesp_service_t *service, nesp_wiki_t *wiki, const nesp_hal_t *hal);
void nesp_raw_service(nesp_service_t *service, nesp_raw_t *raw, nesp_link_t *link,
                      const nesp_hal_t *hal);
void nesp_juke_service(nesp_service_t *service, nesp_juke_t *juke, nesp_link_t *link,
                       nesp_raw_t *raw, const nesp_hal_t *hal);
void nesp_peer_service(nesp_service_t *service, nesp_peer_t *peer, const nesp_sys_t *sys,
                       const nesp_hal_t *hal);

void nesp_radar_service(nesp_service_t *service, nesp_radar_t *radar, const nesp_hal_t *hal);
void nesp_tuner_service(nesp_service_t *service, nesp_tuner_t *tuner, nesp_raw_t *raw,
                        const nesp_hal_t *hal);
void nesp_weather_service(nesp_service_t *service, nesp_weather_t *weather,
                          const nesp_hal_t *hal);
void nesp_bsky_service(nesp_service_t *service, nesp_bsky_t *bsky, const nesp_hal_t *hal);
void nesp_http_service(nesp_service_t *service, nesp_http_t *http, const nesp_hal_t *hal);

/* For a service with something to send as a run (JUKE's sampled sound).
 *
 * Agree to a run to the console at this rate, as RAW's own SEND does; the
 * caller's reply to the console is what tells it so. Asked again for a run
 * already agreed, it only starts the wait for it again. False: RAW was not
 * asked for in the hello, or the rate is none it has. */
bool nesp_raw_arm(nesp_raw_t *raw, uint8_t period, const nesp_run_t *run);

/* Call off a run that has been agreed and not begun. Its done is not
 * called. */
void nesp_raw_drop(nesp_raw_t *raw);

/* True while a run has the line: what the UART hears is not the link's. */
bool nesp_raw_owns_line(const nesp_raw_t *raw);

/* What the UART heard while a run had the line. */
void nesp_raw_heard(nesp_raw_t *raw, const uint8_t *data, size_t len);

/* A rip of a NES game's music (an uncompressed .vgm) as the .jbs file that
 * JUKE plays, into out (vgm.c). name is the title of one that has none of
 * its own, and may be NULL. False if it is not such a rip, or cannot be
 * played, or does not fit. work is somewhere to keep a frame of it. */
#define NESP_VGM_FRAME_WRITES 512   /* a frame's writes to the chip, at most */
typedef struct {
    uint8_t writes[NESP_VGM_FRAME_WRITES][2];   /* register and value, as they came */
    uint16_t count;
    uint8_t kept[NESP_VGM_FRAME_WRITES][2];     /* those of them that go */
    uint16_t events[2][NESP_VGM_FRAME_WRITES];
} nesp_vgm_t;

bool nesp_vgm_to_jbs(nesp_vgm_t *work, const uint8_t *vgm, size_t len, const char *name,
                     uint8_t *out, size_t max, size_t *out_len);

/* A .jbs made a frame at a time from a game's writes to its sound chip, as
 * they came (vgm.c), which is what the NSF's player has (nsf.c): the
 * converter's second half without its reader of rips. begin, then a frame
 * for every frame of the track, the first of them included, then end.
 * What the stream cannot carry is left out of a frame here, as it is from
 * a rip. False, from any of them: the track cannot be played, or does not
 * fit in out. The fields are vgm.c's. */
#define NESP_JBS_REGISTERS 0x18     /* $4000-$4017 */
typedef struct {
    bool has[NESP_JBS_REGISTERS];
    uint8_t value[NESP_JBS_REGISTERS];
} nesp_jbs_held_t;
typedef struct {
    nesp_vgm_t *work;
    uint8_t *out;
    size_t max;
    size_t len;
    bool full;
    size_t stream_at;               /* where in out the stream begins */
    nesp_jbs_held_t held;           /* what the console is known to hold */
    uint32_t waiting;               /* frames with nothing in them, not yet written */
    bool loop;                      /* the loop's frame has been come to */
    uint32_t loop_frame;
    uint32_t loop_offset;
    bool pal;
    nesp_jbs_held_t source;         /* a PAL rip's periods, as it wrote them */
    uint32_t frames;                /* given to nesp_jbs_frame */
    uint32_t taken;                 /* of the stream, by nesp_jbs_take */
} nesp_jbs_t;

bool nesp_jbs_begin(nesp_jbs_t *jbs, nesp_vgm_t *work, const char *title, uint8_t *out,
                    size_t max);
bool nesp_jbs_frame(nesp_jbs_t *jbs, const uint8_t (*writes)[2], size_t count);
bool nesp_jbs_end(nesp_jbs_t *jbs, size_t *out_len);
/* A stream made a frame at a time and taken as it is made, so that `out`
 * need hold only the header and a frame or so: the stream's bytes written
 * so far, from out (into dst, or nowhere if it is NULL), as many as max.
 * Returns how many. Frames with nothing in them are written only when a
 * frame after them has something, or at flush, which writes them out.
 * The header end writes then counts what was taken too. */
size_t nesp_jbs_take(nesp_jbs_t *jbs, uint8_t *dst, size_t max);
void nesp_jbs_flush(nesp_jbs_t *jbs);

/* Deflated data (RFC 1951) unpacked, all of it, into out (zip.c). False if
 * it is not deflate, or is cut short, or would not fit; *out_len is how
 * much it made. */
bool nesp_inflate(const uint8_t *in, size_t in_len, uint8_t *out, size_t out_max,
                  size_t *out_len);

/* A zip held in memory: its entries, from its central directory, as many
 * as max (zip.c). Returns how many it says it has that could be read,
 * which may be more. An entry whose data is not where its header says has
 * data NULL. */
typedef struct {
    const char *name;               /* not ended by a zero */
    uint16_t name_len;
    uint16_t method;                /* 0 stored, 8 deflated, and others */
    uint32_t packed_len;
    uint32_t len;
    const uint8_t *data;
} nesp_zip_entry_t;

size_t nesp_zip_entries(const uint8_t *zip, size_t len, nesp_zip_entry_t *entries, size_t max);
/* An entry's bytes, all `len` of them, into out. False: they are not there,
 * or do not fit, or are not stored or deflated, or are not right. */
bool nesp_zip_unpack(const nesp_zip_entry_t *entry, uint8_t *out, size_t max);

/* NSF: a game's music as the game has it, its own sound driver, run on a
 * 6502 of the nesp32's (nsf.c). The NSF is called as a console's player
 * of them calls it: INIT once for the song, then PLAY every frame. What
 * each call wrote to $4000-$4017 is in `writes`, in the order it came.
 *
 * open looks at the file, which must stay where it is while it plays.
 * start runs INIT for a song (0 is the first); play runs PLAY once. False
 * from either: the call did not return in time, ran an instruction this
 * 6502 does not have, or wrote more than `writes` holds. `why` says which. */
#define NESP_NSF_WRITES 256         /* a call's writes to the sound chip, at most */
#define NESP_NSF_INIT_STEPS 1000000u    /* instructions INIT may take */
#define NESP_NSF_PLAY_STEPS 30000u      /* and PLAY: some frames' worth */
#define NESP_NSF_FRAME_US 16639u        /* an NTSC console's frame, in microseconds */
enum {
    NESP_NSF_OK,
    NESP_NSF_NOT_NSF,               /* not an NSF, or one cut short */
    NESP_NSF_CHIPS,                 /* it needs a sound chip of a cartridge's: `chips` */
    NESP_NSF_LOAD,                  /* its load address is not in $8000-$FFFF */
    NESP_NSF_SONG,                  /* it has no such song */
    NESP_NSF_SLOW,                  /* INIT or PLAY did not return */
    NESP_NSF_OPCODE,                /* an instruction no NES's 6502 runs as documented */
    NESP_NSF_MANY,                  /* a call wrote more than `writes` holds */
    NESP_NSF_STOPPED,               /* `stop` was set */
};
#define NESP_NSF_VRC6 0x01
#define NESP_NSF_VRC7 0x02
#define NESP_NSF_FDS 0x04
#define NESP_NSF_MMC5 0x08
#define NESP_NSF_N163 0x10
#define NESP_NSF_5B 0x20
typedef struct {
    /* The 6502. */
    uint8_t a, x, y, s, p;
    uint16_t pc;
    uint32_t cycles;                /* all it has run, counted as an NES's 6502 counts them */
    uint8_t ram[0x800];
    uint8_t wram[0x2000];           /* $6000-$7FFF */
    /* The file. */
    const uint8_t *data;            /* its program and data, after the header */
    uint32_t data_len;
    uint16_t load, init, play;
    uint32_t speed;                 /* PLAY's period, in microseconds */
    uint8_t songs;                  /* how many */
    uint8_t first;                  /* the song a player begins with (0 is the first) */
    uint8_t chips;
    char name[33];                  /* the game's, from the header */
    bool banked;
    uint8_t initial_banks[8];
    uint8_t banks[8];               /* the 4 KB at $8000, $9000 ... $F000 */
    /* What the last call did. */
    uint8_t writes[NESP_NSF_WRITES][2];
    uint16_t count;
    uint8_t why;
    /* A frame's writes, of INIT's and PLAY's calls in it (nesp_nsf_to_jbs). */
    uint8_t frame[NESP_VGM_FRAME_WRITES][2];
    uint16_t frame_count;
    uint32_t frame_index;           /* the frame nesp_nsf_frame makes next */
    uint32_t plays;                 /* PLAY's calls, so far, and one */
    uint32_t next_play;             /* the frame the next falls in */
    /* A track's frame, with its fade (nesp_nsf_to_jbs). */
    uint8_t shaped[NESP_VGM_FRAME_WRITES + 4][2];
    uint16_t shaped_count;
    /* May be NULL. Set, a frame asked for is not made (NESP_NSF_STOPPED):
     * another task's way to call a long run off. open clears it. */
    const volatile bool *stop;
    /* May be NULL. Called every NESP_NSF_PACE frames, with pace_ctx: a
     * task that runs the 6502 for a long while may rest there, so that
     * the tasks below it get some time. open clears it. */
    void (*pace)(void *ctx);
    void *pace_ctx;
} nesp_nsf_t;
#define NESP_NSF_PACE 64

bool nesp_nsf_open(nesp_nsf_t *nsf, const uint8_t *file, size_t len);
bool nesp_nsf_start(nesp_nsf_t *nsf, uint8_t song);
bool nesp_nsf_play(nesp_nsf_t *nsf);

/* The frame a PLAY falls in: the nth after INIT's, which is frame 0. A
 * PLAY of a console's own rate, near enough, is one a frame; one of
 * another rate goes where its time puts it, so some frames have two, or
 * none. */
uint32_t nesp_nsf_frame_of_play(const nesp_nsf_t *nsf, uint32_t n);

/* A song a frame at a time: begin runs INIT, and each frame then the PLAYs
 * that fall in the next frame, whose writes are then in `frame`. The
 * first frame has INIT's writes too. False with `why`, as start and play. */
bool nesp_nsf_begin(nesp_nsf_t *nsf, uint8_t song);
bool nesp_nsf_frame(nesp_nsf_t *nsf);

/* How loud the APU's channels are, as far as a track's fade and its end
 * need to know (apps/jukebox/tools/apu_level.py): the envelopes, the
 * length counters and the triangle's linear counter, clocked four times a
 * frame as an NTSC console's frame sequencer does. */
typedef struct {
    uint8_t length;
    bool halt;
    bool constant;
    uint8_t volume;                 /* the constant volume, or the envelope's period */
    bool start;
    uint8_t divider;
    uint8_t decay;
    uint16_t period;                /* a pulse's timer */
} nesp_apu_channel_t;
typedef struct {
    nesp_apu_channel_t channels[4]; /* pulse 1, pulse 2, triangle, noise */
    uint8_t enabled;
    uint8_t linear;
    uint8_t linear_reload;
    bool linear_control;
    bool reload;
} nesp_apu_level_t;

void nesp_apu_level_init(nesp_apu_level_t *level);
void nesp_apu_level_write(nesp_apu_level_t *level, uint8_t reg, uint8_t value);
void nesp_apu_level_frame(nesp_apu_level_t *level);
uint8_t nesp_apu_channel_level(const nesp_apu_channel_t *channel);
bool nesp_apu_level_audible(const nesp_apu_level_t *level);

/* A track: a song of an NSF's with its name, length and fade, from the
 * .m3u beside it or from an NSFe's own chunks (apps/jukebox/tools/m3u.py
 * and nsf.py). A length or fade of -1 is one not given. */
#define NESP_NSF_TITLE 128          /* a title's bytes, and its zero: m3u.py's TITLE_MAX + 1 */
typedef struct {
    uint8_t song;                   /* 0 is the NSF's first */
    char title[NESP_NSF_TITLE];
    int64_t length_ms;
    int64_t fade_ms;
} nesp_nsf_track_t;

/* The tracks of a playlist's NSF lines, in its order, as many as max.
 * Returns how many there are, which may be more. */
size_t nesp_m3u_tracks(const uint8_t *text, size_t len, nesp_nsf_track_t *tracks, size_t max);
/* An NSFe's own tracks, likewise: in its playlist's order (plst), or each
 * of its songs. 0 for an NSF, or a file that is neither. */
size_t nesp_nsfe_tracks(const uint8_t *file, size_t len, nesp_nsf_track_t *tracks, size_t max);

/* A track's length and fade where none is given, and its end at silence. */
#define NESP_NSF_LIMIT_MS 150000
#define NESP_NSF_FADE_MS 3000
#define NESP_NSF_SILENCE_FRAMES 120 /* this long with nothing to hear is the end, */
#define NESP_NSF_TAIL_FRAMES 30     /* and this much of it is kept */
/* Milliseconds as an NTSC console's frames, 60.0988 a second, for a day at
 * most. */
uint32_t nesp_nsf_frames_of(int64_t ms);

/* How many frames a track of a song has: length + fade, or fewer if it
 * falls silent first. It runs the song to its end to find out. */
bool nesp_nsf_track_end(nesp_nsf_t *nsf, uint8_t song, uint32_t length, uint32_t fade,
                        uint32_t *end);

/* A track of a song as a .jbs file into out: `length` frames and a fade
 * of `fade`, or to where it falls silent, with this title ("game -
 * track"). False with `why` if it cannot be played, and NESP_NSF_OK there
 * if it did not fit. */
bool nesp_nsf_to_jbs(nesp_nsf_t *nsf, nesp_vgm_t *work, uint8_t song, uint32_t length,
                     uint32_t fade, const char *title, uint8_t *out, size_t max,
                     size_t *out_len);

/* A track of an NSF made as it plays: the same .jbs file nesp_nsf_to_jbs
 * makes, read as a file is (the hal's track_read), its bytes made a frame
 * at a time into a ring as they are wanted.
 *
 * begin runs the track once to find its end, which gives its header's
 * frames, and begins again for its bytes. How many bytes it is, is not
 * known until they are all made: the header says NESP_NSF_STREAM_UNKNOWN,
 * and size is as big as that, also after. At the stream's end ready says
 * there is nothing more to wait for, as at a file's end, and read gives
 * nothing more. (A count of them first would run the 6502 and
 * the encoder through the whole track, twice the wait before it plays.) make makes another frame of them, if the ring has
 * room for it; ready says how many of the bytes from an offset are made,
 * and read copies them, as a file's. A read further back than the ring
 * holds (the track played again from its start) begins the making again
 * from there. The file must stay where it is while the track is made.
 *
 * begin false: the track cannot be played (`nsf.why`), or its header does
 * not fit. make false: nothing was made, because the ring is full, or the
 * track is all made, or it failed (`failed`): a song that played its
 * first pass plays its second the same, so that is not to be looked for. */
#define NESP_NSF_RING 2048          /* bytes of the stream kept */
#define NESP_NSF_FRAME_ROOM 512     /* the most a frame's records may take, and their waits */
typedef struct {
    nesp_nsf_t nsf;
    nesp_vgm_t work;
    nesp_jbs_t jbs;
    nesp_apu_level_t level;
    uint8_t held[3];
    const uint8_t *file;
    size_t file_len;
    uint8_t song;
    uint32_t length, fade, end;     /* in frames */
    char title[256];
    uint32_t index;                 /* the next frame to make */
    uint8_t out[24 + 1 + 255 + NESP_NSF_FRAME_ROOM];   /* the encoder's */
    uint8_t head[24 + 1 + 255];     /* the file's header and title */
    uint16_t head_len;
    uint32_t stream_len;
    uint8_t ring[NESP_NSF_RING];
    uint32_t made;                  /* of the stream, so far */
    uint32_t wanted;                /* where in the stream the last read began */
    bool done;
    bool failed;
    /* NULL, or set before begin, which keeps them and gives them to `nsf`:
     * so a maker's memory is zeroed before its first begin. */
    const volatile bool *stop;
    void (*pace)(void *ctx);
    void *pace_ctx;
} nesp_nsf_maker_t;
#define NESP_NSF_STREAM_UNKNOWN 0x7FFFFFFFu   /* a made track's length, until it is all made */

bool nesp_nsf_maker_begin(nesp_nsf_maker_t *maker, const uint8_t *file, size_t len,
                          uint8_t song, uint32_t length, uint32_t fade, const char *title);
bool nesp_nsf_maker_make(nesp_nsf_maker_t *maker);
uint32_t nesp_nsf_maker_size(const nesp_nsf_maker_t *maker);
size_t nesp_nsf_maker_ready(nesp_nsf_maker_t *maker, uint32_t offset, size_t len);
size_t nesp_nsf_maker_read(nesp_nsf_maker_t *maker, uint32_t offset, uint8_t *out, size_t len);

/* ZOPHAR: a game's music from Zophar's Domain (zophar.c). A search for
 * words, among its NES games; and a game of the results opened: its page
 * fetched for the link to its zip, and the zip for its NSF and playlist.
 * The jukebox's (apps/jukebox/PLAN.md); the link's task asks, and the
 * fetch's task does the rest, as WIKI's do. */
#define NESP_ZOPHAR_GAMES 255       /* results kept, at most */
#define NESP_ZOPHAR_SLUG 96         /* the game's page, after /music/nintendo-nes-nsf/ */
#define NESP_ZOPHAR_NAME 64         /* a title's bytes and its zero */
#define NESP_ZOPHAR_YEAR 8
#define NESP_ZOPHAR_MAKER 32
#define NESP_ZOPHAR_URL 256
#define NESP_ZOPHAR_WHY 29          /* a line of the console's screen, and its zero */
#define NESP_ZOPHAR_WORDS 30
#define NESP_ZOPHAR_ZIP_MAX (1024u * 1024u)
#define NESP_ZOPHAR_TRACKS 256
#define NESP_ZOPHAR_TAG 512         /* a tag's bytes kept: more of one is not read */
#define NESP_ZOPHAR_TEXT 128

typedef struct {
    char slug[NESP_ZOPHAR_SLUG];
    char title[NESP_ZOPHAR_NAME];
    char year[NESP_ZOPHAR_YEAR];
    char maker[NESP_ZOPHAR_MAKER];  /* who made it: its developer */
} nesp_zophar_game_t;

/* A page of Zophar's, read as it comes (zophar.c): its search results, or
 * a game's link to its zip and its tracks' names. */
typedef struct {
    void *ctx;
    void (*game)(void *ctx, const nesp_zophar_game_t *game);
    void (*track)(void *ctx, const char *name);
    /* What it is in. */
    uint8_t mode;
    char tag[NESP_ZOPHAR_TAG];
    uint16_t tag_len;
    bool tag_over;
    uint8_t raw;                    /* in a script or a style, which hold no tags */
    uint8_t raw_match;
    char text[NESP_ZOPHAR_TEXT];
    uint16_t text_len;
    bool spaced;                    /* a space is due before more text */
    char entity[12];                /* an entity's name, after its & */
    uint8_t entity_len;
    bool in_entity;
    uint8_t utf8_left;              /* of a character of several bytes */
    uint8_t table;                  /* the list of games, or of tracks */
    uint8_t cell;
    bool in_link;
    nesp_zophar_game_t row;
    bool row_game;                  /* this row's link is to a game */
    char zip[NESP_ZOPHAR_URL];      /* a game's page's link to its NSF's zip */
} nesp_zophar_page_t;

void nesp_zophar_page_init(nesp_zophar_page_t *page, void *ctx,
                           void (*game)(void *, const nesp_zophar_game_t *),
                           void (*track)(void *, const char *));
void nesp_zophar_page_feed(nesp_zophar_page_t *page, const uint8_t *data, size_t len);

/* The addresses: a search for words (as typed: 1 to NESP_ZOPHAR_WORDS), and
 * a game's page. Return their length; 0 if they do not fit. */
size_t nesp_zophar_search_url(const char *words, size_t len, char *out, size_t max);
size_t nesp_zophar_page_url(const char *slug, char *out, size_t max);

enum {
    NESP_ZOPHAR_IDLE,
    NESP_ZOPHAR_SEARCHING,
    NESP_ZOPHAR_FOUND,              /* the results are there, perhaps none */
    NESP_ZOPHAR_OPENING,
    NESP_ZOPHAR_OPENED,             /* a game's NSF and its tracks: take them */
    NESP_ZOPHAR_FAILED,             /* why says it */
};

typedef struct {
    const nesp_hal_t *hal;
    nesp_sink_t sink;
    /* What the link's task and the fetch's both touch, under the hal's lock. */
    uint8_t state;
    char why[NESP_ZOPHAR_WHY];
    uint32_t generation;            /* the fetch that is wanted */
    uint8_t wanted_step;            /* and what it is of */
    bool page_landed;               /* a game's page is read: its zip is to be fetched */
    nesp_zophar_game_t *games;      /* NESP_ZOPHAR_GAMES of them, allocated once */
    uint16_t game_count;
    uint16_t opened;                /* the game being opened, or opened */
    uint8_t *nsf;                   /* an opened game's, until taken */
    size_t nsf_len;
    nesp_nsf_track_t *tracks;
    uint16_t track_count;
    /* The fetch's task alone. */
    uint32_t parsing;               /* the fetch the rest is in the middle of */
    uint8_t step;                   /* what that fetch is of */
    nesp_zophar_page_t page;
    char zip_url[NESP_ZOPHAR_URL];
    char (*names)[NESP_ZOPHAR_NAME];    /* the game's page's track names */
    uint16_t name_count;
    uint8_t *zip;
    size_t zip_len, zip_max;
    uint16_t status;                /* of the reply */
    bool known;                     /* its length was given */
    uint32_t length;
} nesp_zophar_t;

/* init allocates the results' room, and false if there is none. search
 * and open begin a fetch, in place of any under way; false if it cannot
 * even begin (no Wi-Fi, out of memory), with why. state is what there is,
 * and why with it. take hands an opened game's NSF and tracks over, to be
 * released with the hal's release; false if there is none. */
bool nesp_zophar_init(nesp_zophar_t *zophar, const nesp_hal_t *hal);
void nesp_zophar_free(nesp_zophar_t *zophar);
bool nesp_zophar_search(nesp_zophar_t *zophar, const char *words, size_t len);
bool nesp_zophar_open(nesp_zophar_t *zophar, uint16_t index);
uint8_t nesp_zophar_state(nesp_zophar_t *zophar, char *why);
bool nesp_zophar_take(nesp_zophar_t *zophar, uint8_t **nsf, size_t *nsf_len,
                      nesp_nsf_track_t **tracks, uint16_t *track_count);
/* The link's task's, often: a game's page that has been read has its zip
 * fetched from here. */
void nesp_zophar_tick(nesp_zophar_t *zophar);
/* A result, while the state is FOUND or after: false past the last. */
bool nesp_zophar_game(nesp_zophar_t *zophar, uint16_t index, nesp_zophar_game_t *game);
uint16_t nesp_zophar_games(nesp_zophar_t *zophar);

#ifdef __cplusplus
}
#endif

#endif
