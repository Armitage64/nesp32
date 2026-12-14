/* PEER: two consoles playing one two-player game, each with a nesp32, and
 * the nesp32s joined over the network (docs/PROTOCOL.md). nes-drmario's
 * netplay is the first to use it.
 *
 * Both consoles run the whole game, and only buttons cross: a byte for each
 * tick of the game, each way. A console takes a tick only when it holds
 * both players' buttons for it, so nothing here has to know what a button
 * is, or keep time. It is a lobby, in which one nesp32 waits and the other
 * calls it, and then a relay.
 *
 * The connection is the hardware's (nesp_hal_t's peer_*): a stream of bytes
 * each way, made and fed by another task. Once it is up each nesp32 says
 * what it is, and what is on its console, before either calls it a game:
 * something else that finds the port is not taken for a console, and
 * neither is another game. After the greetings a byte's place in the stream
 * is its tick, counted from 0.
 *
 * The console names ticks by their low 8 bits. It is never more than a few
 * ticks from what this side holds, so that is enough to tell which is
 * meant.
 *
 * Across the Internet two nesp32s meet at a rendezvous (server/rendezvous
 * in this repo) instead: the host opens a room there and shows its code,
 * player 2 enters the code, each is told the other's addresses, and both
 * send to each other's at once, which opens each one's router to the
 * other (issue #12). From there it is the same connection.
 *
 * Every op may be asked again with nothing done twice: an order that is
 * already what the nesp32 is doing changes nothing, and buttons it has
 * taken are passed over. So no reply here is held for a repeat.
 *
 * A session's line may run faster than the link's (RATE), when the console
 * asks: its serial routines are built for one rate, and a ROM that does not
 * ask is never at another. The answer goes at the link's rate, and the
 * UART changes once it has gone. It goes back to the link's when no good
 * frame has come for PEER_RATE_QUIET_MS: a console that was reset begins
 * again at the link's rate, and is heard only there.
 */
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "nesp_services.h"

#define GREETING NESP_PEER_GREETING
_Static_assert(1 + NESP_PEER_PER_FRAME <= NESP_SHORT_DATA, "TICKS does not fit a short frame");
_Static_assert(NESP_PEER_PER_FRAME == 2, "a short frame's length is by counts of 2 and under");
#define DUMP_LINES (NESP_PEER_DUMP_BYTES / NESP_PEER_DUMP_LINE)
_Static_assert(DUMP_LINES + 2 < 255, "a dump's lines, a heading and an end are counted in a byte");
#define SHOW_MS 500
#define WATCH_MS 2000
#define STOPPED_MS 1000            /* a session's console that has not asked for this long has stopped */
#define RADIO_TEXT 256             /* a line of the log */
#define RENDEZVOUS "https://nesp32-rendezvous.retrobits.workers.dev"
#define AGENT "nesp32-peer/0.1 (PEER on a nesp32; +https://github.com/Armitage64/nesp32)"
#define URL_MAX 256
#define CANDIDATES_TEXT (NESP_PEER_CANDIDATES * 22)
#define ROOM_REPLY 11
#define LANDED_WELL 1
#define LANDED_BADLY 2
/* A room's code is these letters: no 0 or O, no 1 or I. */
static const char alphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";

/* How far a meeting at the rendezvous has got. */
enum {
    MEET_NONE,                      /* there is none: an address was entered, or nothing */
    MEET_GATHERING,                 /* finding this one's addresses */
    MEET_OPENING,                   /* asking for a room */
    MEET_WAITING,                   /* in it, asking whether player 2 has come */
    MEET_JOINING,                   /* player 2, asking for the host's addresses */
    MEET_PUNCHING                   /* each sends to the other: the connection's, from here */
};
_Static_assert(NESP_ARQ_NEEDS == 6, "watch() names six counts");

static const char greeting_mark[4] = {'N', 'E', 'S', 'P'};

static bool up(uint8_t conn)
{
    return conn == NESP_CONN_ANSWERED || conn == NESP_CONN_CALLED;
}

static bool in_session(const nesp_peer_t *peer)
{
    return peer->lobby == NESP_LOBBY_HOST || peer->lobby == NESP_LOBBY_GUEST;
}

/* Is this nesp32 on a network, and at what address? */
static bool online(const nesp_peer_t *peer, uint8_t *address)
{
    nesp_wifi_t wifi;
    memset(&wifi, 0, sizeof(wifi));
    peer->hal->wifi(peer->hal->ctx, &wifi);
    memcpy(address, wifi.address, 4);
    return wifi.state == NESP_WIFI_JOINED;
}

/* Whatever connection there is, or is being made, is over. */
static void lock(nesp_peer_t *peer)
{
    peer->hal->lock(peer->hal->ctx);
}

static void unlock(nesp_peer_t *peer)
{
    peer->hal->unlock(peer->hal->ctx);
}

/* For the log: the line's rate changed, and why. */
static void rate_said(nesp_peer_t *peer, const char *why)
{
    char text[96];
    if (peer->hal->watch == NULL) {
        return;
    }
    snprintf(text, sizeof(text), "line at %u cycles a bit: %s",
             (unsigned)(peer->rate != 0 ? peer->rate : NESP_PERIOD), why);
    peer->hal->watch(peer->hal->ctx, text);
}

/* The line at the link's rate again, if a session had it at its own. */
static void rate_off(nesp_peer_t *peer, const char *why)
{
    peer->rate_wanted = 0;
    if (peer->rate != 0) {
        peer->rate = 0;
        peer->hal->line_rate(peer->hal->ctx, NESP_PERIOD);
        rate_said(peer, why);
    }
}

/* A good frame, at whatever rate the line is. */
static void heard(nesp_peer_t *peer)
{
    peer->rate_heard_at = peer->now;
}

/* No fetch is wanted any more: a sink hears no more of the last. */
static void unask(nesp_peer_t *peer)
{
    if (peer->asking) {
        peer->hal->fetch_stop(peer->hal->ctx);
    }
    lock(peer);
    peer->generation++;
    peer->landed = 0;
    unlock(peer);
    peer->asking = false;
}

static void farewell(nesp_peer_t *peer, const char *why);

static void drop(nesp_peer_t *peer)
{
    farewell(peer, "left");
    peer->hal->peer_close(peer->hal->ctx);
    unask(peer);
    peer->meet = MEET_NONE;
    peer->hosting_room = false;
    peer->reason = NESP_MEET_NONE;
    peer->lobby = NESP_LOBBY_IDLE;
    peer->greeting = false;
    peer->lost = false;
    peer->remote_len = 0;
    peer->show = true;
}

/* --- the greetings ------------------------------------------------------------- */

static void greeting(const nesp_peer_t *peer, uint8_t *out)
{
    memcpy(out, greeting_mark, sizeof(greeting_mark));
    /* A PAL console runs the game at 50 ticks a second, and an NTSC one
     * at 60: two of a region play, and only two of a region (docs/PAL.md).
     * An NTSC one's greeting is as it was before there were PAL ones. */
    out[4] = (uint8_t)(NESP_PEER_VERSION
                       | (peer->sys->link->region == NESP_REGION_PAL ? NESP_PEER_PAL : 0));
    memcpy(out + 5, peer->sys->app, NESP_APP_ID);
    out[5 + NESP_APP_ID] = peer->sys->app_version;
}

/* The other end is not one of these, or not the same game, or has gone.
 * One that hosts goes on waiting for the right caller. */
static void refuse(nesp_peer_t *peer)
{
    peer->greeting = false;
    peer->hal->peer_close(peer->hal->ctx);
    if (peer->meet != MEET_NONE) {
        /* The rendezvous let only the same game in: it is not one. */
        peer->lobby = NESP_LOBBY_FAILED;
        peer->reason = NESP_MEET_MISMATCH;
    } else if (peer->lobby != NESP_LOBBY_HOSTING
               || !peer->hal->peer_listen(peer->hal->ctx, NESP_PEER_PORT)) {
        peer->lobby = NESP_LOBBY_FAILED;
    }
    peer->show = true;
}

