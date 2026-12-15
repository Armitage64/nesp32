/* NESterm's SSH client (nesp_ssh.c): one session on a connected socket,
 * its terminal's bytes in and out, on wolfSSH. Plain C on a socket, so the
 * tests build it on a computer too (tests/test_ssh.py); on the nesp32 the
 * connection's task runs it (firmware/main/client.c), as a key exchange
 * takes too long for the link's.
 *
 * Nothing waits: on a socket that does not block, a call that would wait
 * returns NESP_SSH_AGAIN, to be made again when the socket is ready. */
#ifndef NESP_SSH_H
#define NESP_SSH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NESP_SSH_KEY_SIZE 32        /* a server key's SHA-256, as OpenSSH's fingerprint */
#define NESP_SSH_USER_MAX 32        /* a user's name, with its 0 */
#define NESP_SSH_PASSWORD_MAX 64    /* a password, with its 0 */
#define NESP_SSH_TERM_MAX 16        /* a terminal's type, with its 0 */

/* What a call came to: 0 or more is done (or a count of bytes), less is one of these. */
enum {
    NESP_SSH_AGAIN = -1,            /* the socket would block: again when it is ready */
    NESP_SSH_KEY_CHANGED = -2,      /* the server's key is not the one trusted */
    NESP_SSH_LOGIN_FAILED = -3,     /* the name or the password was refused */
    NESP_SSH_FAILED = -4,           /* no algorithms in common, a bad signature, a broken
                                     * packet, the socket gone: the session is over */
    NESP_SSH_CLOSED = -5,           /* the server ended the session */
};

#define NESP_SSH_PROMPT_MAX 128     /* a prompt of the server's, with its 0 */
#define NESP_SSH_TRIES 3            /* answers to a password or the prompts, at most */

/* A question for whoever is at the keyboard, while the login waits: the
 * server's prompt ("Password: "), and whether what is typed may be shown.
 * The answer, with its 0, into answer (max bytes); 0, or less than 0 to
 * give the login up. It may take as long as the person does: it is made
 * from inside nesp_ssh_connect, which waits for it. */
typedef int (*nesp_ssh_ask_t)(void *ctx, const char *prompt, bool echo, char *answer,
                              size_t max);

typedef struct {
    char user[NESP_SSH_USER_MAX];
    /* Given, the first answer to a password or the prompts; empty, each is
     * asked (ask). Tried NESP_SSH_TRIES times at most, as a server allows. */
    char password[NESP_SSH_PASSWORD_MAX];
    nesp_ssh_ask_t ask;
    void *ask_ctx;
    char term[NESP_SSH_TERM_MAX];           /* the terminal's type: "ansi", "dumb" */
    uint8_t columns, rows;
    bool known;                             /* a key is trusted: only it is taken */
    uint8_t key[NESP_SSH_KEY_SIZE];
} nesp_ssh_login_t;

typedef struct nesp_ssh nesp_ssh_t;

/* A session on sock, connected and not yet spoken on. The login is copied,
 * and the copy's password wiped once used; the caller wipes its own. NULL:
 * no memory. */
nesp_ssh_t *nesp_ssh_new(int sock, const nesp_ssh_login_t *login);

/* The key exchange, the login, and a terminal asked for. 0 once the
 * terminal is the session's; NESP_SSH_AGAIN until then. */
int nesp_ssh_connect(nesp_ssh_t *ssh);

/* The server's key's SHA-256, once the key exchange has had it and (unless
 * it is NESP_SSH_KEY_CHANGED's) its signature was good. False before. */
bool nesp_ssh_key(const nesp_ssh_t *ssh, uint8_t key[NESP_SSH_KEY_SIZE]);

/* What the key exchange agreed, for the log: "curve25519-sha256,
 * ssh-ed25519, aes256-gcm@openssh.com" (the key exchange, the server's
 * key's type, the cipher from the server), into out (max bytes, with its
 * 0). Empty before the key exchange. */
void nesp_ssh_algorithms(const nesp_ssh_t *ssh, char *out, size_t max);

/* The terminal's bytes for the server: how many were taken (0: none now),
 * or less than 0. */
int nesp_ssh_send(nesp_ssh_t *ssh, const uint8_t *data, size_t len);

/* The server's bytes for the terminal, as many as have come and fit: how
 * many (0: none now), or less than 0 once the session is over and all of
 * it has been read. */
int nesp_ssh_recv(nesp_ssh_t *ssh, uint8_t *out, size_t max);

/* The terminal's new size, for the server (window-change). */
int nesp_ssh_resize(nesp_ssh_t *ssh, uint8_t columns, uint8_t rows);

/* The session ended (the server told, if it can be) and forgotten. The
 * socket is the caller's to close. */
void nesp_ssh_free(nesp_ssh_t *ssh);

#ifdef __cplusplus
}
#endif

#endif
