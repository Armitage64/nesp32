/* Telnet (RFC 854), as NESterm speaks it to a BBS: the commands taken out
 * of what comes, and the options answered.
 *
 * NESterm asks for binary both ways (PETSCII uses all 256 codes), offers
 * its window's size (NAWS) and its terminal's type (TTYPE), and takes the
 * server's ECHO and SUPPRESS-GO-AHEAD. Every other option is refused.
 * An option is answered only when it changes, and a request of NESterm's
 * own is not answered back (RFC 1143's rule, simplified to the few options
 * NESterm has), so that the two ends never loop.
 */
#include <string.h>

#include "nesp_services.h"

#define IAC 255
#define DONT 254
#define DO 253
#define WONT 252
#define WILL 251
#define SB 250
#define SE 240

#define BINARY 0
#define ECHO 1
#define SGA 3
#define TTYPE 24
#define NAWS 31

#define TTYPE_IS 0
#define TTYPE_SEND 1

enum { DATA, AFTER_IAC, AFTER_VERB, IN_SB, IN_SB_IAC };

static bool ours(uint8_t option)
{
    return option == BINARY || option == SGA || option == TTYPE || option == NAWS;
}

static bool theirs(uint8_t option)
{
    return option == BINARY || option == ECHO || option == SGA;
}

static void say(nesp_telnet_t *telnet, const uint8_t *bytes, size_t len)
{
    if (len > sizeof(telnet->reply) - telnet->reply_len) {
        return;                         /* no room: the server asks again or does without */
    }
    memcpy(telnet->reply + telnet->reply_len, bytes, len);
    telnet->reply_len = (uint16_t)(telnet->reply_len + len);
}

static void verb(nesp_telnet_t *telnet, uint8_t command, uint8_t option)
{
    uint8_t bytes[3] = {IAC, command, option};
    say(telnet, bytes, sizeof(bytes));
}

static void send_size(nesp_telnet_t *telnet)
{
    uint8_t bytes[9] = {IAC, SB, NAWS, 0, telnet->columns, 0, telnet->rows, IAC, SE};
    say(telnet, bytes, sizeof(bytes));
}

static void send_type(nesp_telnet_t *telnet)
{
    uint8_t bytes[6 + sizeof(telnet->type)];
    size_t len = strnlen(telnet->type, sizeof(telnet->type));
    bytes[0] = IAC;
    bytes[1] = SB;
    bytes[2] = TTYPE;
    bytes[3] = TTYPE_IS;
    memcpy(bytes + 4, telnet->type, len);
    bytes[4 + len] = IAC;
    bytes[5 + len] = SE;
    say(telnet, bytes, 6 + len);
}

void nesp_telnet_begin(nesp_telnet_t *telnet, uint8_t columns, uint8_t rows, const char *type)
{
    memset(telnet, 0, sizeof(*telnet));
    telnet->columns = columns;
    telnet->rows = rows;
    strncpy(telnet->type, type, sizeof(telnet->type) - 1);
    /* Asked for at once: binary both ways, and the window's size offered. */
    telnet->asked_us[BINARY] = telnet->asked_us[NAWS] = true;
    telnet->asked_them[BINARY] = true;
    verb(telnet, WILL, BINARY);
    verb(telnet, DO, BINARY);
    verb(telnet, WILL, NAWS);
}

void nesp_telnet_resize(nesp_telnet_t *telnet, uint8_t columns, uint8_t rows)
{
    telnet->columns = columns;
    telnet->rows = rows;
    if (telnet->us[NAWS]) {
        send_size(telnet);
    }
}

static void asked(nesp_telnet_t *telnet, uint8_t command, uint8_t option)
{
    switch (command) {
    case DO:
        if (!ours(option)) {
            verb(telnet, WONT, option);
            return;
        }
        if (!telnet->us[option]) {
            telnet->us[option] = true;
            if (!telnet->asked_us[option]) {
                verb(telnet, WILL, option);
            }
        }
        telnet->asked_us[option] = false;
        if (option == NAWS) {
            send_size(telnet);
        }
        return;
    case DONT:
        if (ours(option) && telnet->us[option]) {
            telnet->us[option] = false;
            if (!telnet->asked_us[option]) {
                verb(telnet, WONT, option);
            }
        }
        if (ours(option)) {
            telnet->asked_us[option] = false;
        }
        return;
    case WILL:
        if (!theirs(option)) {
            verb(telnet, DONT, option);
            return;
        }
        if (!telnet->them[option]) {
            telnet->them[option] = true;
            if (!telnet->asked_them[option]) {
                verb(telnet, DO, option);
            }
        }
        telnet->asked_them[option] = false;
        return;
    case WONT:
        if (theirs(option) && telnet->them[option]) {
            telnet->them[option] = false;
            if (!telnet->asked_them[option]) {
                verb(telnet, DONT, option);
            }
        }
        if (theirs(option)) {
            telnet->asked_them[option] = false;
        }
        return;
    default:
        return;
    }
}

static void subnegotiated(nesp_telnet_t *telnet)
{
    if (telnet->sb_len >= 2 && telnet->sb[0] == TTYPE && telnet->sb[1] == TTYPE_SEND
        && telnet->us[TTYPE]) {
        send_type(telnet);
    }
}

int nesp_telnet_in(nesp_telnet_t *telnet, uint8_t byte)
{
    switch (telnet->state) {
    case DATA:
        if (byte == IAC) {
            telnet->state = AFTER_IAC;
            return -1;
        }
        if (byte == 0 && telnet->after_cr && !telnet->them[BINARY]) {
            telnet->after_cr = false;
            return -1;                  /* CR NUL is CR */
        }
        telnet->after_cr = byte == '\r';
        return byte;
    case AFTER_IAC:
        if (byte == IAC) {
            telnet->state = DATA;
            telnet->after_cr = false;
            return IAC;
        }
        if (byte >= WILL) {
            telnet->verb = byte;
            telnet->state = AFTER_VERB;
        } else if (byte == SB) {
            telnet->sb_len = 0;
            telnet->state = IN_SB;
        } else {
            telnet->state = DATA;       /* NOP, GA, and the rest: nothing to do */
        }
        return -1;
    case AFTER_VERB:
        telnet->state = DATA;
        asked(telnet, telnet->verb, byte);
        return -1;
    case IN_SB:
        if (byte == IAC) {
            telnet->state = IN_SB_IAC;
        } else if (telnet->sb_len < sizeof(telnet->sb)) {
            telnet->sb[telnet->sb_len++] = byte;
        }
        return -1;
    case IN_SB_IAC:
        if (byte == SE) {
            telnet->state = DATA;
            subnegotiated(telnet);
        } else {
            if (byte == IAC && telnet->sb_len < sizeof(telnet->sb)) {
                telnet->sb[telnet->sb_len++] = IAC;
            }
            telnet->state = IN_SB;
        }
        return -1;
    default:
        telnet->state = DATA;
        return -1;
    }
}

size_t nesp_telnet_out(const nesp_telnet_t *telnet, const uint8_t *data, size_t len,
                       uint8_t *out, size_t max, size_t *written)
{
    size_t used = 0;
    size_t at = 0;
    for (; at < len; at++) {
        uint8_t byte = data[at];
        bool doubled = byte == IAC || (byte == '\r' && !telnet->us[BINARY]);
        if (used + (doubled ? 2u : 1u) > max) {
            break;
        }
        out[used++] = byte;
        if (byte == IAC) {
            out[used++] = IAC;
        } else if (doubled) {
            out[used++] = 0;            /* CR NUL, outside binary */
        }
    }
    *written = used;
    return at;
}