static void greet(nesp_peer_t *peer, uint8_t conn, uint32_t now)
{
    uint8_t mine[GREETING];
    greeting(peer, mine);
    if (peer->greeted < GREETING) {
        size_t sent = peer->hal->peer_send(peer->hal->ctx, mine + peer->greeted,
                                           (size_t)(GREETING - peer->greeted));
        peer->greeted = (uint8_t)(peer->greeted + sent);
    }
    size_t came = peer->hal->peer_recv(peer->hal->ctx, peer->heard + peer->heard_len,
                                       (size_t)(GREETING - peer->heard_len));
    peer->heard_len = (uint8_t)(peer->heard_len + came);
    if (peer->heard_len == GREETING && peer->greeted == GREETING) {
        if (memcmp(peer->heard, mine, GREETING) != 0) {
            refuse(peer);
            return;
        }
        /* A game. The one that was called is player 1. */
        bool called = peer->lobby == NESP_LOBBY_CONNECTING;
        peer->greeting = false;
        peer->lobby = called ? NESP_LOBBY_GUEST : NESP_LOBBY_HOST;
        peer->lost = false;
        peer->local_next = 0;
        peer->remote_base = 0;
        peer->remote_len = 0;
        peer->requests = 0;
        peer->repeats = 0;
        peer->again = 0;
        peer->delay = peer->want = 0;
        peer->up = peer->down = 0;
        peer->told = 0;
        peer->pad = 0;
        peer->pads = 0;
        peer->pad_changes = 0;
        peer->over = false;
        peer->sent_ticks = peer->came_ticks = 0;
        peer->exchanged_at = peer->came_at = peer->lost_at = now;
        peer->alike = 0;
        peer->ours_at = peer->theirs_at = peer->differed_at = 0;
        peer->wide = false;
        peer->save_on = false;
        peer->save_head_sent = 0;
        peer->their_head_len = 0;
        peer->save_put = 0;
        peer->save_come = 0;
        peer->save_done_sent = false;
        peer->save_done_heard = false;
        memset(peer->spread, 0, sizeof(peer->spread));
        memset(peer->since, 0, sizeof(peer->since));
        {
            uint8_t none[NESP_ARQ_NOTE] = {0};
            peer->hal->peer_note(peer->hal->ctx, none);
        }
        peer->show = true;
        if (called && peer->meet == MEET_NONE) {
            peer->hal->peer_keep(peer->hal->ctx, peer->target);
        }
    } else if (!up(conn) || now - peer->greeting_at >= NESP_PEER_GREET_MS) {
        refuse(peer);
    }
}

/* --- the end ------------------------------------------------------------------- */

/* When a session ends, one line for the log, to tell why from: how far
 * each console's buttons got, whether the digests were alike, and when
 * the other's buttons last came and the connection went, each counted
 * back from this console's last exchange.
 *
 * Each of nesp32's netplay games sends a digest of its game in place of
 * its buttons at every tick whose low byte is FF, and gives the session up
 * when the two differ; or when it has had none of the other's buttons for
 * 240 NMIs, or the connection is gone. The console says nothing of which,
 * and goes back to its title, where it makes no more exchanges: so the
 * line is said once it has made none for STOPPED_MS, as well as when the
 * session is left or the console says hello. */

/* A digest: this console's (ours) or the other's, at its tick. */
static void digest(nesp_peer_t *peer, bool ours, uint32_t tick, uint8_t value)
{
    if (ours) {
        peer->ours_at = tick;
        peer->ours = value;
    } else {
        peer->theirs_at = tick;
        peer->theirs = value;
    }
    if (peer->ours_at != peer->theirs_at) {
        return;                     /* the other of the two is still to come */
    }
    if (peer->ours == peer->theirs) {
        peer->alike++;
    } else if (peer->differed_at == 0) {
        peer->differed_at = tick;
        peer->differed[0] = peer->ours;
        peer->differed[1] = peer->theirs;
    }
}

/* How long before this console's last exchange `at` was, or after it,
 * into out. */
static size_t from_end(char *out, size_t size, const nesp_peer_t *peer, uint32_t at)
{
    int32_t before = (int32_t)(peer->exchanged_at - at);
    int written = snprintf(out, size, "%ld ms %s the end", (long)(before < 0 ? -before : before),
                           before < 0 ? "after" : "before");
    return written < 0 ? 0 : (size_t)written;
}

static void farewell(nesp_peer_t *peer, const char *why)
{
    if (peer->over || peer->requests == 0
        || (peer->lobby != NESP_LOBBY_HOST && peer->lobby != NESP_LOBBY_GUEST)) {
        return;
    }
    peer->over = true;
    if (peer->hal->watch == NULL) {
        return;
    }
    char text[RADIO_TEXT];
    size_t length = (size_t)snprintf(text, sizeof(text), "session over, %s: ticks %lu sent, %lu came",
                                     why, (unsigned long)peer->sent_ticks,
                                     (unsigned long)peer->came_ticks);
    if (peer->came_ticks != 0 && length < sizeof(text)) {
        length += (size_t)snprintf(text + length, sizeof(text) - length, ", the last ");
    }
    if (peer->came_ticks != 0 && length < sizeof(text)) {
        length += from_end(text + length, sizeof(text) - length, peer, peer->came_at);
    }
    if (peer->differed_at != 0 && length < sizeof(text)) {
        length += (size_t)snprintf(text + length, sizeof(text) - length,
                                   "; digests alike %lu, then differed at tick %lu: this %02x, the other %02x",
                                   (unsigned long)peer->alike, (unsigned long)peer->differed_at,
                                   peer->differed[0], peer->differed[1]);
    } else if (length < sizeof(text)) {
        length += (size_t)snprintf(text + length, sizeof(text) - length, "; digests alike %lu",
                                   (unsigned long)peer->alike);
    }
    if (peer->differed_at == 0 && peer->ours_at > peer->theirs_at && length < sizeof(text)) {
        length += (size_t)snprintf(text + length, sizeof(text) - length,
                                   ", the other's at tick %lu not come", (unsigned long)peer->ours_at);
    }
    if (peer->lost && length < sizeof(text)) {
        length += (size_t)snprintf(text + length, sizeof(text) - length, "; connection lost ");
    }
    if (peer->lost && length < sizeof(text)) {
        from_end(text + length, sizeof(text) - length, peer, peer->lost_at);
    }
    peer->hal->watch(peer->hal->ctx, text);
}

/* DUMP: a piece of the console's RAM, sent when its digest differed from
 * the other's. The piece that ends at the end finishes it, and its lines
 * go to the log from the next tick, the first of them saying what it is. */
static void dump(nesp_peer_t *peer, const nesp_request_t *request, nesp_reply_t *reply)
{
    if (request->len < 2) {
        reply->status = NESP_ST_BAD_ARG;
        return;
    }
    size_t offset = (size_t)request->data[0] | (size_t)request->data[1] << 8;
    size_t count = (size_t)(request->len - 2);
    if (offset > NESP_PEER_DUMP_BYTES || count > NESP_PEER_DUMP_BYTES - offset) {
        reply->status = NESP_ST_BAD_ARG;
        return;
    }
    memcpy(peer->dump + offset, request->data + 2, count);
    if (count != 0 && offset + count == NESP_PEER_DUMP_BYTES) {
        peer->dump_lines = DUMP_LINES + 2;     /* a heading, the lines, an end */
        peer->dump_at = peer->now;
        peer->dump_tick = peer->differed_at;
        if (peer->kept != NULL) {
            nesp_kept_dump(peer->kept, peer->dump_tick, peer->sys->app, peer->sys->app_version,
                           peer->dump);
        }
    }
}

/* The dump's next line for the log, when it is time. */
static void dump_said(nesp_peer_t *peer, uint32_t now)
{
    if (peer->dump_lines == 0 || (int32_t)(now - peer->dump_at) < 0 || peer->hal->watch == NULL) {
        return;
    }
    char text[RADIO_TEXT];
    if (peer->dump_lines == DUMP_LINES + 2) {
        char app[NESP_APP_ID + 1];
        for (size_t index = 0; index < NESP_APP_ID; index++) {
            char letter = peer->sys->app[index];
            app[index] = letter > ' ' && letter < 0x7F ? letter : '-';
        }
        app[NESP_APP_ID] = 0;
        size_t length;
        if (peer->dump_tick != 0) {
            length = (size_t)snprintf(text, sizeof(text), "dump of the console's RAM, as it stood at "
                                      "tick %lu, whose digests differed: %u bytes",
                                      (unsigned long)peer->dump_tick, (unsigned)NESP_PEER_DUMP_BYTES);
        } else {
            length = (size_t)snprintf(text, sizeof(text), "dump of the console's RAM: %u bytes",
                                      (unsigned)NESP_PEER_DUMP_BYTES);
        }
        if (length < sizeof(text)) {
            snprintf(text + length, sizeof(text) - length, "; app %s version %u", app,
                     (unsigned)peer->sys->app_version);
        }
    } else if (peer->dump_lines == 1) {
        snprintf(text, sizeof(text), "dump end");
    } else {
        size_t from = (size_t)(DUMP_LINES + 1 - peer->dump_lines) * NESP_PEER_DUMP_LINE;
        size_t length = (size_t)snprintf(text, sizeof(text), "dump %04x:", (unsigned)from);
        for (size_t index = 0; index < NESP_PEER_DUMP_LINE && length + 3 < sizeof(text); index++) {
            length += (size_t)snprintf(text + length, sizeof(text) - length, "%s%02x",
                                       index == 0 ? " " : "", peer->dump[from + index]);
        }
    }
    peer->hal->watch(peer->hal->ctx, text);
    peer->dump_lines--;
    peer->dump_at = now + NESP_PEER_DUMP_EVERY_MS;
}

/* --- a session ------------------------------------------------------------------ */

static bool save_over(const nesp_peer_t *peer);
static void save_step(nesp_peer_t *peer);

/* Take what the other nesp32 has sent, as far as there is room for it: the
 * other console's buttons, or while a save is crossing, that. */
static void pump(nesp_peer_t *peer)
{
    if (peer->save_on && !save_over(peer)) {
        save_step(peer);
        if (!save_over(peer)) {
            if (!peer->lost && !up(peer->hal->peer_state(peer->hal->ctx))) {
                peer->lost = true;
                peer->lost_at = peer->now;
            }
            return;
        }
    }
    size_t room = (size_t)(NESP_PEER_HELD - peer->remote_len);
    if (room == 0) {
        return;
    }
    size_t came = peer->hal->peer_recv(peer->hal->ctx, peer->remote + peer->remote_len, room);
    for (size_t index = 0; index < came; index++) {
        uint32_t tick = peer->came_ticks + (uint32_t)index;
        if ((tick & 0xFF) == 0xFF) {
            digest(peer, false, tick, peer->remote[peer->remote_len + index]);
        }
    }
    peer->came_ticks += (uint32_t)came;
    if (came != 0) {
        peer->came_at = peer->now;
    }
    peer->remote_len = (uint8_t)(peer->remote_len + came);
    if (came == 0 && !peer->lost && !up(peer->hal->peer_state(peer->hal->ctx))) {
        peer->lost = true;          /* and everything it brought is here */
        peer->lost_at = peer->now;
    }
}

/* A session's exchange, however it was asked for: this console's buttons
 * for `count` ticks from `first`, and the other's from `wanted` written to
 * out, at most NESP_PEER_PER_FRAME of them. Returns how many. */
static uint8_t exchange(nesp_peer_t *peer, uint8_t first, uint8_t wanted,
                        const uint8_t *buttons, uint8_t count, uint8_t *out)
{
    if (peer->requests == 0) {
        /* The session's first: the network's times are counted from here.
         * Those from before it are of two nesp32s with little to say, a
         * packet every 50 ms, and not of a game's sixty a second. */
        peer->hal->peer_spread(peer->hal->ctx, peer->spread);
    }
    peer->requests++;
    peer->exchanged_at = peer->now;
    peer->over = false;             /* it goes on after all: a later end has its own line */
    /* Its buttons: those of them not seen before go to the other nesp32. */
    uint8_t skip = (uint8_t)(peer->local_next - first);
    size_t sent = 0;
    if (skip < count) {
        sent = peer->hal->peer_send(peer->hal->ctx, buttons + skip, (size_t)(count - skip));
        peer->local_next = (uint8_t)(peer->local_next + sent);
        /* For the log: each change in them, and the tick it came at. The
         * tick that carries a console's digest (its low byte FF) has no
         * buttons. */
        for (size_t index = 0; index < sent; index++) {
            uint8_t tick = (uint8_t)(peer->local_next - sent + index);
            uint8_t pad = buttons[skip + index];
            if (tick == 0xFF) {
                digest(peer, true, peer->sent_ticks + (uint32_t)index, pad);
            }
            if (tick == 0xFF || pad == peer->pad) {
                continue;
            }
            peer->pad = pad;
            peer->pad_changes++;
            if (peer->pads < NESP_PEER_PADS) {
                peer->pad_log[peer->pads][0] = tick;
                peer->pad_log[peer->pads][1] = pad;
                peer->pads++;
            }
        }
        peer->sent_ticks += (uint32_t)sent;
    }
    if (sent == 0) {
        /* With no buttons the console had none new: its game stood still
         * for want of the other's. With some, all of them held already, it
         * did not hear the last reply and is asking again. */
        peer->repeats++;
        if (count != 0) {
            peer->again++;
        }
    }
    /* The other's: the console has everything before the tick it asks for. */
    pump(peer);
    uint8_t taken = (uint8_t)(wanted - peer->remote_base);
    if (taken != 0 && taken <= peer->remote_len) {
        memmove(peer->remote, peer->remote + taken, (size_t)(peer->remote_len - taken));
        peer->remote_len = (uint8_t)(peer->remote_len - taken);
        peer->remote_base = (uint8_t)(peer->remote_base + taken);
    }
    uint8_t ready = peer->remote_len < NESP_PEER_PER_FRAME ? peer->remote_len
                                                           : NESP_PEER_PER_FRAME;
    memcpy(out, peer->remote, ready);
    return ready;
}

static void ticks(nesp_peer_t *peer, const nesp_request_t *request, nesp_reply_t *reply)
{
    if (request->len < 2 || request->len > 2 + NESP_PEER_PER_FRAME
        || reply->max < 3 + NESP_PEER_PER_FRAME) {
        reply->status = NESP_ST_BAD_ARG;
        return;
    }
    uint8_t first = request->data[0];
    uint8_t wanted = request->data[1];
    uint8_t count = (uint8_t)(request->len - 2);
    reply->len = 3;
    if (!in_session(peer)) {
        /* No session: the other console is gone. */
        reply->data[0] = first;
        reply->data[1] = wanted;
        reply->data[2] = 1;
        return;
    }
    uint8_t ready = exchange(peer, first, wanted, request->data + 2, count, reply->data + 3);
    reply->data[0] = peer->local_next;
    reply->data[1] = peer->remote_base;
    reply->data[2] = peer->lost && ready == 0 ? 1 : 0;
    reply->len = (uint8_t)(3 + ready);
}

/* --- the delay ------------------------------------------------------------------- */

/* A press on one console is used some ticks after it was read, which is
 * the time it has to reach the other console. Each console keeps that delay
 * for its own buttons, and may change it as the game goes: nothing has to
 * be agreed, since the other console only ever takes the buttons it is
 * given for each tick.
 *
 * The delay is to cover the time the network takes, and a network's times
 * are not one time: most are short, and now and again one is very long. No
 * delay covers those, and one made longer for their sake would be paid in
 * every press of the game. So the advice is the delay that covers
 * NESP_PEER_COVER in a hundred of the times measured since the console's
 * last report, a couple of seconds' worth, and a press that meets one of
 * the rest waits a frame or two: the game stands still for it.
 *
 * The advice does not follow every report. It is made longer when two
 * reports running call for it, and a tick shorter when NESP_PEER_CALM do.
 * A session's first report is the exception, and sets it outright.
 *
 * A console's report also says how the other console's buttons have been
 * arriving: how many NMIs waited for them, and the fewest ticks of them it
 * held. That is passed to the other nesp32 as a note, and nothing is made
 * of it yet. */

static uint8_t clamp(uint32_t ticks)
{
    return (uint8_t)(ticks < 1 ? 1 : ticks > NESP_PEER_DELAY_MAX ? NESP_PEER_DELAY_MAX : ticks);
}

/* What to begin with, from the network's time as it is known so far: the
 * quickest it has been (conn.c). */
static uint8_t first_delay(const nesp_peer_t *peer)
{
    uint32_t rtt = peer->hal->peer_rtt(peer->hal->ctx);
    return rtt == 0 ? NESP_PEER_DELAY_UNKNOWN : clamp(nesp_arq_ticks(rtt));
}

/* A new report: the network's times since the last one, into the advice.
 * A session's first has every time since its first exchange behind it, and
 * its answer is taken at once: the delay the session began with was a
 * guess from a packet or two, or from none. */
static void advise(nesp_peer_t *peer, bool first)
{
    uint32_t counts[NESP_ARQ_NEEDS];
    uint32_t *since = peer->since;
    uint32_t all = 0;
    peer->hal->peer_spread(peer->hal->ctx, counts);
    for (int index = 0; index < NESP_ARQ_NEEDS; index++) {
        since[index] = counts[index] - peer->spread[index];
        all += since[index];
        peer->spread[index] = counts[index];
    }
    if (all < NESP_PEER_FEW || peer->want == 0) {
        return;
    }
    /* The least delay that covers enough of them. */
    uint32_t covered = 0;
    uint8_t enough = NESP_PEER_DELAY_MAX;
    for (int index = 0; index < NESP_PEER_DELAY_MAX; index++) {
        covered += since[index];
        if (covered * 100 >= all * NESP_PEER_COVER) {
            enough = (uint8_t)(index + 1);
            break;
        }
    }
    if (first) {
        peer->up = peer->down = 0;
        peer->want = enough;
    } else if (enough > peer->want) {
        peer->down = 0;
        if (++peer->up >= NESP_PEER_UP) {
            peer->up = 0;
            peer->want = enough;
        }
    } else if (enough < peer->want) {
        peer->up = 0;
        if (++peer->down >= NESP_PEER_CALM) {
            peer->down = 0;
            peer->want--;
        }
    } else {
        peer->up = peer->down = 0;
    }
}

/* A console's report: its delay in the top three bits, then how many
 * ticks were late, then the margin. Returns the delay it is advised. */
static uint8_t tune(nesp_peer_t *peer, uint8_t report)
{
    uint8_t delay = report >> 5;
    peer->delay = delay;
    if (peer->want == 0) {
        peer->want = delay != 0 ? delay : first_delay(peer);
    }
    /* A report asked again, because its reply was not heard, is the same
     * report: one is passed on a second at the most. */
    if (delay != 0 && (peer->told == 0 || peer->now - peer->told_at >= 1000)) {
        uint8_t note[NESP_ARQ_NOTE];
        /* A session's first report is of its start, when one console
         * waits for the other to begin: nothing is made of it. */
        bool first = peer->told == 0;
        peer->told = (uint8_t)(peer->told == 0xFF ? 1 : peer->told + 1);
        peer->told_at = peer->now;
        note[0] = peer->told;
        note[1] = first ? 0 : (report >> 2) & 7;
        note[2] = first ? 1 : report & 3;
        note[3] = delay;
        peer->hal->peer_note(peer->hal->ctx, note);
        advise(peer, first);
    }
    return peer->want;
}

/* TICKS as a short frame. The two ticks are named by their low four bits,
 * in one byte, and then come the buttons: one tick's, or two with a count
 * of 2. A count of NESP_PEER_TUNE is one tick's and then the console's
 * report (the delay, above).
 *
 * The reply is one tick of the other console's buttons, if its count is 1,
 * and to a report the delay advised besides; NESP_SHORT_NONE is TICKS'
 * `LOST`. It names no ticks: that it comes at all says the nesp32 holds
 * the buttons it was sent, and its CRC says which request it answers. So
 * there is none when not all of them could be taken, and the console asks
 * again. */
static int quick(void *ctx, uint8_t count, const uint8_t *in, uint8_t *reply_count, uint8_t *out)
{
    nesp_peer_t *peer = ctx;
    uint8_t held[NESP_PEER_PER_FRAME];
    bool tuning = count == NESP_PEER_TUNE;
    uint8_t sent = tuning ? 1 : count;
    out[0] = 0;
    heard(peer);
    if (!in_session(peer)) {
        *reply_count = NESP_SHORT_NONE;
        return 1;
    }
    /* The console is never more than a few ticks from what is held here. */
    uint8_t first = (uint8_t)(peer->local_next - ((peer->local_next - (in[0] >> 4)) & 0x0F));
    uint8_t wanted = (uint8_t)(peer->remote_base + (((in[0] & 0x0F) - peer->remote_base) & 0x0F));
    uint8_t ready = exchange(peer, first, wanted, in + 1, sent, held);
    /* Not all of its buttons taken: no reply, unless that is because the
     * other console is gone, which the reply is there to say. */
    if ((uint8_t)(peer->local_next - first) < sent
        && up(peer->hal->peer_state(peer->hal->ctx))) {
        return -1;
    }
    if (ready != 0) {
        out[0] = held[0];
    }
    if (tuning) {
        *reply_count = peer->lost && ready == 0 ? NESP_SHORT_NONE : (ready != 0 ? 1 : 0);
        out[1] = tune(peer, in[2]);
        return 2;
    }
    if (peer->wide) {
        /* Two ticks' room (WIDE): as many as are here, up to two. */
        out[1] = ready > 1 ? held[1] : 0;
        *reply_count = peer->lost && ready == 0 ? NESP_SHORT_NONE : ready;
        return 2;
    }
    *reply_count = peer->lost && ready == 0 ? NESP_SHORT_NONE : (ready != 0 ? 1 : 0);
    return 1;
}

/* --- meeting at the rendezvous ------------------------------------------------ */

/* The fetch's task: the answer, one line of it, for the link's to take. */
static bool body(void *ctx, uint32_t id, const uint8_t *data, size_t len)
{
    nesp_peer_t *peer = ctx;
    lock(peer);
    bool wanted = peer->generation == id;
    for (size_t index = 0; wanted && index < len; index++) {
        if (data[index] == '\n' || peer->answer_len >= NESP_PEER_ANSWER - 1) {
            break;
        }
        peer->answer[peer->answer_len++] = (char)data[index];
    }
    unlock(peer);
    return wanted;
}

static void done(void *ctx, uint32_t id, bool ok, const char *why)
{
    nesp_peer_t *peer = ctx;
    (void)why;
    lock(peer);
    if (peer->generation == id) {
        peer->landed = ok ? LANDED_WELL : LANDED_BADLY;
    }
    unlock(peer);
}

/* Ask the rendezvous: the path and query after its address. */
static bool ask(nesp_peer_t *peer, const char *path)
{
    char url[URL_MAX];
    snprintf(url, sizeof(url), "%s%s", peer->rendezvous, path);
    unask(peer);
    lock(peer);
    uint32_t id = peer->generation;
    peer->answer_len = 0;
    unlock(peer);
    peer->asking = peer->hal->fetch(peer->hal->ctx, url, AGENT, id, &peer->sink);
    return peer->asking;
}

/* The answer, once there is one: LANDED_WELL with its line in `line`, or
 * LANDED_BADLY; 0 while it has not come. */
static uint8_t answered(nesp_peer_t *peer, char *line)
{
    lock(peer);
    uint8_t landed = peer->landed;
    memcpy(line, peer->answer, peer->answer_len);
    line[peer->answer_len] = '\0';
    peer->landed = 0;
    unlock(peer);
    if (landed != 0) {
        peer->asking = false;
    }
    return landed;
}

/* This one's addresses, as the rendezvous takes them: a.b.c.d:port, with
 * commas between. */
static void candidates_text(const nesp_peer_t *peer, char *out, size_t size)
{
    nesp_peer_candidate_t mine[NESP_PEER_CANDIDATES];
    uint8_t count = peer->hal->peer_candidates(peer->hal->ctx, mine);
    size_t length = 0;
    out[0] = '\0';
    for (uint8_t index = 0; index < count && length < size; index++) {
        const uint8_t *at = mine[index].address;
        length += (size_t)snprintf(out + length, size - length, "%s%u.%u.%u.%u:%u",
                                   index == 0 ? "" : ",", at[0], at[1], at[2], at[3],
                                   (unsigned)mine[index].port);
    }
}

/* The other's addresses, from the answer's text, less any that is one of
 * this nesp32's own: a host behind the same carrier's router may have the
 * same private address in another house, and this one would be calling
 * itself. Returns how many. */
static uint8_t candidates_of(const nesp_peer_t *peer, const char *text,
                             nesp_peer_candidate_t *out)
{
    nesp_peer_candidate_t own[NESP_PEER_CANDIDATES];
    uint8_t owned = peer->hal->peer_candidates(peer->hal->ctx, own);
    uint8_t count = 0;
    while (*text != '\0' && count < NESP_PEER_CANDIDATES) {
        unsigned long parts[5];
        int part = 0;
        for (; part < 5; part++) {
            char *end;
            parts[part] = strtoul(text, &end, 10);
            if (end == text || parts[part] > (part == 4 ? 65535ul : 255ul)) {
                return count;
            }
            text = end;
            char after = part < 3 ? '.' : part == 3 ? ':' : ',';
            if (*text == after) {
                text++;
            } else if (part != 4 || *text != '\0') {
                return count;
            }
        }
        nesp_peer_candidate_t *candidate = &out[count];
        for (int index = 0; index < 4; index++) {
            candidate->address[index] = (uint8_t)parts[index];
        }
        candidate->port = (uint16_t)parts[4];
        bool mine = false;
        for (uint8_t index = 0; index < owned; index++) {
            mine = mine || (memcmp(candidate->address, own[index].address, 4) == 0
                            && candidate->port == own[index].port);
        }
        count = (uint8_t)(count + !mine);
    }
    return count;
}

static bool is_code(const char *code)
{
    for (int index = 0; index < NESP_PEER_CODE; index++) {
        if (code[index] == '\0' || strchr(alphabet, code[index]) == NULL) {
            return false;
        }
    }
    return true;
}

static void meet_failed(nesp_peer_t *peer, uint8_t reason)
{
    peer->hal->peer_close(peer->hal->ctx);
    unask(peer);
    peer->meet = MEET_NONE;
    peer->lobby = NESP_LOBBY_FAILED;
    peer->reason = reason;
    peer->show = true;
}

/* Open the socket the game will be played on, and find its addresses. */
static void meet(nesp_peer_t *peer, bool hosting, const char *code)
{
    drop(peer);
    peer->hosting_room = hosting;
    memcpy(peer->code, code != NULL ? code : "    ", NESP_PEER_CODE);
    if (peer->hal->peer_meet == NULL || !peer->hal->peer_meet(peer->hal->ctx, NESP_PEER_PORT)) {
        peer->lobby = NESP_LOBBY_FAILED;
        peer->reason = NESP_MEET_UNREACHABLE;
        return;
    }
    peer->lobby = NESP_LOBBY_MEETING;
    peer->meet = MEET_GATHERING;
}

/* Hand the other's addresses to the connection: from here it is made as
 * any connection is. */
static void punch(nesp_peer_t *peer, const char *text)
{
    nesp_peer_candidate_t other[NESP_PEER_CANDIDATES];
    uint8_t count = candidates_of(peer, text, other);
    if (count == 0 || !peer->hal->peer_punch(peer->hal->ctx, peer->hosting_room, peer->session,
                                             other, count)) {
        meet_failed(peer, NESP_MEET_UNREACHABLE);
        return;
    }
    peer->meet = MEET_PUNCHING;
    peer->lobby = peer->hosting_room ? NESP_LOBBY_HOSTING : NESP_LOBBY_CONNECTING;
    peer->show = true;
}

/* A session as the rendezvous writes it, eight hex digits; 0 if not. */
static uint32_t session_of(const char *text)
{
    char *end;
    unsigned long session = strtoul(text, &end, 16);
    return end == text + 8 ? (uint32_t)session : 0;
}

/* The meeting, a tick at a time, until the connection is the thing. */
static void meeting(nesp_peer_t *peer, uint8_t conn, uint32_t now)
{
    char path[URL_MAX];
    char line[NESP_PEER_ANSWER];
    char mine[CANDIDATES_TEXT];
    switch (peer->meet) {
    case MEET_GATHERING:
        if (conn == NESP_CONN_MET) {
            candidates_text(peer, mine, sizeof(mine));
            if (peer->hosting_room) {
                snprintf(path, sizeof(path), "/v1/host?app=%.4s&ver=%u&c=%s", peer->sys->app,
                         (unsigned)peer->sys->app_version, mine);
            } else {
                snprintf(path, sizeof(path), "/v1/join/%.4s?app=%.4s&ver=%u&c=%s", peer->code,
                         peer->sys->app, (unsigned)peer->sys->app_version, mine);
            }
            if (!ask(peer, path)) {
                meet_failed(peer, NESP_MEET_NO_SERVER);
                return;
            }
            peer->meet = peer->hosting_room ? MEET_OPENING : MEET_JOINING;
        } else if (conn != NESP_CONN_MEETING) {
            meet_failed(peer, NESP_MEET_UNREACHABLE);       /* the socket went */
        }
        break;
    case MEET_OPENING: {
        uint8_t landed = answered(peer, line);
        if (landed == 0) {
            break;
        }
        /* ROOM CODE SESSION */
        if (landed != LANDED_WELL || strncmp(line, "ROOM ", 5) != 0
            || strlen(line) != 5 + NESP_PEER_CODE + 1 + 8 || line[5 + NESP_PEER_CODE] != ' '
            || !is_code(line + 5) || (peer->session = session_of(line + 10)) == 0) {
            meet_failed(peer, NESP_MEET_NO_SERVER);
            break;
        }
        memcpy(peer->code, line + 5, NESP_PEER_CODE);
        peer->lobby = NESP_LOBBY_HOSTING;
        peer->meet = MEET_WAITING;
        peer->asked_at = now;
        peer->fails = 0;
        peer->show = true;
        break;
    }
    case MEET_WAITING: {
        uint8_t landed = answered(peer, line);
        if (landed == LANDED_WELL && strcmp(line, "WAIT") == 0) {
            peer->fails = 0;
        } else if (landed == LANDED_WELL && strncmp(line, "GUEST ", 6) == 0) {
            punch(peer, line + 6);
            break;
        } else if (landed == LANDED_WELL && strcmp(line, "GONE") == 0) {
            meet_failed(peer, NESP_MEET_GONE);
            break;
        } else if (landed != 0 && ++peer->fails >= NESP_PEER_POLL_FAILS) {
            meet_failed(peer, NESP_MEET_NO_SERVER);
            break;
        }
        /* Every little while, and with its addresses as they are now: the
         * router's way in may have moved. */
        if (!peer->asking && now - peer->asked_at >= NESP_PEER_POLL_MS) {
            peer->asked_at = now;
            candidates_text(peer, mine, sizeof(mine));
            snprintf(path, sizeof(path), "/v1/room/%.4s?s=%08lX&c=%s", peer->code,
                     (unsigned long)peer->session, mine);
            if (!ask(peer, path) && ++peer->fails >= NESP_PEER_POLL_FAILS) {
                meet_failed(peer, NESP_MEET_NO_SERVER);
            }
        }
        break;
    }
    case MEET_JOINING: {
        uint8_t landed = answered(peer, line);
        if (landed == 0) {
            break;
        }
        /* HOST SESSION CANDIDATES, or why not */
        if (landed == LANDED_WELL && strncmp(line, "HOST ", 5) == 0 && strlen(line) > 14
            && line[13] == ' ' && (peer->session = session_of(line + 5)) != 0) {
            punch(peer, line + 14);
        } else if (landed == LANDED_WELL && strcmp(line, "NOROOM") == 0) {
            meet_failed(peer, NESP_MEET_NO_ROOM);
        } else if (landed == LANDED_WELL && strcmp(line, "MISMATCH") == 0) {
            meet_failed(peer, NESP_MEET_MISMATCH);
        } else if (landed == LANDED_WELL && strcmp(line, "FULL") == 0) {
            meet_failed(peer, NESP_MEET_FULL);
        } else {
            meet_failed(peer, NESP_MEET_NO_SERVER);
        }
        break;
    }
    default:
        break;
    }
}

/* --- the lobby ------------------------------------------------------------------ */

static void lobby(nesp_peer_t *peer, const nesp_request_t *request, nesp_reply_t *reply)
{
    uint8_t address[4];
    bool on = online(peer, address);
    bool coded = request->op == NESP_PEER_JOIN || request->op == NESP_PEER_JOIN_ROOM;
    if (request->len != (coded ? 4 : 0)
        || (request->op == NESP_PEER_JOIN_ROOM && !is_code((const char *)request->data))) {
        reply->status = NESP_ST_BAD_ARG;
        return;
    }
    if (!on && peer->lobby != NESP_LOBBY_IDLE) {
        drop(peer);                 /* the network went, and the connection with it */
    }
    switch (request->op) {
    case NESP_PEER_HOST: {
        /* Waiting already, or a session from it; not in a room, which is
         * another way of waiting. */
        bool hosting = peer->meet == MEET_NONE
                       && (peer->lobby == NESP_LOBBY_HOSTING
                           || (peer->lobby == NESP_LOBBY_HOST && !peer->lost));
        if (on && !hosting) {
            drop(peer);
            peer->lobby = peer->hal->peer_listen(peer->hal->ctx, NESP_PEER_PORT)
                              ? NESP_LOBBY_HOSTING : NESP_LOBBY_FAILED;
        }
        break;
    }
    case NESP_PEER_JOIN: {
        bool joining = peer->meet == MEET_NONE
                       && (peer->lobby == NESP_LOBBY_CONNECTING
                           || (peer->lobby == NESP_LOBBY_GUEST && !peer->lost));
        if (on && !(joining && memcmp(peer->target, request->data, 4) == 0)) {
            drop(peer);
            memcpy(peer->target, request->data, 4);
            peer->lobby = peer->hal->peer_call(peer->hal->ctx, peer->target, NESP_PEER_PORT)
                              ? NESP_LOBBY_CONNECTING : NESP_LOBBY_FAILED;
        }
        break;
    }
    case NESP_PEER_HOST_ROOM: {
        bool hosting = peer->meet != MEET_NONE && peer->hosting_room
                       && (peer->lobby == NESP_LOBBY_MEETING || peer->lobby == NESP_LOBBY_HOSTING
                           || (peer->lobby == NESP_LOBBY_HOST && !peer->lost));
        if (on && !hosting) {
            meet(peer, true, NULL);
        }
        break;
    }
    case NESP_PEER_JOIN_ROOM: {
        bool joining = peer->meet != MEET_NONE && !peer->hosting_room
                       && memcmp(peer->code, request->data, NESP_PEER_CODE) == 0
                       && (peer->lobby == NESP_LOBBY_MEETING
                           || peer->lobby == NESP_LOBBY_CONNECTING
                           || (peer->lobby == NESP_LOBBY_GUEST && !peer->lost));
        if (on && !joining) {
            meet(peer, false, (const char *)request->data);
        }
        break;
    }
    case NESP_PEER_LEAVE:
        drop(peer);
        break;
    case NESP_PEER_LAST:
        if (!peer->hal->peer_last(peer->hal->ctx, address)) {
            memset(address, 0, sizeof(address));
        }
        break;
    default:                        /* NESP_PEER_STATUS, NESP_PEER_ROOM */
        break;
    }
    uint8_t state = peer->lobby;
    if (!on) {
        state = NESP_LOBBY_NO_WIFI;
    } else if (in_session(peer) && peer->lost) {
        state = NESP_LOBBY_FAILED;
    }
    reply->data[0] = state;
    memcpy(reply->data + 1, address, 4);
    /* And for a console about to start a session, the delay to begin with. */
    reply->data[5] = in_session(peer) && !peer->lost ? first_delay(peer) : 0;
    reply->len = 6;
    /* And a room's: its code, once there is one, and why a meeting failed. */
    if (request->op == NESP_PEER_HOST_ROOM || request->op == NESP_PEER_JOIN_ROOM
        || request->op == NESP_PEER_ROOM) {
        bool coded_room = peer->meet != MEET_NONE && (!peer->hosting_room
                                                      || peer->meet >= MEET_WAITING);
        memcpy(reply->data + 6, coded_room ? peer->code : "    ", NESP_PEER_CODE);
        reply->data[10] = state == NESP_LOBBY_FAILED ? peer->reason : NESP_MEET_NONE;
        reply->len = ROOM_REPLY;
    }
}

/* RATE: the session's line at `period` cycles a bit, both ways, from once
 * this answer has gone. The answer is the rate it will be at: the one
 * asked for, or 0 for the link's own, with no session to have one. */
static void rate(nesp_peer_t *peer, const nesp_request_t *request, nesp_reply_t *reply)
{
    if (request->len != 1 || request->data[0] < NESP_PEER_RATE_MIN
        || request->data[0] > NESP_PERIOD) {
        reply->status = NESP_ST_BAD_ARG;
        return;
    }
    uint8_t period = request->data[0];
    if (!in_session(peer) || peer->lost || period == NESP_PERIOD) {
        rate_off(peer, "the link's, asked for with no session");
        period = 0;
    } else {
        peer->rate_wanted = period;
    }
    reply->data[0] = period;
    reply->len = 1;
}

/* WIDE: from now on in this session, a short TICKS reply (but a report's)
 * has two bytes of data, and as many ticks of the other's as are here, up
 * to two: its count says how many. For a console that leaves an exchange
 * out when its frame runs late, and catches up after. */
static void wide(nesp_peer_t *peer, const nesp_request_t *request, nesp_reply_t *reply)
{
    if (request->len != 0) {
        reply->status = NESP_ST_BAD_ARG;
        return;
    }
    peer->wide = in_session(peer);
    reply->data[0] = peer->wide ? 1 : 0;
    reply->len = 1;
}

/* --- a game's save ------------------------------------------------------------- */

static bool hosting(const nesp_peer_t *peer)
{
    return peer->lobby == NESP_LOBBY_HOST;
}

static bool save_same(const nesp_peer_t *peer)
{
    return memcmp(peer->save_head, peer->their_head, sizeof(peer->save_head)) == 0;
}

/* Whether the save has crossed, or did not need to: the ticks follow. */
static bool save_over(const nesp_peer_t *peer)
{
    if (peer->save_head_sent < sizeof(peer->save_head)
        || peer->their_head_len < sizeof(peer->their_head)) {
        return false;
    }
    if (save_same(peer)) {
        return true;
    }
    if (hosting(peer)) {
        return peer->save_put == peer->save_len && peer->save_done_heard;
    }
    return peer->save_come == peer->save_len && peer->save_done_sent;
}

/* Bytes from the other nesp32: those the session's pump took before this
 * console asked SAVE, and then the connection's. */
static size_t save_recv(nesp_peer_t *peer, uint8_t *out, size_t max)
{
    if (peer->remote_len != 0) {
        size_t count = peer->remote_len < max ? peer->remote_len : max;
        memcpy(out, peer->remote, count);
        memmove(peer->remote, peer->remote + count, peer->remote_len - count);
        peer->remote_len = (uint8_t)(peer->remote_len - count);
        peer->came_ticks -= (uint32_t)count;    /* the pump counted them as ticks */
        return count;
    }
    return peer->hal->peer_recv(peer->hal->ctx, out, max);
}

/* As far as the save can go now: this console's sum and length out, and
 * what the other has sent in. */
static void save_step(nesp_peer_t *peer)
{
    if (peer->save_head_sent < sizeof(peer->save_head)) {
        peer->save_head_sent = (uint8_t)(peer->save_head_sent + peer->hal->peer_send(
            peer->hal->ctx, peer->save_head + peer->save_head_sent,
            sizeof(peer->save_head) - peer->save_head_sent));
    }
    if (peer->their_head_len < sizeof(peer->their_head)) {
        peer->their_head_len = (uint8_t)(peer->their_head_len + save_recv(
            peer, peer->their_head + peer->their_head_len,
            sizeof(peer->their_head) - peer->their_head_len));
        if (peer->their_head_len < sizeof(peer->their_head)) {
            return;
        }
    }
    if (save_same(peer)) {
        return;
    }
    if (hosting(peer)) {
        uint8_t done;
        if (!peer->save_done_heard && save_recv(peer, &done, 1) == 1) {
            peer->save_done_heard = true;
        }
    } else if (peer->save_come < peer->save_len) {
        peer->save_come = (uint16_t)(peer->save_come + save_recv(
            peer, peer->save_data + peer->save_come, (size_t)(peer->save_len - peer->save_come)));
    }
}

static uint8_t save_state(nesp_peer_t *peer)
{
    if (!in_session(peer) || !peer->save_on) {
        return NESP_SAVE_GONE;
    }
    if (!peer->lost) {
        save_step(peer);
        if (!up(peer->hal->peer_state(peer->hal->ctx))) {
            peer->lost = true;
            peer->lost_at = peer->now;
        }
    }
    if (peer->their_head_len < sizeof(peer->their_head)) {
        return peer->lost ? NESP_SAVE_GONE : NESP_SAVE_WAITING;
    }
    if (save_same(peer)) {
        return NESP_SAVE_SAME;
    }
    if (hosting(peer) ? peer->save_done_heard : peer->save_done_sent) {
        return NESP_SAVE_DONE;
    }
    return peer->lost ? NESP_SAVE_GONE : NESP_SAVE_DIFFERENT;
}

/* SAVE: this console's save, its sum and length; and how the two stand.
 * The first in a session begins the save's crossing, which only a console
 * that has sent no buttons yet may begin. */
static void save(nesp_peer_t *peer, const nesp_request_t *request, nesp_reply_t *reply)
{
    if (request->len != 4) {
        reply->status = NESP_ST_BAD_ARG;
        return;
    }
    uint16_t length = (uint16_t)(request->data[2] | request->data[3] << 8);
    if (length == 0 || length > NESP_PEER_SAVE_MAX) {
        reply->status = NESP_ST_BAD_ARG;
        return;
    }
    if (in_session(peer) && !peer->save_on && peer->local_next == 0 && peer->remote_base == 0) {
        peer->save_on = true;
        memcpy(peer->save_head, request->data, sizeof(peer->save_head));
        peer->save_len = length;
    }
    reply->data[0] = save_state(peer);
    reply->len = 1;
}

/* SAVE_PUT: the host's save, from an offset, to go to the other. The reply
 * is how far it has gone: bytes before that are passed over, and bytes
 * that do not follow on from it are not taken. */
static void save_put(nesp_peer_t *peer, const nesp_request_t *request, nesp_reply_t *reply)
{
    if (request->len < 2) {
        reply->status = NESP_ST_BAD_ARG;
        return;
    }
    uint16_t offset = (uint16_t)(request->data[0] | request->data[1] << 8);
    size_t count = (size_t)(request->len - 2);
    if (hosting(peer) && save_state(peer) == NESP_SAVE_DIFFERENT && offset <= peer->save_put
        && offset + count > peer->save_put) {
        size_t skip = (size_t)(peer->save_put - offset);
        size_t most = (size_t)(peer->save_len - peer->save_put);
        size_t want = count - skip < most ? count - skip : most;
        peer->save_put = (uint16_t)(peer->save_put + peer->hal->peer_send(
            peer->hal->ctx, request->data + 2 + skip, want));
    }
    reply->data[0] = (uint8_t)peer->save_put;
    reply->data[1] = (uint8_t)(peer->save_put >> 8);
    reply->len = 2;
}

/* SAVE_GET: the host's save from an offset, as much of it as has come and
 * the reply has room for. */
static void save_get(nesp_peer_t *peer, const nesp_request_t *request, nesp_reply_t *reply)
{
    if (request->len != 2) {
        reply->status = NESP_ST_BAD_ARG;
        return;
    }
    uint16_t offset = (uint16_t)(request->data[0] | request->data[1] << 8);
    reply->len = 0;
    if (hosting(peer) || save_state(peer) != NESP_SAVE_DIFFERENT || offset >= peer->save_come) {
        return;
    }
    size_t count = (size_t)(peer->save_come - offset);
    if (count > reply->max) {
        count = reply->max;
    }
    memcpy(reply->data, peer->save_data + offset, count);
    reply->len = (uint8_t)count;
}

/* SAVE_DONE: the other console has the host's save. */
static void save_done(nesp_peer_t *peer, const nesp_request_t *request, nesp_reply_t *reply)
{
    if (request->len != 0) {
        reply->status = NESP_ST_BAD_ARG;
        return;
    }
    if (!hosting(peer) && save_state(peer) == NESP_SAVE_DIFFERENT
        && peer->save_come == peer->save_len) {
        uint8_t done = 1;
        peer->save_done_sent = peer->hal->peer_send(peer->hal->ctx, &done, 1) == 1;
    }
    reply->data[0] = save_state(peer);
    reply->len = 1;
}

static void handle(void *ctx, const nesp_request_t *request, nesp_reply_t *reply)
{
    nesp_peer_t *peer = ctx;
    reply->once = true;             /* the same request again is a new question */
    heard(peer);
    switch (request->op) {
    case NESP_PEER_STATUS:
    case NESP_PEER_HOST:
    case NESP_PEER_JOIN:
    case NESP_PEER_LEAVE:
    case NESP_PEER_LAST:
    case NESP_PEER_HOST_ROOM:
    case NESP_PEER_JOIN_ROOM:
    case NESP_PEER_ROOM:
        lobby(peer, request, reply);
        break;
    case NESP_PEER_TICKS:
        ticks(peer, request, reply);
        break;
    case NESP_PEER_RATE:
        rate(peer, request, reply);
        break;
    case NESP_PEER_DUMP:
        dump(peer, request, reply);
        break;
    case NESP_PEER_SAVE:
        save(peer, request, reply);
        break;
    case NESP_PEER_SAVE_PUT:
        save_put(peer, request, reply);
        break;
    case NESP_PEER_SAVE_GET:
        save_get(peer, request, reply);
        break;
    case NESP_PEER_SAVE_DONE:
        save_done(peer, request, reply);
        break;
    case NESP_PEER_WIDE:
        wide(peer, request, reply);
        break;
    default:
        reply->status = NESP_ST_NO_OP;
        break;
    }
}

/* --- the clock, and the nesp32's screen ----------------------------------------- */

static void show(nesp_peer_t *peer, uint32_t now)
{
    if (!peer->show && now - peer->shown_at < SHOW_MS) {
        return;
    }
    peer->show = false;
    peer->shown_at = now;
    if (peer->hal->show == NULL) {
        return;
    }
    char text[2][48] = {"", ""};
    uint8_t address[4];
    static const char *const why[] = {
        [NESP_MEET_NONE] = "No game was joined",
        [NESP_MEET_NO_SERVER] = "No rendezvous",
        [NESP_MEET_NO_ROOM] = "No such room",
        [NESP_MEET_MISMATCH] = "Another game's room",
        [NESP_MEET_FULL] = "The room is full",
        [NESP_MEET_UNREACHABLE] = "Could not reach player",
        [NESP_MEET_GONE] = "The room was closed",
    };
    /* A meeting's lines until it is a session. */
    bool meeting_shown = peer->meet != MEET_NONE
                         && (peer->lobby == NESP_LOBBY_MEETING || peer->lobby == NESP_LOBBY_HOSTING
                             || peer->lobby == NESP_LOBBY_CONNECTING);
    switch (meeting_shown ? NESP_LOBBY_MEETING : peer->lobby) {
    case NESP_LOBBY_MEETING:
        if (peer->hosting_room && peer->meet < MEET_WAITING) {
            snprintf(text[0], sizeof(text[0]), "Opening a room");
        } else {
            snprintf(text[0], sizeof(text[0]), "Room %.4s", peer->code);
        }
        snprintf(text[1], sizeof(text[1]), "%s",
                 peer->hosting_room ? "Waiting for player 2" : "Joining the game");
        break;
    case NESP_LOBBY_HOSTING:
        /* Player 2 has this to enter: where the screen has the address
         * when there is no game. */
        online(peer, address);
        snprintf(text[0], sizeof(text[0]), "%u.%u.%u.%u", address[0], address[1],
                 address[2], address[3]);
        snprintf(text[1], sizeof(text[1]), "Waiting for player 2");
        break;
    case NESP_LOBBY_CONNECTING:
        snprintf(text[0], sizeof(text[0]), "%u.%u.%u.%u", peer->target[0], peer->target[1],
                 peer->target[2], peer->target[3]);
        snprintf(text[1], sizeof(text[1]), "Joining the game");
        break;
    case NESP_LOBBY_HOST:
    case NESP_LOBBY_GUEST:
        snprintf(text[0], sizeof(text[0]), "Player %d%s",
                 peer->lobby == NESP_LOBBY_HOST ? 1 : 2,
                 peer->lost ? ": peer disconnected" : "");
        /* Of the session's exchanges, those that brought nothing new: in
         * tenths of a percent. */
        uint32_t tenths = peer->requests == 0 ? 0
            : (uint32_t)(((uint64_t)peer->repeats * 1000u + peer->requests / 2u) / peer->requests);
        snprintf(text[1], sizeof(text[1]), "late frames: %lu.%lu%%",
                 (unsigned long)(tenths / 10u), (unsigned long)(tenths % 10u));
        break;
    case NESP_LOBBY_FAILED:
        snprintf(text[0], sizeof(text[0]), "%s",
                 peer->reason < sizeof(why) / sizeof(why[0]) ? why[peer->reason] : why[0]);
        break;
    default:
        break;
    }
    peer->hal->show(peer->hal->ctx, 0, text[0]);
    peer->hal->show(peer->hal->ctx, 1, text[1]);
}

/* For the log, every couple of seconds of a session: the delay and the
 * advice, the requests with those that waited for the other console's
 * buttons (late) and those that sent buttons already held, a reply not
 * having been heard (again), and the network's times behind the last
 * advice, by the delay each would take. */
static void watch(nesp_peer_t *peer, uint32_t now)
{
    char text[RADIO_TEXT];
    if (peer->hal->watch == NULL || !in_session(peer) || peer->over
        || now - peer->watched_at < WATCH_MS) {
        return;
    }
    peer->watched_at = now;
    snprintf(text, sizeof(text),
             "player %d, line %u, delay %u, advised %u (%u for longer, %u for shorter); %lu frames, "
             "%lu late, %lu again; network needs 1:%lu 2:%lu 3:%lu 4:%lu 5:%lu more:%lu",
             peer->lobby == NESP_LOBBY_HOST ? 1 : 2,
             (unsigned)(peer->rate != 0 ? peer->rate : NESP_PERIOD), (unsigned)peer->delay,
             (unsigned)peer->want,
             (unsigned)peer->up, (unsigned)peer->down, (unsigned long)peer->requests,
             (unsigned long)(peer->repeats - peer->again), (unsigned long)peer->again,
             (unsigned long)peer->since[0], (unsigned long)peer->since[1],
             (unsigned long)peer->since[2], (unsigned long)peer->since[3],
             (unsigned long)peer->since[4], (unsigned long)peer->since[5]);
    /* And this console's buttons at each change since the last line, as
     * tick:buttons, of however many changes the session has had. */
    size_t length = strlen(text);
    length += (size_t)snprintf(text + length, sizeof(text) - length, "; pad %lu",
                               (unsigned long)peer->pad_changes);
    for (uint8_t index = 0; index < peer->pads && length < sizeof(text) - 8; index++) {
        length += (size_t)snprintf(text + length, sizeof(text) - length, " %02x:%02x",
                                   peer->pad_log[index][0], peer->pad_log[index][1]);
    }
    peer->pads = 0;
    peer->hal->watch(peer->hal->ctx, text);
}

/* The line's rate: the session's, once the answer that agreed to it has
 * gone; the link's again once nothing has been heard at it for a while. */
static bool line(nesp_peer_t *peer, uint32_t now)
{
    if (peer->rate_wanted != 0) {
        if (!peer->hal->line_idle(peer->hal->ctx)) {
            return true;            /* the answer is still going: soon */
        }
        peer->rate = peer->rate_wanted;
        peer->rate_wanted = 0;
        peer->rate_heard_at = now;
        peer->hal->line_rate(peer->hal->ctx, peer->rate);
        rate_said(peer, "the session's, as its console asked");
        return false;
    }
    if (peer->rate != 0 && now - peer->rate_heard_at >= NESP_PEER_RATE_QUIET_MS) {
        rate_off(peer, "the link's again, nothing heard at the session's");
    }
    return false;
}

static bool tick(void *ctx, uint32_t now)
{
    nesp_peer_t *peer = ctx;
    peer->now = now;
    bool soon = line(peer, now);
    watch(peer, now);
    dump_said(peer, now);
    uint8_t conn = peer->hal->peer_state(peer->hal->ctx);
    if (peer->meet != MEET_NONE && peer->meet != MEET_PUNCHING
        && peer->lobby != NESP_LOBBY_FAILED) {
        meeting(peer, conn, now);
        show(peer, now);
        return false;
    }
    switch (peer->lobby) {
    case NESP_LOBBY_HOSTING:
    case NESP_LOBBY_CONNECTING:
        if (!peer->greeting && up(conn)) {
            peer->greeting = true;
            peer->greeting_at = now;
            peer->greeted = 0;
            peer->heard_len = 0;
        }
        if (peer->greeting) {
            greet(peer, conn, now);
        } else if (conn != NESP_CONN_LISTENING && conn != NESP_CONN_CALLING) {
            /* Nobody answered the call, or the wait for one broke. */
            peer->hal->peer_close(peer->hal->ctx);
            peer->lobby = NESP_LOBBY_FAILED;
            if (peer->meet != MEET_NONE) {
                peer->reason = NESP_MEET_UNREACHABLE;
            }
            peer->show = true;
        }
        break;
    case NESP_LOBBY_HOST:
    case NESP_LOBBY_GUEST:
        if (!peer->lost) {
            pump(peer);
            if (peer->lost) {
                peer->show = true;
            }
        }
        if (now - peer->exchanged_at >= STOPPED_MS) {
            farewell(peer, "the console stopped");
        }
        break;
    default:
        break;
    }
    show(peer, now);
    return peer->greeting || soon;  /* the greetings are a few bytes and soon over */
}

static void reset(nesp_peer_t *peer)
{
    if (peer->hal != NULL) {
        rate_off(peer, "the link's again, at the session's end");
    }
    const nesp_hal_t *hal = peer->hal;
    const nesp_sys_t *sys = peer->sys;
    const char *rendezvous = peer->rendezvous;
    uint32_t generation = peer->generation;
    if (peer->asking) {
        hal->fetch_stop(hal->ctx);
    }
    hal->lock(hal->ctx);
    memset(peer, 0, offsetof(nesp_peer_t, dump_lines));    /* the dump goes on being said */
    peer->generation = generation + 1;  /* a fetch that was out is no longer wanted */
    hal->unlock(hal->ctx);
    peer->hal = hal;
    peer->sys = sys;
    peer->rendezvous = rendezvous;
    peer->sink.ctx = peer;
    peer->sink.body = body;
    peer->sink.done = done;
    peer->lobby = NESP_LOBBY_IDLE;
}

static void activate(void *ctx)
{
    nesp_peer_t *peer = ctx;
    reset(peer);
    peer->show = true;
}

/* Another ROM is on the console, or this one was reset: it is in no game. */
static void deactivate(void *ctx)
{
    nesp_peer_t *peer = ctx;
    farewell(peer, "a hello");
    peer->hal->peer_close(peer->hal->ctx);
    reset(peer);
    if (peer->hal->show != NULL) {
        peer->hal->show(peer->hal->ctx, 0, "");
        peer->hal->show(peer->hal->ctx, 1, "");
    }
}

void nesp_peer_service(nesp_service_t *service, nesp_peer_t *peer, const nesp_sys_t *sys,
                       const nesp_hal_t *hal)
{
    memset(peer, 0, sizeof(*peer));
    peer->hal = hal;
    peer->sys = sys;
    peer->rendezvous = RENDEZVOUS;
    reset(peer);
    memset(service, 0, sizeof(*service));
    service->id = NESP_SVC_PEER;
    service->name = "PEER";
    service->activate = activate;
    service->deactivate = deactivate;
    service->handle = handle;
    service->tick = tick;
    service->quick = quick;
    service->ctx = peer;
}
